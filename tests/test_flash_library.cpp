/* Tests for app/flash/flash_library.h: SWF header validation, natural sorting, ZIP import,
 * zip-slip/zip-bomb/unsafe-name rejection, self-containment checks, collision disambiguation,
 * cancellation, path containment, and state.toml persistence. */
#include "flash_library.h"
#include "zohar/zbase.h"
#include "zohar/zp.h"
#include "ztest.h"

#include <miniz.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

fs::path u8p(const std::string &s) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t *>(s.data()), s.size()));
}

std::vector<uint8_t> make_minimal_swf(char sig0, uint8_t version, uint8_t bg_r = 0x20) {
    std::vector<uint8_t> out = {static_cast<uint8_t>(sig0), 'W', 'S', version, 0, 0, 0, 0};
    /* 14-bit RECT (0, 4000, 0, 3000) -> 5 + 56 = 61 bits -> 8 bytes. */
    uint64_t bits = 0;
    int pos = 64;
    auto put = [&](uint32_t v, int n) {
        pos -= n;
        bits |= (static_cast<uint64_t>(v) & ((1ull << n) - 1)) << pos;
    };
    put(14, 5);
    put(0, 14);
    put(4000, 14);
    put(0, 14);
    put(3000, 14);
    for (int i = 7; i >= 0; i--)
        out.push_back(static_cast<uint8_t>((bits >> (i * 8)) & 0xFF));
    /* FrameRate 30.0 (8.8 LE), FrameCount 1 */
    out.push_back(0x00);
    out.push_back(0x1E);
    out.push_back(0x01);
    out.push_back(0x00);
    /* SetBackgroundColor (tag 9, len 3) */
    out.push_back(0x43);
    out.push_back(0x02);
    out.push_back(bg_r);
    out.push_back(0x40);
    out.push_back(0x80);
    /* ShowFrame (tag 1, len 0) + End (tag 0, len 0) */
    out.push_back(0x40);
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(0x00);
    const uint32_t len = static_cast<uint32_t>(out.size());
    out[4] = static_cast<uint8_t>(len & 0xFF);
    out[5] = static_cast<uint8_t>((len >> 8) & 0xFF);
    out[6] = static_cast<uint8_t>((len >> 16) & 0xFF);
    out[7] = static_cast<uint8_t>((len >> 24) & 0xFF);
    return out;
}

void write_bytes(const fs::path &p, const void *data, size_t size) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
}

void write_bytes(const fs::path &p, const std::vector<uint8_t> &bytes) {
    write_bytes(p, bytes.data(), bytes.size());
}

std::vector<uint8_t> read_bytes(const fs::path &p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f)
        return {};
    const std::streamoff sz = f.tellg();
    if (sz <= 0)
        return {};
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    f.seekg(0);
    f.read(reinterpret_cast<char *>(buf.data()), sz);
    return buf;
}

size_t zero_read_callback(void *opaque, mz_uint64 file_ofs, void *buf, size_t n) {
    const uint64_t total = *static_cast<const uint64_t *>(opaque);
    if (file_ofs >= total)
        return 0;
    const size_t avail = static_cast<size_t>(std::min<uint64_t>(total - file_ofs, n));
    std::memset(buf, 0, avail);
    return avail;
}

struct CancelCounter {
    int calls = 0;
    int cancel_after = 0;
};

bool cancel_after_n(void *user) {
    auto *c = static_cast<CancelCounter *>(user);
    c->calls++;
    return c->calls > c->cancel_after;
}

} // namespace

int main(int argc, char **argv) {
    const std::string base = argc > 1 ? std::string(argv[1]) + "/flash_lib_test" : "/tmp/zohar_flash_lib_test";
    std::error_code ec;
    fs::remove_all(u8p(base), ec);
    fs::create_directories(u8p(base), ec);

    /* 1. SWF magic validation & natural comparison. */
    const std::vector<uint8_t> fws = make_minimal_swf('F', 6, 0x20);
    const std::vector<uint8_t> fws_alt = make_minimal_swf('F', 6, 0x99);
    const std::vector<uint8_t> cws = make_minimal_swf('C', 8, 0x20);
    const std::vector<uint8_t> zws = make_minimal_swf('Z', 13, 0x20);
    const std::vector<uint8_t> bad = {'N', 'O', 'T', 6, 20, 0, 0, 0, 0, 0, 0, 0};
    const std::vector<uint8_t> tiny = {'F', 'W', 'S', 6};

    write_bytes(u8p(base + "/valid_fws.swf"), fws);
    write_bytes(u8p(base + "/valid_cws.swf"), cws);
    write_bytes(u8p(base + "/valid_zws.swf"), zws);
    write_bytes(u8p(base + "/invalid_bad.swf"), bad);
    write_bytes(u8p(base + "/invalid_tiny.swf"), tiny);

    ZTEST_CHECK(flash_is_valid_swf_file(base + "/valid_fws.swf"));
    ZTEST_CHECK(flash_is_valid_swf_file(base + "/valid_cws.swf"));
    ZTEST_CHECK(flash_is_valid_swf_file(base + "/valid_zws.swf"));
    ZTEST_CHECK(!flash_is_valid_swf_file(base + "/invalid_bad.swf"));
    ZTEST_CHECK(!flash_is_valid_swf_file(base + "/invalid_tiny.swf"));
    ZTEST_CHECK(!flash_is_valid_swf_file(base + "/missing.swf"));

    ZTEST_CHECK(flash_natural_less("Chapter 2.swf", "Chapter 10.swf"));
    ZTEST_CHECK(!flash_natural_less("Chapter 10.swf", "Chapter 2.swf"));

    /* 2. Natural sorting & recursive scanning. */
    const std::string scan_dir = base + "/scan";
    write_bytes(u8p(scan_dir + "/Chapter 10.swf"), fws);
    write_bytes(u8p(scan_dir + "/Chapter 2.swf"), fws);
    write_bytes(u8p(scan_dir + "/Chapter 1.swf"), fws);
    write_bytes(u8p(scan_dir + "/sub/Chapter 03.SWF"), cws);
    write_bytes(u8p(scan_dir + "/corrupt.swf"), bad);
    write_bytes(u8p(scan_dir + "/readme.txt"), bad);

    const FlashLibrary lib = flash_scan_library(scan_dir);
    ZTEST_CHECK_EQ(lib.entries.size(), 4);
    ZTEST_CHECK_STR(lib.entries[0].rel_path.c_str(), "Chapter 1.swf");
    ZTEST_CHECK_STR(lib.entries[1].rel_path.c_str(), "Chapter 2.swf");
    ZTEST_CHECK_STR(lib.entries[2].rel_path.c_str(), "Chapter 10.swf");
    ZTEST_CHECK_STR(lib.entries[3].rel_path.c_str(), "sub/Chapter 03.SWF");
    ZTEST_CHECK_STR(lib.entries[3].label.c_str(), "sub / Chapter 03");
    ZTEST_CHECK_EQ(lib.total_bytes, fws.size() * 3 + cws.size() + bad.size() * 2);

    /* 3. Path containment / traversal rejection (including trailing slashes). */
    ZTEST_CHECK(flash_path_within_root(scan_dir, scan_dir + "/Chapter 1.swf"));
    ZTEST_CHECK(flash_path_within_root(scan_dir + "/", scan_dir + "/sub/Chapter 03.SWF"));
    ZTEST_CHECK(flash_path_within_root(scan_dir + "///", scan_dir + "/sub/"));
    ZTEST_CHECK(!flash_path_within_root(scan_dir, scan_dir + "/../escape.swf"));
    ZTEST_CHECK(!flash_path_within_root(scan_dir, "/etc/passwd"));
    ZTEST_CHECK(!flash_path_within_root(scan_dir, scan_dir + "/sub/../../escape.swf"));

    /* 4. Valid ZIP import + imported_count_out. */
    const std::string zip_path = base + "/chapters.zip";
    {
        mz_zip_archive zip = {};
        ZTEST_CHECK(mz_zip_writer_init_heap(&zip, 0, 0));
        ZTEST_CHECK(mz_zip_writer_add_mem(&zip, "ep01.swf", fws.data(), fws.size(), MZ_BEST_SPEED));
        ZTEST_CHECK(mz_zip_writer_add_mem(&zip, "nested/ep02.swf", cws.data(), cws.size(), MZ_BEST_SPEED));
        ZTEST_CHECK(mz_zip_writer_add_mem(&zip, "bogus.swf", bad.data(), bad.size(), MZ_BEST_SPEED));
        void *zip_buf = nullptr;
        size_t zip_size = 0;
        ZTEST_CHECK(mz_zip_writer_finalize_heap_archive(&zip, &zip_buf, &zip_size));
        mz_zip_writer_end(&zip);
        ZTEST_CHECK(zip_buf != nullptr && zip_size > 0);
        write_bytes(u8p(zip_path), zip_buf, zip_size);
        std::free(zip_buf);
    }

    const std::string imported_dir = base + "/imported";
    std::string err;
    size_t imported_count = 0;
    ZTEST_CHECK_EQ(flash_import_source(zip_path, imported_dir, true, err, &imported_count), Z_OK);
    ZTEST_CHECK_EQ(imported_count, 2);
    const FlashLibrary imported_lib = flash_scan_library(imported_dir);
    ZTEST_CHECK_EQ(imported_lib.entries.size(), 2);
    if (imported_lib.entries.size() == 2) {
        ZTEST_CHECK_STR(imported_lib.entries[0].rel_path.c_str(), "ep01.swf");
        ZTEST_CHECK_STR(imported_lib.entries[1].rel_path.c_str(), "nested/ep02.swf");
    }

    /* 4b. Malicious zip-slip and unsafe Windows name archives must be rejected completely. */
    const std::string evil_zip = base + "/evil.zip";
    {
        mz_zip_archive zip = {};
        ZTEST_CHECK(mz_zip_writer_init_heap(&zip, 0, 0));
        ZTEST_CHECK(mz_zip_writer_add_mem(&zip, "ep01.swf", fws.data(), fws.size(), MZ_BEST_SPEED));
        ZTEST_CHECK(mz_zip_writer_add_mem(&zip, "../evil.swf", fws.data(), fws.size(), MZ_BEST_SPEED));
        void *zip_buf = nullptr;
        size_t zip_size = 0;
        ZTEST_CHECK(mz_zip_writer_finalize_heap_archive(&zip, &zip_buf, &zip_size));
        mz_zip_writer_end(&zip);
        ZTEST_CHECK(zip_buf != nullptr && zip_size > 0);
        write_bytes(u8p(evil_zip), zip_buf, zip_size);
        std::free(zip_buf);
    }
    const std::string evil_dest = base + "/evil_imported";
    err.clear();
    ZTEST_CHECK(flash_import_source(evil_zip, evil_dest, true, err) != Z_OK);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.zip_unsafe");
    ZTEST_CHECK(!fs::exists(u8p(base + "/evil.swf")));
    ZTEST_CHECK(!fs::exists(u8p(evil_dest)));

    const char *unsafe_names[] = {"CON.swf", "sub/NUL.swf", "trail./ep.swf", "ads.swf:stream"};
    for (size_t idx = 0; idx < 4; idx++) {
        const std::string uzip = base + "/unsafe_" + std::to_string(idx) + ".zip";
        mz_zip_archive zip = {};
        ZTEST_CHECK(mz_zip_writer_init_heap(&zip, 0, 0));
        ZTEST_CHECK(mz_zip_writer_add_mem(&zip, unsafe_names[idx], fws.data(), fws.size(), MZ_BEST_SPEED));
        void *zip_buf = nullptr;
        size_t zip_size = 0;
        ZTEST_CHECK(mz_zip_writer_finalize_heap_archive(&zip, &zip_buf, &zip_size));
        mz_zip_writer_end(&zip);
        write_bytes(u8p(uzip), zip_buf, zip_size);
        std::free(zip_buf);

        err.clear();
        ZTEST_CHECK(flash_import_source(uzip, base + "/unsafe_dest", true, err) != Z_OK);
        ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.zip_unsafe");
    }

    /* 4c. ZIP bomb / oversized entry & entry-count limit rejection. */
    const std::string many_zip = base + "/many_entries.zip";
    {
        mz_zip_archive zip = {};
        ZTEST_CHECK(mz_zip_writer_init_heap(&zip, 0, 0));
        for (int i = 0; i < 4097; i++) {
            const std::string name = "e" + std::to_string(i) + ".txt";
            ZTEST_CHECK(mz_zip_writer_add_mem(&zip, name.c_str(), "x", 1, MZ_NO_COMPRESSION));
        }
        void *zip_buf = nullptr;
        size_t zip_size = 0;
        ZTEST_CHECK(mz_zip_writer_finalize_heap_archive(&zip, &zip_buf, &zip_size));
        mz_zip_writer_end(&zip);
        write_bytes(u8p(many_zip), zip_buf, zip_size);
        std::free(zip_buf);
    }
    err.clear();
    ZTEST_CHECK_EQ(flash_import_source(many_zip, base + "/many_dest", true, err), Z_ERROR_RANGE);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.zip_limit");
    ZTEST_CHECK(!fs::exists(u8p(base + "/many_dest")));

    const std::string bomb_zip = base + "/bomb.zip";
    {
        mz_zip_archive zip = {};
        ZTEST_CHECK(mz_zip_writer_init_heap(&zip, 0, 0));
        uint64_t oversized = 257ull * 1024ull * 1024ull;
        ZTEST_CHECK(mz_zip_writer_add_read_buf_callback(&zip, "bomb.swf", zero_read_callback, &oversized, oversized,
                                                        nullptr, nullptr, 0, MZ_BEST_SPEED, nullptr, 0, nullptr, 0));
        void *zip_buf = nullptr;
        size_t zip_size = 0;
        ZTEST_CHECK(mz_zip_writer_finalize_heap_archive(&zip, &zip_buf, &zip_size));
        mz_zip_writer_end(&zip);
        write_bytes(u8p(bomb_zip), zip_buf, zip_size);
        std::free(zip_buf);
    }
    err.clear();
    ZTEST_CHECK_EQ(flash_import_source(bomb_zip, base + "/bomb_dest", true, err), Z_ERROR_RANGE);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.zip_limit");
    ZTEST_CHECK(!fs::exists(u8p(base + "/bomb_dest")));

    /* 5. Single SWF import + folder import + trailing-slash dest_dir replace. */
    const std::string single_dest = base + "/single";
    err.clear();
    imported_count = 0;
    ZTEST_CHECK_EQ(flash_import_source(scan_dir + "/Chapter 2.swf", single_dest, true, err, &imported_count), Z_OK);
    ZTEST_CHECK_EQ(imported_count, 1);
    ZTEST_CHECK_EQ(flash_scan_library(single_dest).entries.size(), 1);

    /* Trailing-slash dest_dir with replace_existing = true must replace cleanly without leaving .importing. */
    const std::string trailing_dest = base + "/trailing_replace";
    write_bytes(u8p(trailing_dest + "/old.swf"), fws);
    err.clear();
    imported_count = 0;
    ZTEST_CHECK_EQ(flash_import_source(scan_dir, trailing_dest + "/", true, err, &imported_count), Z_OK);
    ZTEST_CHECK_EQ(imported_count, 4);
    ZTEST_CHECK_EQ(flash_scan_library(trailing_dest).entries.size(), 4);
    ZTEST_CHECK(!fs::exists(u8p(trailing_dest + "/old.swf")));
    ZTEST_CHECK(!fs::exists(u8p(trailing_dest + "/.importing")));
    ZTEST_CHECK(!fs::exists(u8p(trailing_dest + ".importing")));
    ZTEST_CHECK(!fs::exists(u8p(trailing_dest + ".backup")));

    /* 6. Self-containment rejection: parent folder into child, self into self, child into parent (replace). */
    const std::string nested_parent = base + "/self_parent";
    const std::string nested_child = nested_parent + "/child";
    write_bytes(u8p(nested_parent + "/top.swf"), fws);
    write_bytes(u8p(nested_child + "/keep.swf"), fws_alt);

    err.clear();
    ZTEST_CHECK(flash_import_source(nested_parent, nested_child, true, err) != Z_OK);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.self_contains");
    ZTEST_CHECK(fs::exists(u8p(nested_child + "/keep.swf")));

    err.clear();
    ZTEST_CHECK(flash_import_source(nested_child, nested_child + "/", true, err) != Z_OK);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.self_contains");
    ZTEST_CHECK(fs::exists(u8p(nested_child + "/keep.swf")));

    err.clear();
    ZTEST_CHECK(flash_import_source(nested_child, nested_parent, true, err) != Z_OK);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.self_contains");
    ZTEST_CHECK(fs::exists(u8p(nested_parent + "/top.swf")));

    /* 7. replace_existing = false collision disambiguation and file-vs-dir collision pre-check. */
    const std::string merge_dest = base + "/merge";
    const std::string alt_swf = base + "/alt/Chapter 2.swf";
    write_bytes(u8p(alt_swf), fws_alt);

    err.clear();
    imported_count = 0;
    ZTEST_CHECK_EQ(flash_import_source(scan_dir + "/Chapter 2.swf", merge_dest, false, err, &imported_count), Z_OK);
    ZTEST_CHECK_EQ(imported_count, 1);
    ZTEST_CHECK_EQ(flash_import_source(alt_swf, merge_dest, false, err, &imported_count), Z_OK);
    ZTEST_CHECK_EQ(imported_count, 1);
    ZTEST_CHECK_EQ(flash_import_source(alt_swf, merge_dest, false, err, &imported_count), Z_OK);
    ZTEST_CHECK_EQ(imported_count, 1);

    const FlashLibrary merged_lib = flash_scan_library(merge_dest);
    ZTEST_CHECK_EQ(merged_lib.entries.size(), 3);
    ZTEST_CHECK(fs::exists(u8p(merge_dest + "/Chapter 2.swf")));
    ZTEST_CHECK(fs::exists(u8p(merge_dest + "/Chapter 2 (2).swf")));
    ZTEST_CHECK(fs::exists(u8p(merge_dest + "/Chapter 2 (3).swf")));
    /* Original file contents must NOT have been overwritten. */
    ZTEST_CHECK(read_bytes(u8p(merge_dest + "/Chapter 2.swf")) == fws);
    ZTEST_CHECK(read_bytes(u8p(merge_dest + "/Chapter 2 (2).swf")) == fws_alt);

    /* File-vs-directory type collision when replace_existing = false must fail cleanly. */
    const std::string type_collide_dest = base + "/type_collide";
    write_bytes(u8p(type_collide_dest + "/sub"), fws); /* regular file named "sub" */
    err.clear();
    ZTEST_CHECK(flash_import_source(scan_dir, type_collide_dest, false, err) != Z_OK);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.io");
    ZTEST_CHECK(fs::is_regular_file(u8p(type_collide_dest + "/sub")));

    /* 8. Cancellation callback aborts cleanly without leaving staging or corrupting dest. */
    const std::string cancel_dest = base + "/cancel_dest";
    write_bytes(u8p(cancel_dest + "/existing.swf"), fws);
    {
        CancelCounter cc = {0, 0};
        err.clear();
        ZTEST_CHECK_EQ(flash_import_source(scan_dir, cancel_dest, true, err, &imported_count, cancel_after_n, &cc),
                       Z_ERROR_IO);
        ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.cancelled");
        ZTEST_CHECK(fs::exists(u8p(cancel_dest + "/existing.swf")));
        ZTEST_CHECK(!fs::exists(u8p(cancel_dest + ".importing")));
    }
    {
        CancelCounter cc = {0, 2};
        err.clear();
        ZTEST_CHECK_EQ(flash_import_source(zip_path, cancel_dest, true, err, &imported_count, cancel_after_n, &cc),
                       Z_ERROR_IO);
        ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.cancelled");
        ZTEST_CHECK(fs::exists(u8p(cancel_dest + "/existing.swf")));
        ZTEST_CHECK(!fs::exists(u8p(cancel_dest + ".importing")));
    }

    /* 9. state.toml persistence round-trip, atomic write, and CRLF handling. */
    const std::string save_dir = base + "/saves";
    ZTEST_CHECK(flash_save_last_entry(save_dir, "nested/ep02.swf"));
    ZTEST_CHECK_STR(flash_load_last_entry(save_dir).c_str(), "nested/ep02.swf");
    ZTEST_CHECK(!fs::exists(u8p(save_dir + "/state.toml.tmp")));

    const std::string tricky = "dir\\Chapter 01 \"Quoted\"\tTab.swf";
    ZTEST_CHECK(flash_save_last_entry(save_dir, tricky));
    ZTEST_CHECK_STR(flash_load_last_entry(save_dir).c_str(), tricky.c_str());

    /* Manual CRLF file with trailing spaces should parse cleanly. */
    const std::string crlf_toml = "last_file = \"nested/ep\\\"02\\\".swf\"  \r\n";
    write_bytes(u8p(save_dir + "/state.toml"), crlf_toml.data(), crlf_toml.size());
    ZTEST_CHECK_STR(flash_load_last_entry(save_dir).c_str(), "nested/ep\"02\".swf");

    /* 10. Space-before-dot Windows reserved name, subfolder collision, and corrupt/unsupported inputs. */
    const std::string space_con_zip = base + "/space_con.zip";
    {
        mz_zip_archive zip = {};
        ZTEST_CHECK(mz_zip_writer_init_heap(&zip, 0, 0));
        ZTEST_CHECK(mz_zip_writer_add_mem(&zip, "CON .swf", fws.data(), fws.size(), MZ_BEST_SPEED));
        void *zip_buf = nullptr;
        size_t zip_size = 0;
        ZTEST_CHECK(mz_zip_writer_finalize_heap_archive(&zip, &zip_buf, &zip_size));
        mz_zip_writer_end(&zip);
        write_bytes(u8p(space_con_zip), zip_buf, zip_size);
        std::free(zip_buf);
    }
    err.clear();
    ZTEST_CHECK(flash_import_source(space_con_zip, base + "/space_con_dest", true, err) != Z_OK);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.zip_unsafe");

    const std::string corrupt_zip = base + "/corrupt.zip";
    write_bytes(u8p(corrupt_zip), bad);
    err.clear();
    ZTEST_CHECK(flash_import_source(corrupt_zip, base + "/corrupt_dest", true, err) != Z_OK);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.zip_invalid");

    const std::string unsupported_file = base + "/notes.txt";
    write_bytes(u8p(unsupported_file), bad);
    err.clear();
    ZTEST_CHECK(flash_import_source(unsupported_file, base + "/unsupported_dest", true, err) != Z_OK);
    ZTEST_CHECK_STR(err.c_str(), "launcher.amy.err.unsupported");

    const std::string sub_merge_src = base + "/sub_merge_src";
    const std::string sub_merge_dst = base + "/sub_merge_dst";
    write_bytes(u8p(sub_merge_src + "/arc/ep1.swf"), fws);
    write_bytes(u8p(sub_merge_dst + "/arc/ep1.swf"), fws_alt);
    err.clear();
    imported_count = 0;
    ZTEST_CHECK_EQ(flash_import_source(sub_merge_src, sub_merge_dst, false, err, &imported_count), Z_OK);
    ZTEST_CHECK_EQ(imported_count, 1);
    ZTEST_CHECK_EQ(flash_scan_library(sub_merge_dst).entries.size(), 2);

    fs::remove_all(u8p(base), ec);
    ZTEST_END();
}
