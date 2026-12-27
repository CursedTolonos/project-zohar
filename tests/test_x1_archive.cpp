#include "synthetic_iso.h"
#include "x1_archive.h"
#include "ztest.h"

#include <filesystem>
#include <fstream>

/* Builds a directory piece and a data piece and reads them back through a folder source. */
static void dir_record(std::vector<uint8_t> &d, int up, const char *name) {
    d.push_back(static_cast<uint8_t>(0x80 | (2 + std::strlen(name))));
    d.push_back(static_cast<uint8_t>(up));
    d.insert(d.end(), name, name + std::strlen(name));
}
static void file_record(std::vector<uint8_t> &d, const char *name, uint32_t sector, uint32_t stored, int unpacked) {
    d.push_back(static_cast<uint8_t>((unpacked >= 0 ? 0x40 : 0) | (1 + std::strlen(name))));
    d.insert(d.end(), name, name + std::strlen(name));
    for (int i = 0; i < 3; i++)
        d.push_back(static_cast<uint8_t>(sector >> (8 * i)));
    for (int i = 0; i < 4; i++)
        d.push_back(static_cast<uint8_t>(stored >> (8 * i)));
    if (unpacked >= 0)
        for (int i = 0; i < 3; i++)
            d.push_back(static_cast<uint8_t>(unpacked >> (8 * i)));
}

static void write_bytes(const std::filesystem::path &path, const uint8_t *p, size_t n) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(p), static_cast<std::streamsize>(n));
}

static void changes_file_record(std::vector<uint8_t> &d, const char *name, uint32_t sector, uint32_t stored) {
    size_t len = std::strlen(name);
    d.push_back(static_cast<uint8_t>(1 + len + 2));
    d.push_back(0);
    d.insert(d.end(), name, name + len);
    d.push_back(0);
    for (int i = 0; i < 3; i++)
        d.push_back(static_cast<uint8_t>(sector >> (8 * i)));
    for (int i = 0; i < 4; i++)
        d.push_back(static_cast<uint8_t>(stored >> (8 * i)));
}

int main(int argc, char **argv) {
    std::filesystem::path dir = std::filesystem::path(argc > 1 ? argv[1] : ".") / "test_x1_archive_work";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);

    std::vector<uint8_t> a = synthetic_iso::pattern(3000, 1), b = synthetic_iso::pattern(5000, 2),
                         c = synthetic_iso::pattern(100, 3);
    std::vector<uint8_t> directory;
    directory.push_back(1); /* one directory sector */
    file_record(directory, "root.bin", 1, 3000, -1);
    dir_record(directory, 0, "chr");
    dir_record(directory, 0, "pc");
    file_record(directory, "model.chr", 3, 5000, 9000);
    dir_record(directory, 2, "map"); /* leaves pc and chr */
    file_record(directory, "m.id", 6, 100, -1);
    directory.push_back(0);
    directory.resize(2048, 0);
    /* Sectors 1-2 hold a, sector 3 on is split: the data piece ends after sector 3, the next piece continues. */
    std::vector<uint8_t> data(6 * 2048, 0);
    std::memcpy(&data[0], a.data(), a.size());
    std::memcpy(&data[2 * 2048], b.data(), b.size());
    std::memcpy(&data[5 * 2048], c.data(), c.size());
    auto write = [&](const char *name, const uint8_t *p, size_t n) { write_bytes(dir / name, p, n); };
    write("ARCHIVE.00", directory.data(), directory.size());
    write("ARCHIVE.01", data.data(), 3 * 2048);
    write("ARCHIVE.02", data.data() + 3 * 2048, 3 * 2048);

    int error = 0;
    ZdDisc *disc = zd_open(dir.string().c_str(), &error);
    ZTEST_CHECK(disc != nullptr);
    x1::ArchiveGroup group;
    ZTEST_CHECK_EQ(group.open(disc, 0), Z_OK);
    ZTEST_CHECK_EQ(group.files_past_pieces(), 0);
    ZTEST_CHECK_EQ(group.files().size(), 3);
    if (group.files().size() == 3) {
        const auto &f = group.files();
        ZTEST_CHECK_STR(f[0].path.c_str(), "data\\root.bin");
        ZTEST_CHECK_STR(f[1].path.c_str(), "data\\chr\\pc\\model.chr");
        ZTEST_CHECK_STR(f[2].path.c_str(), "data\\map\\m.id");
        ZTEST_CHECK(f[1].packed && f[1].unpacked_size == 9000 && !f[0].packed);
        std::vector<uint8_t> got(5000);
        /* This file crosses from the first data piece into the second. */
        ZTEST_CHECK_EQ(group.read(f[1], 0, got.data(), 5000), Z_OK);
        ZTEST_CHECK(got == b);
        ZTEST_CHECK_EQ(group.read(f[2], 0, got.data(), 100), Z_OK);
        ZTEST_CHECK(std::memcmp(got.data(), c.data(), 100) == 0);
        ZTEST_CHECK_EQ(group.read(f[2], 50, got.data(), 51), Z_ERROR_RANGE);
    }
    x1::ArchiveGroup absent;
    ZTEST_CHECK_EQ(absent.open(disc, 1), Z_ERROR_NOT_FOUND);
    zd_close(disc);

    /* A folder source cannot read past its pieces' extents and refuses overflowing entries. */
    {
        std::filesystem::path folder_overflow = dir / "folder_overflow";
        std::filesystem::create_directories(folder_overflow);
        std::vector<uint8_t> bad_dir;
        bad_dir.push_back(1);
        file_record(bad_dir, "past.bin", 4, 2048, -1);
        bad_dir.push_back(0);
        bad_dir.resize(2048, 0);
        write_bytes(folder_overflow / "ARCHIVE.00", bad_dir.data(), bad_dir.size());
        write_bytes(folder_overflow / "ARCHIVE.01", data.data(), 2 * 2048);
        ZdDisc *fdisc = zd_open(folder_overflow.string().c_str(), &error);
        ZTEST_CHECK(fdisc != nullptr);
        if (fdisc) {
            x1::ArchiveGroup g;
            ZTEST_CHECK_EQ(g.open(fdisc, 0), Z_ERROR_CORRUPT);
            zd_close(fdisc);
        }
    }

    /* A patched disc image where resized files are appended to the end of the ISO without
     * extending the ISO 9660 extents of the archive pieces.
     * Layout in the ISO (starting at LBA 20):
     *   ARCHIVE.00 (1 sector, LBA 20)
     *   ARCHIVE.01 (2 sectors, LBA 21..22)  -> group 0 pieces end at LBA 23 (total_sectors = 3)
     *   ARCHIVE.10 (1 sector, LBA 23)
     *   ARCHIVE.11 (2 sectors, LBA 24..25)  -> group 1 pieces end at LBA 26 (total_sectors = 3)
     *   appended tail (8 sectors, LBA 26..33):
     *     - LBAs 25..27 (group 1 sectors 2..4): file spanning from ARCHIVE.11 into the tail
     *     - LBAs 28..30 (group 0 sectors 8..10): file in group 0 fully in the tail
     *     - LBAs 31..33 (group 1 sectors 8..10): file in group 1 fully in the tail */
    {
        std::vector<uint8_t> g0_in = synthetic_iso::pattern(3000, 10);
        std::vector<uint8_t> g0_tail = synthetic_iso::pattern(5000, 11);
        std::vector<uint8_t> g1_span = synthetic_iso::pattern(5500, 12);
        std::vector<uint8_t> g1_tail = synthetic_iso::pattern(4500, 13);

        std::vector<uint8_t> g0_dir;
        g0_dir.push_back(1);
        file_record(g0_dir, "in.bin", 1, static_cast<uint32_t>(g0_in.size()), -1);
        file_record(g0_dir, "tail.bin", 8, static_cast<uint32_t>(g0_tail.size()), -1);
        g0_dir.push_back(0);
        g0_dir.resize(2048, 0);

        std::vector<uint8_t> g0_piece1(2 * 2048, 0);
        std::memcpy(g0_piece1.data(), g0_in.data(), g0_in.size());

        std::vector<uint8_t> g1_dir;
        g1_dir.push_back(1);
        changes_file_record(g1_dir, "span.bin", 2, static_cast<uint32_t>(g1_span.size()));
        changes_file_record(g1_dir, "tail2.bin", 8, static_cast<uint32_t>(g1_tail.size()));
        g1_dir.push_back(0);
        g1_dir.resize(2048, 0);

        std::vector<uint8_t> g1_piece1(2 * 2048, 0);
        /* Sector 2 of group 1 is the second sector of ARCHIVE.11 (offset 2048). */
        std::memcpy(g1_piece1.data() + 2048, g1_span.data(), 2048);

        std::vector<uint8_t> iso = synthetic_iso::build(
            {{"ARCHIVE.00", g0_dir}, {"ARCHIVE.01", g0_piece1}, {"ARCHIVE.10", g1_dir}, {"ARCHIVE.11", g1_piece1}}, {});
        const size_t tail_base = iso.size();
        iso.resize(tail_base + 8 * 2048, 0);
        /* Rest of g1_span (bytes 2048..5499) sits at LBAs 26..27. */
        std::memcpy(&iso[tail_base], g1_span.data() + 2048, g1_span.size() - 2048);
        /* g0_tail sits at LBAs 28..30, g1_tail at LBAs 31..33. */
        std::memcpy(&iso[tail_base + 2 * 2048], g0_tail.data(), g0_tail.size());
        std::memcpy(&iso[tail_base + 5 * 2048], g1_tail.data(), g1_tail.size());

        std::filesystem::path iso_path = dir / "patched.iso";
        write_bytes(iso_path, iso.data(), iso.size());
        ZdDisc *pdisc = zd_open(iso_path.string().c_str(), &error);
        ZTEST_CHECK(pdisc != nullptr);
        if (pdisc) {
            x1::ArchiveGroup g0;
            ZTEST_CHECK_EQ(g0.open(pdisc, 0), Z_OK);
            ZTEST_CHECK_EQ(g0.files_past_pieces(), 1);
            ZTEST_CHECK_EQ(g0.files().size(), 2);
            if (g0.files().size() == 2) {
                std::vector<uint8_t> got(g0_in.size());
                ZTEST_CHECK_EQ(g0.read(g0.files()[0], 0, got.data(), got.size()), Z_OK);
                ZTEST_CHECK(got == g0_in);
                got.resize(g0_tail.size());
                ZTEST_CHECK_EQ(g0.read(g0.files()[1], 0, got.data(), got.size()), Z_OK);
                ZTEST_CHECK(got == g0_tail);
                /* Partial unaligned reads crossing sector boundaries in the appended region. */
                std::vector<uint8_t> slice(2500);
                ZTEST_CHECK_EQ(g0.read(g0.files()[1], 1234, slice.data(), slice.size()), Z_OK);
                ZTEST_CHECK(std::memcmp(slice.data(), g0_tail.data() + 1234, slice.size()) == 0);
                /* Single-sector unaligned read entirely within one appended sector. */
                std::vector<uint8_t> small(300);
                ZTEST_CHECK_EQ(g0.read(g0.files()[1], 2100, small.data(), small.size()), Z_OK);
                ZTEST_CHECK(std::memcmp(small.data(), g0_tail.data() + 2100, small.size()) == 0);
                ZTEST_CHECK_EQ(g0.read(g0.files()[1], g0_tail.size() - 10, small.data(), 11), Z_ERROR_RANGE);
            }

            zgc::ArchiveGroup g1;
            ZTEST_CHECK_EQ(g1.open(pdisc, 1, zgc::ArchiveNames::Changes, ""), Z_OK);
            ZTEST_CHECK_EQ(g1.files_past_pieces(), 2);
            ZTEST_CHECK_EQ(g1.files().size(), 2);
            if (g1.files().size() == 2) {
                std::vector<uint8_t> got(g1_span.size());
                ZTEST_CHECK_EQ(g1.read(g1.files()[0], 0, got.data(), got.size()), Z_OK);
                ZTEST_CHECK(got == g1_span);
                /* Unaligned read crossing from ARCHIVE.11 into the appended tail. */
                std::vector<uint8_t> cross(3000);
                ZTEST_CHECK_EQ(g1.read(g1.files()[0], 1000, cross.data(), cross.size()), Z_OK);
                ZTEST_CHECK(std::memcmp(cross.data(), g1_span.data() + 1000, cross.size()) == 0);
                got.resize(g1_tail.size());
                ZTEST_CHECK_EQ(g1.read(g1.files()[1], 0, got.data(), got.size()), Z_OK);
                ZTEST_CHECK(got == g1_tail);
            }
            zd_close(pdisc);
        }

        /* Truncating the ISO so the appended file extends past the image end must fail as corrupt. */
        iso.resize(iso.size() - 2048);
        std::filesystem::path trunc_path = dir / "truncated.iso";
        write_bytes(trunc_path, iso.data(), iso.size());
        ZdDisc *tdisc = zd_open(trunc_path.string().c_str(), &error);
        ZTEST_CHECK(tdisc != nullptr);
        if (tdisc) {
            /* Group 0 still fits (ends at LBA 31), group 1's tail2.bin now goes past the image end. */
            x1::ArchiveGroup g0;
            ZTEST_CHECK_EQ(g0.open(tdisc, 0), Z_OK);
            zgc::ArchiveGroup g1;
            ZTEST_CHECK_EQ(g1.open(tdisc, 1, zgc::ArchiveNames::Changes, ""), Z_ERROR_CORRUPT);
            zd_close(tdisc);
        }
    }

    /* Non-contiguous pieces: a file spanning from inside the pieces past total_sectors_ is refused,
     * while a file starting past total_sectors_ still resolves relative to piece 0's LBA. */
    {
        std::vector<uint8_t> filler(2048, 0xCC);
        std::vector<uint8_t> piece1(2048, 0xAA);
        std::vector<uint8_t> tail = synthetic_iso::pattern(2500, 14);
        std::vector<uint8_t> dir_span;
        dir_span.push_back(1);
        file_record(dir_span, "badspan.bin", 1, 3000, -1);
        dir_span.push_back(0);
        dir_span.resize(2048, 0);

        std::vector<uint8_t> iso =
            synthetic_iso::build({{"ARCHIVE.00", dir_span}, {"GAP.BIN", filler}, {"ARCHIVE.01", piece1}}, {});
        const size_t tail_base = iso.size();
        iso.resize(tail_base + 2 * 2048, 0);
        std::memcpy(&iso[tail_base], tail.data(), tail.size());

        std::filesystem::path noncontig_path = dir / "noncontig.iso";
        write_bytes(noncontig_path, iso.data(), iso.size());
        ZdDisc *ndisc = zd_open(noncontig_path.string().c_str(), &error);
        ZTEST_CHECK(ndisc != nullptr);
        if (ndisc) {
            x1::ArchiveGroup g;
            ZTEST_CHECK_EQ(g.open(ndisc, 0), Z_ERROR_CORRUPT);
            zd_close(ndisc);
        }

        /* Replace the directory so the file starts at LBA 23 (sector 3 from ARCHIVE.00 at LBA 20). */
        std::vector<uint8_t> dir_tail;
        dir_tail.push_back(1);
        file_record(dir_tail, "tail.bin", 3, static_cast<uint32_t>(tail.size()), -1);
        dir_tail.push_back(0);
        dir_tail.resize(2048, 0);
        std::memcpy(&iso[20 * 2048], dir_tail.data(), dir_tail.size());
        write_bytes(noncontig_path, iso.data(), iso.size());
        ndisc = zd_open(noncontig_path.string().c_str(), &error);
        ZTEST_CHECK(ndisc != nullptr);
        if (ndisc) {
            x1::ArchiveGroup g;
            ZTEST_CHECK_EQ(g.open(ndisc, 0), Z_OK);
            ZTEST_CHECK_EQ(g.files_past_pieces(), 1);
            std::vector<uint8_t> got(tail.size());
            ZTEST_CHECK_EQ(g.read(g.files()[0], 0, got.data(), got.size()), Z_OK);
            ZTEST_CHECK(got == tail);
            zd_close(ndisc);
        }
    }

    std::filesystem::remove_all(dir);
    ZTEST_END();
}
