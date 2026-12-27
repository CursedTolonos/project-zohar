#include "flash_library.h"

#include "zohar/zbase.h"
#include "zohar/zp.h"

#include <miniz.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace {

constexpr mz_uint kMaxZipEntries = 4096;
constexpr uint64_t kMaxZipEntryBytes = 256ull * 1024ull * 1024ull;
constexpr uint64_t kMaxZipTotalBytes = 512ull * 1024ull * 1024ull;

fs::path utf8_path(const std::string &s) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t *>(s.data()), s.size()));
}

std::string path_utf8(const fs::path &p) {
    const std::u8string u = p.u8string();
    return std::string(reinterpret_cast<const char *>(u.data()), u.size());
}

std::string lower_ascii(std::string s) {
    for (char &c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool has_ext_ci(const fs::path &p, const char *ext) {
    return lower_ascii(path_utf8(p.extension())) == ext;
}

std::string strip_trailing_separators(std::string s) {
    while (s.size() > 1 && (s.back() == '/' || s.back() == '\\')) {
#ifdef _WIN32
        if (s.size() == 3 && std::isalpha(static_cast<unsigned char>(s[0])) && s[1] == ':')
            break;
#endif
        s.pop_back();
    }
    return s;
}

bool is_windows_reserved_name(const std::string &part) {
    const size_t dot = part.find('.');
    std::string base = lower_ascii(dot == std::string::npos ? part : part.substr(0, dot));
    while (!base.empty() && base.back() == ' ')
        base.pop_back();
    if (base == "con" || base == "prn" || base == "aux" || base == "nul")
        return true;
    if (base.size() == 4 && (base.rfind("com", 0) == 0 || base.rfind("lpt", 0) == 0) && base[3] >= '1' &&
        base[3] <= '9')
        return true;
    return false;
}

bool safe_zip_rel_path(const std::string &raw, fs::path &out) {
    if (raw.empty())
        return false;
    std::string norm = raw;
    for (char &c : norm) {
        if (c == '\\')
            c = '/';
        if (c == '\0' || c == ':' || static_cast<unsigned char>(c) < 0x20)
            return false;
    }
    if (norm[0] == '/')
        return false;
    fs::path rel;
    size_t start = 0;
    while (start < norm.size()) {
        size_t slash = norm.find('/', start);
        std::string part = slash == std::string::npos ? norm.substr(start) : norm.substr(start, slash - start);
        start = slash == std::string::npos ? norm.size() : slash + 1;
        if (part.empty() || part == ".")
            continue;
        if (part == "..")
            return false;
        if (part.back() == '.' || part.back() == ' ')
            return false;
        if (is_windows_reserved_name(part))
            return false;
        rel /= utf8_path(part);
    }
    if (rel.empty())
        return false;
    out = rel;
    return true;
}

std::string make_label(const fs::path &rel) {
    std::string stem = path_utf8(rel.stem());
    fs::path parent = rel.parent_path();
    if (!parent.empty()) {
        std::string p = path_utf8(parent);
        for (char &c : p)
            if (c == '\\')
                c = '/';
        return p + " / " + stem;
    }
    return stem;
}

bool path_components_prefix(const fs::path &root, const fs::path &target) {
    auto ri = root.begin();
    auto ti = target.begin();
    bool saw_root = false;
    while (ri != root.end()) {
        if (ri->empty() || *ri == ".") {
            ++ri;
            continue;
        }
        saw_root = true;
        while (ti != target.end() && (ti->empty() || *ti == "."))
            ++ti;
        if (ti == target.end())
            return false;
#if defined(_WIN32) || defined(__APPLE__)
        if (lower_ascii(path_utf8(*ri)) != lower_ascii(path_utf8(*ti)))
            return false;
#else
        if (*ri != *ti)
            return false;
#endif
        ++ri;
        ++ti;
    }
    return saw_root;
}

std::string path_set_key(const fs::path &p) {
    std::string s = path_utf8(p.lexically_normal());
    for (char &c : s)
        if (c == '\\')
            c = '/';
#if defined(_WIN32) || defined(__APPLE__)
    s = lower_ascii(s);
#endif
    return s;
}

std::string escape_toml_string(const std::string &s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        const unsigned char uc = static_cast<unsigned char>(c);
        switch (uc) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (uc < 0x20 || uc == 0x7F) {
                char hex[8];
                std::snprintf(hex, sizeof(hex), "\\u%04X", static_cast<unsigned>(uc));
                out += hex;
            } else {
                out.push_back(c);
            }
            break;
        }
    }
    return out;
}

void append_utf8(std::string &out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool parse_hex_digits(const std::string &s, size_t pos, size_t count, uint32_t &out) {
    if (pos + count > s.size())
        return false;
    uint32_t val = 0;
    for (size_t i = 0; i < count; i++) {
        const char c = s[pos + i];
        uint32_t d = 0;
        if (c >= '0' && c <= '9')
            d = static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = static_cast<uint32_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            d = static_cast<uint32_t>(c - 'A' + 10);
        else
            return false;
        val = (val << 4) | d;
    }
    out = val;
    return true;
}

std::string unescape_toml_string(const std::string &raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); i++) {
        if (raw[i] == '\\' && i + 1 < raw.size()) {
            const char esc = raw[++i];
            switch (esc) {
            case '\\': out.push_back('\\'); break;
            case '"': out.push_back('"'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                uint32_t cp = 0;
                if (parse_hex_digits(raw, i + 1, 4, cp)) {
                    append_utf8(out, cp);
                    i += 4;
                } else {
                    out.push_back(esc);
                }
                break;
            }
            case 'U': {
                uint32_t cp = 0;
                if (parse_hex_digits(raw, i + 1, 8, cp)) {
                    append_utf8(out, cp);
                    i += 8;
                } else {
                    out.push_back(esc);
                }
                break;
            }
            default: out.push_back(esc); break;
            }
        } else {
            out.push_back(raw[i]);
        }
    }
    return out;
}

struct ZipReadState {
    std::ifstream *stream = nullptr;
    uint64_t size = 0;
};

size_t zip_read_callback(void *opaque, mz_uint64 file_ofs, void *buf, size_t n) {
    auto *st = static_cast<ZipReadState *>(opaque);
    if (!st || !st->stream || file_ofs > st->size)
        return 0;
    const uint64_t avail = st->size - file_ofs;
    const size_t to_read = static_cast<size_t>(std::min<uint64_t>(avail, n));
    if (to_read == 0)
        return 0;
    st->stream->clear();
    st->stream->seekg(static_cast<std::streamoff>(file_ofs), std::ios::beg);
    if (!*st->stream)
        return 0;
    st->stream->read(static_cast<char *>(buf), static_cast<std::streamsize>(to_read));
    return static_cast<size_t>(st->stream->gcount());
}

struct ZipWriteState {
    std::ofstream *out = nullptr;
    uint64_t entry_written = 0;
    uint64_t *total_written = nullptr;
    bool (*cancel_fn)(void *) = nullptr;
    void *cancel_user = nullptr;
    bool limit_exceeded = false;
    bool cancelled = false;
    bool io_error = false;
};

size_t zip_write_callback(void *opaque, mz_uint64 /*file_ofs*/, const void *buf, size_t n) {
    auto *ws = static_cast<ZipWriteState *>(opaque);
    if (!ws || !ws->out || !ws->total_written)
        return 0;
    if (ws->cancel_fn && ws->cancel_fn(ws->cancel_user)) {
        ws->cancelled = true;
        return 0;
    }
    if (n > kMaxZipEntryBytes - ws->entry_written || n > kMaxZipTotalBytes - *ws->total_written) {
        ws->limit_exceeded = true;
        return 0;
    }
    if (n > 0) {
        ws->out->write(static_cast<const char *>(buf), static_cast<std::streamsize>(n));
        if (!*ws->out) {
            ws->io_error = true;
            return 0;
        }
        ws->entry_written += n;
        *ws->total_written += n;
    }
    return n;
}

} // namespace

bool flash_is_valid_swf_file(const std::string &path) {
    std::ifstream in(utf8_path(path), std::ios::binary);
    if (!in)
        return false;
    char hdr[8] = {};
    in.read(hdr, sizeof(hdr));
    if (in.gcount() < 8)
        return false;
    const bool ok_sig = (hdr[0] == 'F' || hdr[0] == 'C' || hdr[0] == 'Z') && hdr[1] == 'W' && hdr[2] == 'S';
    return ok_sig && static_cast<unsigned char>(hdr[3]) >= 1;
}

bool flash_natural_less(const std::string &a, const std::string &b) {
    size_t ia = 0, ib = 0;
    while (ia < a.size() && ib < b.size()) {
        const bool da = std::isdigit(static_cast<unsigned char>(a[ia])) != 0;
        const bool db = std::isdigit(static_cast<unsigned char>(b[ib])) != 0;
        if (da && db) {
            size_t ja = ia, jb = ib;
            while (ja < a.size() && std::isdigit(static_cast<unsigned char>(a[ja])))
                ja++;
            while (jb < b.size() && std::isdigit(static_cast<unsigned char>(b[jb])))
                jb++;
            size_t za = ia, zb = ib;
            while (za < ja && a[za] == '0')
                za++;
            while (zb < jb && b[zb] == '0')
                zb++;
            const size_t la = ja - za, lb = jb - zb;
            if (la != lb)
                return la < lb;
            for (size_t k = 0; k < la; k++) {
                if (a[za + k] != b[zb + k])
                    return a[za + k] < b[zb + k];
            }
            if ((ja - ia) != (jb - ib))
                return (ja - ia) < (jb - ib);
            ia = ja;
            ib = jb;
        } else {
            const unsigned char ca = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a[ia])));
            const unsigned char cb = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(b[ib])));
            if (ca != cb)
                return ca < cb;
            ia++;
            ib++;
        }
    }
    return a.size() < b.size();
}

FlashLibrary flash_scan_library(const std::string &root_dir) {
    FlashLibrary lib;
    lib.root_dir = root_dir;
    std::error_code ec;
    const fs::path root = utf8_path(strip_trailing_separators(root_dir));
    if (!fs::is_directory(root, ec))
        return lib;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code entry_ec;
        if (it->is_symlink(entry_ec) || entry_ec || !it->is_regular_file(entry_ec) || entry_ec)
            continue;
        const uint64_t raw_sz = it->file_size(entry_ec);
        const uint64_t sz = entry_ec ? 0 : raw_sz;
        lib.total_bytes += sz;
        if (!has_ext_ci(it->path(), ".swf"))
            continue;
        const std::string full = path_utf8(it->path());
        if (!flash_is_valid_swf_file(full))
            continue;
        const fs::path rel = fs::relative(it->path(), root, entry_ec);
        if (entry_ec)
            continue;
        std::string rel_s = path_utf8(rel);
        for (char &c : rel_s)
            if (c == '\\')
                c = '/';
        FlashEntry entry;
        entry.rel_path = rel_s;
        entry.label = make_label(rel);
        entry.bytes = sz;
        lib.entries.push_back(std::move(entry));
    }
    std::sort(lib.entries.begin(), lib.entries.end(),
              [](const FlashEntry &x, const FlashEntry &y) { return flash_natural_less(x.rel_path, y.rel_path); });
    return lib;
}

bool flash_path_within_root(const std::string &root_dir, const std::string &candidate) {
    if (root_dir.empty() || candidate.empty())
        return false;
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(utf8_path(strip_trailing_separators(root_dir)), ec);
    if (ec || root.empty())
        return false;
    const fs::path target = fs::weakly_canonical(utf8_path(strip_trailing_separators(candidate)), ec);
    if (ec || target.empty())
        return false;
    return path_components_prefix(root, target);
}

int flash_import_source(const std::string &source_path, const std::string &dest_dir, bool replace_existing,
                        std::string &error_out, size_t *imported_count_out, bool (*cancel_fn)(void *),
                        void *cancel_user) {
    error_out.clear();
    if (imported_count_out)
        *imported_count_out = 0;

    auto is_cancelled = [&]() { return cancel_fn && cancel_fn(cancel_user); };
    if (is_cancelled()) {
        error_out = "launcher.amy.err.cancelled";
        return Z_ERROR_IO;
    }

    const std::string clean_src = strip_trailing_separators(source_path);
    const std::string clean_dst = strip_trailing_separators(dest_dir);
    if (clean_src.empty()) {
        error_out = "launcher.amy.err.not_found";
        return Z_ERROR_NOT_FOUND;
    }
    if (clean_dst.empty()) {
        error_out = "launcher.amy.err.io";
        return Z_ERROR_INVALID_ARGUMENT;
    }

    std::error_code ec;
    const fs::path src = utf8_path(clean_src);
    if (!fs::exists(src, ec) || ec) {
        error_out = "launcher.amy.err.not_found";
        return Z_ERROR_NOT_FOUND;
    }

    fs::path dst = utf8_path(clean_dst);
    if (dst.filename().empty() || dst.filename() == "." || dst.filename() == "..") {
        dst = fs::absolute(dst, ec).lexically_normal();
        if (ec) {
            error_out = "launcher.amy.err.io";
            return Z_ERROR_IO;
        }
        dst = utf8_path(strip_trailing_separators(path_utf8(dst)));
        if (dst.filename().empty()) {
            error_out = "launcher.amy.err.io";
            return Z_ERROR_INVALID_ARGUMENT;
        }
    }

    const fs::path staging = dst.parent_path() / utf8_path(path_utf8(dst.filename()) + ".importing");
    const fs::path backup = dst.parent_path() / utf8_path(path_utf8(dst.filename()) + ".backup");

    const fs::path src_canon = fs::weakly_canonical(src, ec);
    if (ec || src_canon.empty()) {
        error_out = "launcher.amy.err.io";
        return Z_ERROR_IO;
    }
    const fs::path dst_canon = fs::weakly_canonical(dst, ec);
    if (ec || dst_canon.empty()) {
        error_out = "launcher.amy.err.io";
        return Z_ERROR_IO;
    }
    const fs::path staging_canon = fs::weakly_canonical(staging, ec);
    if (ec || staging_canon.empty()) {
        error_out = "launcher.amy.err.io";
        return Z_ERROR_IO;
    }
    const fs::path backup_canon = fs::weakly_canonical(backup, ec);
    if (ec || backup_canon.empty()) {
        error_out = "launcher.amy.err.io";
        return Z_ERROR_IO;
    }

    const bool self_contains = path_components_prefix(src_canon, dst_canon) ||
                               path_components_prefix(src_canon, staging_canon) ||
                               path_components_prefix(staging_canon, src_canon) ||
                               (replace_existing && (path_components_prefix(dst_canon, src_canon) ||
                                                     path_components_prefix(src_canon, backup_canon) ||
                                                     path_components_prefix(backup_canon, src_canon)));
    if (self_contains) {
        error_out = "launcher.amy.err.self_contains";
        return Z_ERROR_INVALID_ARGUMENT;
    }

    fs::remove_all(staging, ec);
    ec.clear();
    fs::create_directories(staging, ec);
    if (ec) {
        error_out = "launcher.amy.err.io";
        return Z_ERROR_IO;
    }

    auto fail = [&](int code, const char *err_key) {
        std::error_code rm_ec;
        fs::remove_all(staging, rm_ec);
        error_out = err_key;
        return code;
    };

    const bool src_is_dir = fs::is_directory(src, ec);
    if (ec)
        return fail(Z_ERROR_IO, "launcher.amy.err.io");

    if (src_is_dir) {
        auto it = fs::recursive_directory_iterator(src, fs::directory_options::skip_permission_denied, ec);
        if (ec)
            return fail(Z_ERROR_IO, "launcher.amy.err.io");
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (is_cancelled())
                return fail(Z_ERROR_IO, "launcher.amy.err.cancelled");
            std::error_code entry_ec;
            const bool is_sym = it->is_symlink(entry_ec);
            if (entry_ec)
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            if (is_sym)
                continue;
            const bool is_reg = it->is_regular_file(entry_ec);
            if (entry_ec)
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            if (!is_reg)
                continue;
            const fs::path rel = fs::relative(it->path(), src, entry_ec);
            if (entry_ec || rel.empty())
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            const fs::path out_file = staging / rel;
            fs::create_directories(out_file.parent_path(), entry_ec);
            if (entry_ec)
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            fs::copy_file(it->path(), out_file, fs::copy_options::overwrite_existing, entry_ec);
            if (entry_ec)
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
        }
        if (ec)
            return fail(Z_ERROR_IO, "launcher.amy.err.io");
    } else if (has_ext_ci(src, ".zip")) {
        std::ifstream in(src, std::ios::binary | std::ios::ate);
        if (!in)
            return fail(Z_ERROR_IO, "launcher.amy.err.io");
        const std::streamoff fsize = in.tellg();
        if (fsize <= 0)
            return fail(Z_ERROR_FORMAT, "launcher.amy.err.zip_invalid");

        ZipReadState read_state = {&in, static_cast<uint64_t>(fsize)};
        mz_zip_archive zip;
        std::memset(&zip, 0, sizeof(zip));
        zip.m_pRead = zip_read_callback;
        zip.m_pIO_opaque = &read_state;
        if (!mz_zip_reader_init(&zip, read_state.size, 0))
            return fail(Z_ERROR_FORMAT, "launcher.amy.err.zip_invalid");

        const mz_uint count = mz_zip_reader_get_num_files(&zip);
        if (count > kMaxZipEntries) {
            mz_zip_reader_end(&zip);
            return fail(Z_ERROR_RANGE, "launcher.amy.err.zip_limit");
        }

        uint64_t header_total = 0;
        uint64_t actual_total = 0;
        for (mz_uint i = 0; i < count; i++) {
            if (is_cancelled()) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_IO, "launcher.amy.err.cancelled");
            }
            mz_zip_archive_file_stat st;
            if (!mz_zip_reader_file_stat(&zip, i, &st)) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_CORRUPT, "launcher.amy.err.zip_invalid");
            }
            if (mz_zip_reader_is_file_a_directory(&zip, i))
                continue;
            if (mz_zip_reader_is_file_encrypted(&zip, i)) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_UNSUPPORTED, "launcher.amy.err.zip_encrypted");
            }
            fs::path rel;
            if (!safe_zip_rel_path(st.m_filename, rel)) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_FORMAT, "launcher.amy.err.zip_unsafe");
            }
            if (st.m_uncomp_size > kMaxZipEntryBytes || st.m_uncomp_size > kMaxZipTotalBytes - header_total) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_RANGE, "launcher.amy.err.zip_limit");
            }
            header_total += st.m_uncomp_size;

            const fs::path out_file = staging / rel;
            fs::create_directories(out_file.parent_path(), ec);
            if (ec) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            }
            if (fs::is_directory(out_file, ec)) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_FORMAT, "launcher.amy.err.zip_unsafe");
            }
            ec.clear();

            std::ofstream out(out_file, std::ios::binary | std::ios::trunc);
            if (!out) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            }
            ZipWriteState ws;
            ws.out = &out;
            ws.total_written = &actual_total;
            ws.cancel_fn = cancel_fn;
            ws.cancel_user = cancel_user;

            const mz_bool ok = mz_zip_reader_extract_to_callback(&zip, i, zip_write_callback, &ws, 0);
            out.flush();
            const bool out_ok = static_cast<bool>(out);
            out.close();

            if (ws.cancelled) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_IO, "launcher.amy.err.cancelled");
            }
            if (ws.limit_exceeded) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_RANGE, "launcher.amy.err.zip_limit");
            }
            if (ws.io_error || !out_ok) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            }
            if (!ok) {
                mz_zip_reader_end(&zip);
                return fail(Z_ERROR_CORRUPT, "launcher.amy.err.zip_invalid");
            }
        }
        mz_zip_reader_end(&zip);
    } else if (has_ext_ci(src, ".swf")) {
        if (!flash_is_valid_swf_file(clean_src))
            return fail(Z_ERROR_FORMAT, "launcher.amy.err.no_swf");
        fs::copy_file(src, staging / src.filename(), fs::copy_options::overwrite_existing, ec);
        if (ec)
            return fail(Z_ERROR_IO, "launcher.amy.err.io");
    } else {
        return fail(Z_ERROR_FORMAT, "launcher.amy.err.unsupported");
    }

    if (is_cancelled())
        return fail(Z_ERROR_IO, "launcher.amy.err.cancelled");

    const FlashLibrary scanned = flash_scan_library(path_utf8(staging));
    if (scanned.entries.empty())
        return fail(Z_ERROR_FORMAT, "launcher.amy.err.no_swf");

    if (is_cancelled())
        return fail(Z_ERROR_IO, "launcher.amy.err.cancelled");

    if (replace_existing) {
        if (!dst.parent_path().empty()) {
            fs::create_directories(dst.parent_path(), ec);
            if (ec)
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
        }
        fs::remove_all(backup, ec);
        ec.clear();

        const bool had_existing = fs::exists(dst, ec);
        ec.clear();
        if (had_existing) {
            fs::rename(dst, backup, ec);
            if (ec)
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
        }

        fs::rename(staging, dst, ec);
        if (ec) {
            /* Cross-device fallback: copy staging into dst, rolling back to backup on failure. */
            ec.clear();
            fs::create_directories(dst, ec);
            if (!ec)
                fs::copy(staging, dst, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
            if (ec) {
                std::error_code rb_ec;
                fs::remove_all(dst, rb_ec);
                if (had_existing)
                    fs::rename(backup, dst, rb_ec);
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            }
            std::error_code rm_ec;
            fs::remove_all(staging, rm_ec);
        }

        if (had_existing) {
            std::error_code rm_ec;
            fs::remove_all(backup, rm_ec);
        }
    } else {
        const bool dst_exists = fs::exists(dst, ec);
        if (ec)
            return fail(Z_ERROR_IO, "launcher.amy.err.io");
        if (dst_exists && !fs::is_directory(dst, ec))
            return fail(Z_ERROR_IO, "launcher.amy.err.io");

        /* Pre-check file-vs-directory type collisions and plan collision-free destination filenames. */
        std::vector<std::pair<fs::path, fs::path>> copy_plan;
        std::set<std::string> planned_keys;

        auto it = fs::recursive_directory_iterator(staging, fs::directory_options::skip_permission_denied, ec);
        if (ec)
            return fail(Z_ERROR_IO, "launcher.amy.err.io");
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (is_cancelled())
                return fail(Z_ERROR_IO, "launcher.amy.err.cancelled");
            std::error_code entry_ec;
            if (!it->is_regular_file(entry_ec) || entry_ec)
                continue;
            const fs::path rel = fs::relative(it->path(), staging, entry_ec);
            if (entry_ec || rel.empty())
                return fail(Z_ERROR_IO, "launcher.amy.err.io");

            fs::path check_dir = dst;
            for (const fs::path &part : rel.parent_path()) {
                if (part.empty() || part == ".")
                    continue;
                check_dir /= part;
                const bool exists = fs::exists(check_dir, entry_ec);
                if (entry_ec)
                    return fail(Z_ERROR_IO, "launcher.amy.err.io");
                if (exists && !fs::is_directory(check_dir, entry_ec))
                    return fail(Z_ERROR_IO, "launcher.amy.err.io");
            }

            fs::path target = dst / rel;
            const bool target_exists = fs::exists(target, entry_ec);
            if (entry_ec)
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            if (target_exists && fs::is_directory(target, entry_ec))
                return fail(Z_ERROR_IO, "launcher.amy.err.io");

            if (target_exists || planned_keys.count(path_set_key(target)) != 0) {
                const fs::path parent = target.parent_path();
                const std::string stem = path_utf8(rel.stem());
                const std::string ext = path_utf8(rel.extension());
                bool found = false;
                for (int n = 2; n < 100000; n++) {
                    const fs::path cand = parent / utf8_path(stem + " (" + std::to_string(n) + ")" + ext);
                    const bool cand_exists = fs::exists(cand, entry_ec);
                    if (entry_ec)
                        return fail(Z_ERROR_IO, "launcher.amy.err.io");
                    if (!cand_exists && planned_keys.count(path_set_key(cand)) == 0) {
                        target = cand;
                        found = true;
                        break;
                    }
                }
                if (!found)
                    return fail(Z_ERROR_IO, "launcher.amy.err.io");
            }

            planned_keys.insert(path_set_key(target));
            copy_plan.emplace_back(it->path(), target);
        }
        if (ec)
            return fail(Z_ERROR_IO, "launcher.amy.err.io");

        fs::create_directories(dst, ec);
        if (ec)
            return fail(Z_ERROR_IO, "launcher.amy.err.io");

        std::vector<fs::path> created_files;
        created_files.reserve(copy_plan.size());
        for (const auto &[src_file, dst_file] : copy_plan) {
            if (is_cancelled()) {
                for (const fs::path &p : created_files) {
                    std::error_code rm_ec;
                    fs::remove(p, rm_ec);
                }
                return fail(Z_ERROR_IO, "launcher.amy.err.cancelled");
            }
            fs::create_directories(dst_file.parent_path(), ec);
            if (ec) {
                for (const fs::path &p : created_files) {
                    std::error_code rm_ec;
                    fs::remove(p, rm_ec);
                }
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            }
            fs::copy_file(src_file, dst_file, fs::copy_options::none, ec);
            if (ec) {
                for (const fs::path &p : created_files) {
                    std::error_code rm_ec;
                    fs::remove(p, rm_ec);
                }
                return fail(Z_ERROR_IO, "launcher.amy.err.io");
            }
            created_files.push_back(dst_file);
        }

        std::error_code rm_ec;
        fs::remove_all(staging, rm_ec);
    }

    if (imported_count_out)
        *imported_count_out = scanned.entries.size();
    return Z_OK;
}

std::string flash_default_data_dir() {
    char base[1024] = {};
    zp_path(ZP_PATH_USER_DATA, base, sizeof(base));
    return std::string(base) + "amy";
}

std::string flash_save_dir() {
    char base[1024] = {};
    zp_path(ZP_PATH_USER_DATA, base, sizeof(base));
    return std::string(base) + "saves/amy";
}

std::string flash_load_last_entry(const std::string &save_dir) {
    if (save_dir.empty())
        return {};
    std::ifstream in(utf8_path(save_dir) / "state.toml", std::ios::binary);
    if (!in)
        return {};
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        size_t lead = 0;
        while (lead < line.size() && (line[lead] == ' ' || line[lead] == '\t'))
            lead++;
        if (lead > 0)
            line.erase(0, lead);
        const std::string prefix = "last_file = \"";
        if (line.rfind(prefix, 0) == 0 && line.size() >= prefix.size() + 1 && line.back() == '"') {
            const std::string raw = line.substr(prefix.size(), line.size() - prefix.size() - 1);
            return unescape_toml_string(raw);
        }
    }
    return {};
}

bool flash_save_last_entry(const std::string &save_dir, const std::string &rel_path) {
    if (save_dir.empty())
        return false;
    std::error_code ec;
    const fs::path dir = utf8_path(save_dir);
    fs::create_directories(dir, ec);
    if (ec)
        return false;
    const fs::path tmp = dir / "state.toml.tmp";
    const fs::path final_path = dir / "state.toml";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out << "last_file = \"" << escape_toml_string(rel_path) << "\"\n";
        out.flush();
        if (!out) {
            out.close();
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, final_path, ec);
    if (ec) {
        std::error_code rm_ec;
        fs::remove(tmp, rm_ec);
        return false;
    }
    return true;
}
