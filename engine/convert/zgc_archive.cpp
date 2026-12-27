#include "engine/zgc_archive.h"

#include <xxhash.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace zgc {

namespace {
const uint8_t kRecordDirectory = 0x80;
const uint8_t kRecordPacked = 0x40;
const uint8_t kRecordLengthMask = 0x3F;
const size_t kMaxDepth = 16;
} // namespace

namespace {

struct RootEntry {
    std::string name;
    ZdExtent extent;
};

void collect_root(void *user, const char *name, const ZdExtent *extent) {
    if (!extent->is_directory)
        static_cast<std::vector<RootEntry> *>(user)->push_back({name, *extent});
}

/* An archive piece is a root file whose extension is two digits: the group and the piece.
 * The boot executable has the same shape and is told apart by its name in the boot
 * configuration. The pieces are found by shape so that no title appears in this code. */
bool piece_numbers(const std::string &name, int *group, int *piece, std::string *stem) {
    size_t dot = name.rfind('.');
    if (dot == std::string::npos || name.size() != dot + 3)
        return false;
    char g = name[dot + 1], p = name[dot + 2];
    if (g < '0' || g > '9' || p < '0' || p > '9')
        return false;
    *group = g - '0';
    *piece = p - '0';
    *stem = name.substr(0, dot);
    return true;
}

} // namespace

int ArchiveGroup::open(ZdDisc *disc, int group, ArchiveNames names, const char *root_prefix) {
    disc_ = disc;
    names_ = names;
    root_ = root_prefix ? root_prefix : "";
    pieces_.clear();
    files_.clear();
    directory_sectors_ = 0;
    total_sectors_ = 0;
    base_lba_ = 0;
    image_sectors_ = 0;
    pieces_contiguous_ = false;
    files_past_pieces_ = 0;
    ZdDiscInfo info;
    zd_info(disc, &info);
    std::vector<RootEntry> root;
    int result = zd_list(disc, "", collect_root, &root);
    if (result != Z_OK)
        return result;
    /* The stem shared by the most piece-shaped files names the archive set. */
    std::string archive_stem;
    size_t best = 0;
    for (const RootEntry &candidate : root) {
        int g, p;
        std::string stem;
        if (candidate.name == info.boot_file || !piece_numbers(candidate.name, &g, &p, &stem))
            continue;
        size_t count = 0;
        for (const RootEntry &other : root) {
            int og, op;
            std::string other_stem;
            if (other.name != info.boot_file && piece_numbers(other.name, &og, &op, &other_stem) && other_stem == stem)
                count++;
        }
        if (count > best) {
            best = count;
            archive_stem = stem;
        }
    }
    uint64_t sector = 0;
    for (int piece = 0; piece < 10; piece++) {
        const RootEntry *found = nullptr;
        for (const RootEntry &entry : root) {
            int g, p;
            std::string stem;
            if (piece_numbers(entry.name, &g, &p, &stem) && stem == archive_stem && g == group && p == piece)
                found = &entry;
        }
        if (!found)
            break;
        if (found->extent.size % ZD_SECTOR_SIZE != 0)
            return Z_ERROR_CORRUPT;
        pieces_.push_back({found->extent, sector});
        sector += found->extent.size / ZD_SECTOR_SIZE;
    }
    if (pieces_.empty())
        return Z_ERROR_NOT_FOUND;
    total_sectors_ = sector;
    /* On a disc image, the original console reads files by raw LBA relative to piece 0 without
     * checking the ISO 9660 sizes of the data pieces. Patched images sometimes append resized
     * files past the group's pieces without updating the piece extents; track the disc image
     * extent from piece 0 so those files can still be read when they lie within the image. */
    if (info.kind != ZD_KIND_FOLDER && pieces_[0].extent.location < info.sector_count) {
        base_lba_ = pieces_[0].extent.location;
        image_sectors_ = info.sector_count - base_lba_;
        pieces_contiguous_ = true;
        for (const Piece &p : pieces_) {
            if (p.extent.location != base_lba_ + p.first_sector) {
                pieces_contiguous_ = false;
                break;
            }
        }
    }

    uint8_t first[ZD_SECTOR_SIZE];
    result = read_bytes(0, first, sizeof(first));
    if (result != Z_OK)
        return result;
    directory_sectors_ = first[0];
    if (directory_sectors_ == 0 || directory_sectors_ > total_sectors_)
        return Z_ERROR_FORMAT;
    std::vector<uint8_t> directory(static_cast<size_t>(directory_sectors_) * ZD_SECTOR_SIZE);
    result = read_bytes(0, directory.data(), directory.size());
    if (result != Z_OK)
        return result;
    return parse_directory(directory);
}

namespace {

/* Applies a name record of the Changes form to the text at name, which ends with a zero
 * byte, and returns the new length. The text lives in a buffer of the size of the game's own. */
bool expand_name(char *name, size_t room, const uint8_t *record, size_t record_size, size_t *length) {
    if (record_size < 1)
        return false;
    uint8_t count = record[0];
    size_t old = std::strlen(name);
    if (count == 0) {
        size_t n = 0;
        while (1 + n < record_size && record[1 + n] != 0)
            n++;
        if (1 + n >= record_size || n + 1 > room)
            return false;
        std::memcpy(name, record + 1, n);
        name[n] = 0;
        *length = n;
        return true;
    }
    size_t back = static_cast<size_t>(count >> 4) + 1, carried = count & 0xF;
    if (back > old || 1 + carried > record_size)
        return false;
    size_t start = old - back;
    if (start + carried + 1 > room)
        return false;
    /* Bytes written past the old end need a new end. Inside the old name the rest stays. */
    std::memcpy(name + start, record + 1, carried);
    if (start + carried > old)
        name[start + carried] = 0;
    *length = std::strlen(name);
    return true;
}

} // namespace

int ArchiveGroup::parse_directory(const std::vector<uint8_t> &directory) {
    /* The path being built, as the game builds it: one buffer and the start of the name at
     * each depth. A name that a record changes is the text left at that start. */
    char path[256];
    size_t start[kMaxDepth + 1];
    size_t depth = 0;
    path[0] = 0;
    start[0] = 0;
    size_t pos = 1;
    while (pos < directory.size() && directory[pos] != 0) {
        uint8_t flags = directory[pos];
        size_t length = flags & kRecordLengthMask;
        if (flags & kRecordDirectory) {
            if (length < 2 || pos + length > directory.size())
                return Z_ERROR_FORMAT;
            size_t up = directory[pos + 1];
            if (up > depth)
                return Z_ERROR_FORMAT;
            if (up != 0) {
                depth -= up;
                path[start[depth + 1] - 1] = 0; /* the separator after the name at this depth */
            }
            size_t name_length = 0;
            if (names_ == ArchiveNames::Whole) {
                name_length = length - 2;
                if (start[depth] + name_length + 2 > sizeof(path))
                    return Z_ERROR_FORMAT;
                std::memcpy(path + start[depth], &directory[pos + 2], name_length);
                path[start[depth] + name_length] = 0;
            } else if (!expand_name(path + start[depth], sizeof(path) - start[depth] - 2, &directory[pos + 2],
                                    length - 2, &name_length)) {
                return Z_ERROR_FORMAT;
            }
            size_t end = start[depth] + name_length;
            path[end] = '\\';
            path[end + 1] = 0;
            if (++depth > kMaxDepth)
                return Z_ERROR_FORMAT;
            start[depth] = end + 1;
            pos += length;
            continue;
        }
        bool packed = (flags & kRecordPacked) != 0;
        size_t tail = packed ? 10 : 7;
        if (length < 1 || pos + length + tail > directory.size())
            return Z_ERROR_FORMAT;
        size_t name_length = 0;
        if (names_ == ArchiveNames::Whole) {
            name_length = length - 1;
            if (start[depth] + name_length + 1 > sizeof(path))
                return Z_ERROR_FORMAT;
            std::memcpy(path + start[depth], &directory[pos + 1], name_length);
            path[start[depth] + name_length] = 0;
        } else if (!expand_name(path + start[depth], sizeof(path) - start[depth] - 1, &directory[pos + 1], length - 1,
                                &name_length)) {
            return Z_ERROR_FORMAT;
        }
        ArchiveFile file;
        file.path = root_ + path;
        const uint8_t *p = &directory[pos + length];
        file.sector =
            static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16);
        file.stored_size = static_cast<uint32_t>(p[3]) | (static_cast<uint32_t>(p[4]) << 8) |
                           (static_cast<uint32_t>(p[5]) << 16) | (static_cast<uint32_t>(p[6]) << 24);
        file.packed = packed;
        file.unpacked_size = packed ? (static_cast<uint32_t>(p[7]) | (static_cast<uint32_t>(p[8]) << 8) |
                                       (static_cast<uint32_t>(p[9]) << 16))
                                    : file.stored_size;
        uint64_t end_sector =
            file.sector + (static_cast<uint64_t>(file.stored_size) + ZD_SECTOR_SIZE - 1) / ZD_SECTOR_SIZE;
        if (file.sector < directory_sectors_)
            return Z_ERROR_CORRUPT;
        if (end_sector > total_sectors_) {
            if (image_sectors_ == 0 || end_sector > image_sectors_)
                return Z_ERROR_CORRUPT;
            if (file.sector < total_sectors_ && !pieces_contiguous_)
                return Z_ERROR_CORRUPT;
            files_past_pieces_++;
        }
        files_.push_back(std::move(file));
        pos += length + tail;
    }
    return Z_OK;
}

int ArchiveGroup::read_raw_bytes(uint64_t position, void *out, size_t size) const {
    const uint64_t limit = image_sectors_ * ZD_SECTOR_SIZE;
    if (position > limit || size > limit - position)
        return Z_ERROR_RANGE;
    uint8_t *dst = static_cast<uint8_t *>(out);
    uint64_t lba = base_lba_ + position / ZD_SECTOR_SIZE;
    size_t in_sector = static_cast<size_t>(position % ZD_SECTOR_SIZE);
    uint8_t sector[ZD_SECTOR_SIZE];
    if (in_sector != 0) {
        int result = zd_read_sectors(disc_, lba, 1, sector);
        if (result != Z_OK)
            return result;
        size_t n = std::min(size, static_cast<size_t>(ZD_SECTOR_SIZE) - in_sector);
        std::memcpy(dst, sector + in_sector, n);
        dst += n;
        size -= n;
        lba++;
    }
    while (size >= ZD_SECTOR_SIZE) {
        uint32_t count = static_cast<uint32_t>(std::min<uint64_t>(size / ZD_SECTOR_SIZE, 1u << 16));
        int result = zd_read_sectors(disc_, lba, count, dst);
        if (result != Z_OK)
            return result;
        dst += static_cast<size_t>(count) * ZD_SECTOR_SIZE;
        size -= static_cast<size_t>(count) * ZD_SECTOR_SIZE;
        lba += count;
    }
    if (size > 0) {
        int result = zd_read_sectors(disc_, lba, 1, sector);
        if (result != Z_OK)
            return result;
        std::memcpy(dst, sector, size);
    }
    return Z_OK;
}

int ArchiveGroup::read_bytes(uint64_t position, void *out, size_t size) const {
    uint8_t *dst = static_cast<uint8_t *>(out);
    while (size > 0) {
        /* The piece that holds this position. */
        const Piece *piece = nullptr;
        for (const Piece &p : pieces_) {
            uint64_t start = p.first_sector * ZD_SECTOR_SIZE;
            if (position >= start && position < start + p.extent.size)
                piece = &p;
        }
        if (!piece) {
            if (image_sectors_ > 0 && position >= total_sectors_ * ZD_SECTOR_SIZE)
                return read_raw_bytes(position, dst, size);
            return Z_ERROR_RANGE;
        }
        uint64_t in_piece = position - piece->first_sector * ZD_SECTOR_SIZE;
        size_t n = static_cast<size_t>(std::min<uint64_t>(size, piece->extent.size - in_piece));
        int result = zd_read(disc_, &piece->extent, in_piece, dst, n);
        if (result != Z_OK)
            return result;
        dst += n;
        position += n;
        size -= n;
    }
    return Z_OK;
}

int ArchiveGroup::read(const ArchiveFile &file, uint64_t offset, void *out, size_t size) const {
    if (offset > file.stored_size || size > file.stored_size - offset)
        return Z_ERROR_RANGE;
    return read_bytes(static_cast<uint64_t>(file.sector) * ZD_SECTOR_SIZE + offset, out, size);
}

int ArchiveGroup::read_directory(std::vector<uint8_t> &out) const {
    out.resize(static_cast<size_t>(directory_sectors_) * ZD_SECTOR_SIZE);
    return read_bytes(0, out.data(), out.size());
}

int ArchiveGroup::directory_hash(uint8_t out[16]) const {
    std::vector<uint8_t> directory(static_cast<size_t>(directory_sectors_) * ZD_SECTOR_SIZE);
    int result = read_bytes(0, directory.data(), directory.size());
    if (result != Z_OK)
        return result;
    XXH128_canonical_t canonical;
    XXH128_canonicalFromHash(&canonical, XXH3_128bits(directory.data(), directory.size()));
    std::memcpy(out, canonical.digest, 16);
    return Z_OK;
}

} // namespace zgc
