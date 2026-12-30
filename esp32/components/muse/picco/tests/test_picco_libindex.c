/* Host tests for picco_libindex.c. Not built into the firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_libindex.c \
 *      ../picco_libindex.c ../picco_library.c -o /tmp/t && /tmp/t
 */
#include "picco_libindex.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static picco_libidx_rec_t recs[64];
static char pool[8192];
static uint32_t slots[128];
static picco_libidx_builder_t b;

static void add(const char *path, uint32_t size, uint32_t ts)
{
    picco_libidx_entry_t e = { path, size, ts };
    CHECK(picco_libidx_add(&b, &e));
}

int main(void)
{
    picco_libidx_builder_init(&b, recs, 64, pool, sizeof(pool),
                              slots, 128);

    /* Manga chapter folder: 3 pages collapse into one record. */
    add("manga/Gantz Color Ban/Vol.01 Ch.0001 (en) [Box]/001.jpg", 100, 10);
    add("manga/Gantz Color Ban/Vol.01 Ch.0001 (en) [Box]/002.jpg", 200, 20);
    add("manga/Gantz Color Ban/Vol.01 Ch.0001 (en) [Box]/003.png", 300, 15);
    add("manga/Gantz Color Ban/Vol.01 Ch.0002/001.jpg", 50, 30);
    add("manga/Gantz Color Ban/Extra/001.jpg", 10, 40);
    /* .cbz chapter and a standalone book + series book. */
    add("manga/Other Series/Other Series - 005.cbz", 999, 50);
    add("books/Jane Doe - A Special Day.epub", 1234, 60);
    add("books/Dune/Dune - 01.epub", 2000, 70);
    /* Ignored: other shelves, stray files. */
    add("news/today.txt", 1, 1);
    add("manga/Gantz Color Ban/cover.jpg", 1, 1);
    add("books/notes.md", 1, 1);
    add("comics/xkcd/2026-12-17.jpg", 1, 1);
    /* Loose chapter directly on the shelf. */
    add("manga/Loose Series - 003/001.jpg", 10, 80);
    add("manga/Loose Series - 003/002.jpg", 10, 81);

    CHECK(b.rec_count == 7);
    CHECK(b.dropped == 0);
    CHECK(picco_libidx_series_count(&b) == 4); /* Gantz, Other, Dune */

    picco_libidx_sort(&b);
    /* Manga kind first, series grouped, chapters in order, Extra last
     * within Gantz; then books. */
    const char *want_paths[7] = {
        "manga/Gantz Color Ban/Vol.01 Ch.0001 (en) [Box]",
        "manga/Gantz Color Ban/Vol.01 Ch.0002",
        "manga/Gantz Color Ban/Extra",
        "manga/Loose Series - 003",
        "manga/Other Series/Other Series - 005.cbz",
        "books/Dune/Dune - 01.epub",
        "books/Jane Doe - A Special Day.epub",
    };
    for (int i = 0; i < 7; ++i) {
        const char *got = pool + recs[i].path_off;
        if (strcmp(got, want_paths[i])) {
            printf("FAIL order[%d] got '%s' want '%s'\n", i, got,
                   want_paths[i]);
            failures++;
        }
    }
    CHECK(recs[0].pages == 3);
    CHECK(recs[0].size == 600);
    CHECK(recs[0].added_ts == 20); /* newest page */
    CHECK(recs[0].vol_x100 == 100 && recs[0].chapter_x100 == 100);
    CHECK(recs[0].flags & PICCO_LIBIDX_F_PAGES);
    CHECK(recs[0].flags & PICCO_LIBIDX_F_LANG_EN);
    CHECK(strcmp(pool + recs[0].series_off, "Gantz Color Ban") == 0);
    CHECK(strcmp(pool + recs[0].group_off, "Box") == 0);
    /* Series string deduped across the three Gantz records. */
    CHECK(recs[0].series_off == recs[1].series_off);
    CHECK(recs[2].flags & PICCO_LIBIDX_F_SPECIAL);
    CHECK(recs[6].series_id == 0);
    CHECK(strcmp(pool + recs[6].author_off, "Jane Doe") == 0);
    CHECK(recs[0].path_hash ==
          picco_libidx_path_hash(want_paths[0]));

    /* Serialize / open round-trip. */
    static uint8_t buf[16384];
    size_t n = picco_libidx_serialize(&b, 42, buf, sizeof(buf));
    CHECK(n == picco_libidx_serialized_size(&b));
    CHECK(picco_libidx_serialize(&b, 42, buf, 10) == 0);
    picco_libidx_view_t v;
    CHECK(picco_libidx_open(buf, n, &v));
    CHECK(v.rec_count == 7 && v.built_seq == 42);
    const picco_libidx_rec_t *f =
        picco_libidx_find(&v, picco_libidx_path_hash(want_paths[4]));
    CHECK(f && f->chapter_x100 == 500);
    CHECK(picco_libidx_find(&v, 0xdeadbeef) == NULL);
    /* Case-folded identity: variant spelling finds the record,
     * stored hash is the folded hash of any spelling. */
    f = picco_libidx_find_path(&v, "MANGA/OTHER SERIES/OTHER SERIES - 005.CBZ");
    CHECK(f && f->chapter_x100 == 500);
    CHECK(picco_libidx_path_hash("Books/Dune.epub") ==
          picco_libidx_path_hash("books/dune.epub"));
    CHECK(picco_libidx_path_hash_legacy("Books/Dune.epub") !=
          picco_libidx_path_hash_legacy("books/dune.epub"));
    CHECK(picco_libidx_find_path(&v, "books/No Such Book.epub") == NULL);
    CHECK(picco_libidx_find_path(NULL, "books/x.epub") == NULL);
    /* Pre-fold index: record stores the exact-case hash of the
     * indexed spelling; find_path still resolves it under that
     * spelling, and a hash-collision record with a different pool
     * path is never returned. */
    {
        static picco_libidx_rec_t lrecs[2];
        static const char lpool[] = "books/Dune.epub\0books/Other.epub\0";
        memset(lrecs, 0, sizeof(lrecs));
        lrecs[0].path_hash = picco_libidx_path_hash_legacy("books/Dune.epub");
        lrecs[0].path_off = 0;
        /* Collision: same folded hash as the query, foreign path. */
        lrecs[1].path_hash = picco_libidx_path_hash("books/Dune.epub");
        lrecs[1].path_off = 16;
        picco_libidx_view_t lv = {lrecs, 2, lpool, sizeof(lpool), 1};
        const picco_libidx_rec_t *lf =
            picco_libidx_find_path(&lv, "books/Dune.epub");
        CHECK(lf == &lrecs[0]);
        /* Variant spelling against a pre-fold record: neither key
         * matches the stored exact hash, so no hit (the next sync
         * rebuild folds it) -- but never the collision record. */
        CHECK(picco_libidx_find_path(&lv, "BOOKS/DUNE.EPUB") == NULL);
    }
    /* Corruption is rejected, not trusted. */
    buf[0] ^= 0xff;
    CHECK(!picco_libidx_open(buf, n, &v));
    buf[0] ^= 0xff;
    CHECK(!picco_libidx_open(buf, n - 1, &v));

    /* Caps: a tiny builder drops units and says so. */
    picco_libidx_rec_t tiny_recs[1];
    char tiny_pool[256];
    uint32_t tiny_slots[4];
    picco_libidx_builder_t tb;
    picco_libidx_builder_init(&tb, tiny_recs, 1, tiny_pool,
                              sizeof(tiny_pool), tiny_slots, 4);
    picco_libidx_entry_t e1 = { "books/A.epub", 1, 1 };
    picco_libidx_entry_t e2 = { "books/B.epub", 1, 1 };
    CHECK(picco_libidx_add(&tb, &e1));
    CHECK(!picco_libidx_add(&tb, &e2));
    CHECK(tb.dropped == 1 && tb.rec_count == 1);

    /* Pool full mid-fill: the half-filled record must be rolled back,
     * not left with UINT32_MAX offsets that poison serialize/open. */
    picco_libidx_rec_t pf_recs[4];
    char pf_pool[96];
    uint32_t pf_slots[8];
    picco_libidx_builder_t pb;
    picco_libidx_builder_init(&pb, pf_recs, 4, pf_pool, sizeof(pf_pool),
                              pf_slots, 8);
    picco_libidx_entry_t p1 = { "books/Short.epub", 1, 1 };
    picco_libidx_entry_t p2 = {
        "manga/A Rather Long Series Name/Vol.01 Ch.0001 (en)/001.jpg", 1, 1 };
    CHECK(picco_libidx_add(&pb, &p1));
    CHECK(!picco_libidx_add(&pb, &p2));
    CHECK(pb.dropped == 1 && pb.rec_count == 1);
    picco_libidx_sort(&pb);
    static uint8_t pf_buf[4096];
    size_t pn = picco_libidx_serialize(&pb, 7, pf_buf, sizeof(pf_buf));
    CHECK(pn > 0);
    picco_libidx_view_t pv;
    CHECK(picco_libidx_open(pf_buf, pn, &pv));
    CHECK(pv.rec_count == 1);

    /* Crafted header: rec_count whose byte size wraps 32-bit size_t
     * must be rejected, not pass the exact-length check. */
    uint32_t bad_hdr[8];
    memcpy(bad_hdr, pf_buf, sizeof(bad_hdr));
    bad_hdr[2] = 0x04000001u; /* * 64 wraps to 64 on 32-bit */
    memcpy(pf_buf, bad_hdr, sizeof(bad_hdr));
    CHECK(!picco_libidx_open(pf_buf, pn, &pv));

    /* Undersized / non-power-of-two slot table: cap 3 rounds down to
     * 2, the third unit lives outside the table, and re-adding its
     * pages must find it (linear scan), not duplicate the record. */
    picco_libidx_rec_t us_recs[8];
    char us_pool[1024];
    uint32_t us_slots[3];
    picco_libidx_builder_t ub;
    picco_libidx_builder_init(&ub, us_recs, 8, us_pool, sizeof(us_pool),
                              us_slots, 3);
    CHECK(ub.slot_cap == 2);
    const char *us_paths[6] = {
        "manga/S/Ch.1/001.jpg", "manga/S/Ch.2/001.jpg",
        "manga/S/Ch.3/001.jpg", "manga/S/Ch.3/002.jpg",
        "manga/S/Ch.1/002.jpg", "manga/S/Ch.2/002.jpg",
    };
    for (int i = 0; i < 6; ++i) {
        picco_libidx_entry_t ue = { us_paths[i], 10, 1 };
        CHECK(picco_libidx_add(&ub, &ue));
    }
    CHECK(ub.rec_count == 3);
    for (int i = 0; i < 3; ++i)
        CHECK(us_recs[i].pages == 2);

    /* Deep nesting: a volume folder above chapters must not merge
     * them into one unit, and a book three folders deep keeps its
     * real file name (parent = folder above it). */
    picco_libidx_rec_t dn_recs[8];
    char dn_pool[2048];
    uint32_t dn_slots[16];
    picco_libidx_builder_t db;
    picco_libidx_builder_init(&db, dn_recs, 8, dn_pool, sizeof(dn_pool),
                              dn_slots, 16);
    const char *dn_paths[5] = {
        "manga/S/Vol.01/Ch.0001 (en)/001.jpg",
        "manga/S/Vol.01/Ch.0001 (en)/002.jpg",
        "manga/S/Vol.01/Ch.0002 (en)/001.jpg",
        "books/a/b/c/Deep Book.epub",
        "books/a/b/c/Other.epub",
    };
    for (int i = 0; i < 5; ++i) {
        picco_libidx_entry_t de = { dn_paths[i], 10, 1 };
        CHECK(picco_libidx_add(&db, &de));
    }
    CHECK(db.rec_count == 4);
    CHECK(dn_recs[0].pages == 2 && dn_recs[1].pages == 1);
    CHECK(strcmp(dn_pool + dn_recs[0].path_off,
                 "manga/S/Vol.01/Ch.0001 (en)") == 0);
    CHECK(strstr(dn_pool + dn_recs[2].title_off, "Deep Book") != NULL);

    /* Nested category subfolders (Harry reorganized Drive):
     * manga/Cat/Series/Ch/page groups under Series, not Cat;
     * volume folder above chapters groups under the series. */
    picco_libidx_rec_t nn_recs[8];
    char nn_pool[2048];
    uint32_t nn_slots[16];
    picco_libidx_builder_t nb;
    picco_libidx_builder_init(&nb, nn_recs, 8, nn_pool, sizeof(nn_pool),
                              nn_slots, 16);
    const char *nn_paths[4] = {
        "manga/Shonen/Gantz/Vol.01 Ch.0001/001.jpg",
        "manga/Shonen/Gantz/Vol.01 Ch.0002/001.jpg",
        "manga/Gantz/Vol.01/Ch.0003/001.jpg",
        "manga/Shonen/Berserk/Ch.0041/001.jpg",
    };
    for (int i = 0; i < 4; ++i) {
        picco_libidx_entry_t ne = { nn_paths[i], 10, 1 };
        CHECK(picco_libidx_add(&nb, &ne));
    }
    CHECK(nb.rec_count == 4);
    picco_libidx_sort(&nb);
    CHECK(strcmp(nn_pool + nn_recs[0].series_off, "Berserk") == 0);
    CHECK(strcmp(nn_pool + nn_recs[1].series_off, "Gantz") == 0);
    CHECK(nn_recs[1].chapter_x100 == 100);
    CHECK(nn_recs[3].chapter_x100 == 300);

    /* Torn paths (empty/dot components, trailing slash) never alias
     * a unit; "coverage.jpg" is a loose page, not series cover art. */
    picco_libidx_rec_t xx_recs[8];
    char xx_pool[2048];
    uint32_t xx_slots[16];
    picco_libidx_builder_t xb;
    picco_libidx_builder_init(&xb, xx_recs, 8, xx_pool, sizeof(xx_pool),
                              xx_slots, 16);
    const char *xx_paths[5] = {
        "manga//Ch.0001/001.jpg",
        "manga/../books/Evil.epub",
        "manga/S/Ch.0001/",
        "books/./Sneaky.epub",
        "manga/Loose - 001/coverage.jpg",
    };
    for (int i = 0; i < 5; ++i) {
        picco_libidx_entry_t xe = { xx_paths[i], 10, 1 };
        CHECK(picco_libidx_add(&xb, &xe));
    }
    CHECK(xb.rec_count == 1);
    CHECK(strcmp(xx_pool + xx_recs[0].path_off, "manga/Loose - 001") == 0);
    CHECK(picco_libidx_find(NULL, 123) == NULL);

    /* BMP/raw page chapters index like jpg ones (reader scans them). */
    picco_libidx_rec_t bb_recs[4];
    char bb_pool[1024];
    uint32_t bb_slots[8];
    picco_libidx_builder_t bb;
    picco_libidx_builder_init(&bb, bb_recs, 4, bb_pool, sizeof(bb_pool),
                              bb_slots, 8);
    const char *bb_paths[3] = {
        "manga/Bmp Series/Ch.0001/001.bmp",
        "manga/Bmp Series/Ch.0001/002.raw",
        "manga/Bmp Series/Ch.0002/001.BMP",
    };
    for (int i = 0; i < 3; ++i) {
        picco_libidx_entry_t be = { bb_paths[i], 10, 1 };
        CHECK(picco_libidx_add(&bb, &be));
    }
    CHECK(bb.rec_count == 2);
    CHECK(bb_recs[0].pages == 2);

    /* Fullwidth-extension pages/chapters index like ASCII ones:
     * the reader scans "００１．ｊｐｇ", so counts/search must not
     * miss the chapter (or its "．ｃｂｚ" sibling). */
    picco_libidx_rec_t fw_recs[4];
    char fw_pool[1024];
    uint32_t fw_slots[8];
    picco_libidx_builder_t fb;
    picco_libidx_builder_init(&fb, fw_recs, 4, fw_pool, sizeof(fw_pool),
                              fw_slots, 8);
    const char *fw_paths[3] = {
        "manga/Fw Series/Ch.0001/００１．ｊｐｇ",
        "manga/Fw Series/Ch.0001/００２．ｐｎｇ",
        "manga/Fw Series/Ch.0002．ｃｂｚ",
    };
    for (int i = 0; i < 3; ++i) {
        picco_libidx_entry_t fe = { fw_paths[i], 10, 1 };
        CHECK(picco_libidx_add(&fb, &fe));
    }
    CHECK(fb.rec_count == 2);
    CHECK(fw_recs[0].pages == 2);

    /* Cover art any case/name/depth never becomes a series chapter;
     * manga .zip chapters and mobi/azw3/fb2 books index like the
     * shelf lists them; a books-shelf .zip does not. */
    picco_libidx_rec_t cc_recs[8];
    char cc_pool[2048];
    uint32_t cc_slots[16];
    picco_libidx_builder_t cb;
    picco_libidx_builder_init(&cb, cc_recs, 8, cc_pool, sizeof(cc_pool),
                              cc_slots, 16);
    const char *cc_paths[8] = {
        "manga/Series/Cover.jpg",
        "manga/Series/COVER-1.png",
        "manga/Cat/Series/folder.jpg",
        "manga/Series/poster.jpg",
        "manga/Series/Series - 007.zip",
        "books/Old Book.mobi",
        "books/New Book.azw3",
        "books/Stray Archive.zip",
    };
    for (int i = 0; i < 8; ++i) {
        picco_libidx_entry_t ce = { cc_paths[i], 10, 1 };
        CHECK(picco_libidx_add(&cb, &ce));
    }
    CHECK(cb.rec_count == 3);

    /* Recent order: open_seq, then added_ts, stable by index. */
    picco_libidx_rec_t rr[5];
    memset(rr, 0, sizeof(rr));
    rr[0].open_seq = 1; rr[0].added_ts = 100;
    rr[1].open_seq = 3; rr[1].added_ts = 50;
    rr[2].open_seq = 3; rr[2].added_ts = 90;
    rr[3].open_seq = 3; rr[3].added_ts = 90;
    rr[4].open_seq = 0; rr[4].added_ts = 999;
    uint32_t order[5];
    picco_libidx_recent_order(rr, 5, order);
    CHECK(order[0] == 2 && order[1] == 3 && order[2] == 1 &&
          order[3] == 0 && order[4] == 4);
    picco_libidx_recent_order(NULL, 5, order);   /* no crash */
    picco_libidx_recent_order(rr, 0, order);

    /* Shelf cap victim: a recently-opened book the mtime cap cut
     * evicts the lowest open_seq row (oldest mtime on a tie), and
     * only when its seq actually beats that row. */
    {
        uint32_t seqs[4] = { 10, 0, 0, 7 };
        uint32_t mts[4] = { 900, 500, 300, 950 };
        CHECK(picco_libidx_recent_victim(seqs, mts, 4, 20) == 2);
        CHECK(picco_libidx_recent_victim(seqs, mts, 4, 0) == -1);
        seqs[1] = 5; seqs[2] = 6;
        CHECK(picco_libidx_recent_victim(seqs, mts, 4, 5) == -1);
        CHECK(picco_libidx_recent_victim(seqs, mts, 4, 6) == 1);
        CHECK(picco_libidx_recent_victim(NULL, mts, 4, 6) == -1);
        CHECK(picco_libidx_recent_victim(seqs, NULL, 4, 6) == -1);
        CHECK(picco_libidx_recent_victim(seqs, mts, 0, 6) == -1);
    }

    /* Audit bundle: stray art, case, volume folders, duplicate
     * book, add-after-sort, CRC/sanity on open. */
    {
        static picco_libidx_rec_t ar[16];
        static char ap[4096];
        static uint32_t as[32];
        picco_libidx_builder_t ab;
        picco_libidx_builder_init(&ab, ar, 16, ap, sizeof(ap), as, 32);
        const char *paths[] = {
            "manga/S/front.jpg",            /* stray: no series ghost */
            "manga/S/thumb.png",
            "manga/S/001.jpg",              /* loose page in series */
            "Manga/Gantz/Vol.02/Ch.0001/001.jpg",
            "manga/gantz/Vol.01/Ch.0002/001.jpg",
            "manga/Berserk/Volume 01/Ch.0001/001.jpg",
            "manga/Gantz/Volume 01/Ch.0003/001.jpg",
            "manga/S/Ch.0001/cover.jpg",    /* chapter cover = page */
            "manga/S/Ch.0001/001.jpg",
            "books/Dune.epub",
            "books/Dune.epub",              /* duplicate: size once */
            "BOOKS/Other.epub",
            "books/Extensionless",
            "manga/S/Ch.0002/._002.jpg",    /* AppleDouble: not a page */
            "books/._Ghost.epub",
        };
        for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
            picco_libidx_entry_t e = { paths[i], 100, 1 };
            CHECK(picco_libidx_add(&ab, &e));
        }
        CHECK(ab.rec_count == 8);
        picco_libidx_sort(&ab);
        /* Vol.01 Ch.2 before Vol.02 Ch.1 (volume kept). */
        int g1 = -1, g2 = -1;
        for (size_t i = 0; i < ab.rec_count; i++) {
            if (strstr(ap + ar[i].path_off, "Vol.02")) g2 = (int)i;
            if (strstr(ap + ar[i].path_off, "Vol.01/Ch.0002")) g1 = (int)i;
            if (strcmp(ap + ar[i].path_off, "books/Dune.epub") == 0)
                CHECK(ar[i].size == 100);
            if (strstr(ap + ar[i].path_off, "Ch.0001") &&
                strstr(ap + ar[i].path_off, "manga/S/"))
                CHECK(ar[i].pages == 2);
        }
        CHECK(g1 >= 0 && g2 > g1);
        /* Add after sort must not duplicate the unit. */
        picco_libidx_entry_t e = { "manga/S/Ch.0001/002.jpg", 100, 2 };
        CHECK(picco_libidx_add(&ab, &e));
        CHECK(ab.rec_count == 8);
        /* Serialize/open round-trip; corrupt record rejected. */
        static uint8_t buf[8192];
        size_t n = picco_libidx_serialize(&ab, 7, buf, sizeof(buf));
        CHECK(n > 32);
        picco_libidx_view_t v;
        CHECK(picco_libidx_open(buf, n, &v));
        CHECK(v.rec_count == 8 && v.built_seq == 7);
        buf[32 + 20] ^= 0xFF; /* flip a record byte: CRC catches */
        CHECK(!picco_libidx_open(buf, n, &v));
        CHECK(v.recs == NULL && v.rec_count == 0);
    }

    /* Unseen-format pages (webp/gif/avif/tif/heic): the reader counts
     * them as pages it cannot show (chapter never marks read), so the
     * index must count them too — a webp-only chapter used to be
     * invisible to search/counts/Fav-Recent while listing on the
     * shelf, and a mixed chapter's page count under-reported. */
    {
        static picco_libidx_rec_t ur[16];
        static char up[4096];
        static uint32_t us[32];
        picco_libidx_builder_t ub;
        picco_libidx_builder_init(&ub, ur, 16, up, sizeof(up), us, 32);
        const char *paths[] = {
            "manga/Web Series/Ch.0001/001.webp",
            "manga/Web Series/Ch.0001/002.WEBP",
            "manga/Web Series/Ch.0002/001.jpg",
            "manga/Web Series/Ch.0002/002.gif",
            "manga/Web Series/Ch.0002/003.avif",
            "manga/Web Series/Ch.0003/001.heic",
            "manga/Web Series/Ch.0003/002.tif",
            "manga/Web Series/Ch.0003/003.tiff",
            "manga/Web Series/Ch.0003/004.heif",
            "manga/Web Series/cover.webp",  /* stray art: no ghost */
            "manga/Web Series/001.webp",    /* loose page: no ghost */
        };
        for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
            picco_libidx_entry_t e = { paths[i], 100, 1 };
            CHECK(picco_libidx_add(&ub, &e));
        }
        CHECK(ub.rec_count == 3);
        picco_libidx_sort(&ub);
        if (ub.rec_count == 3) {
            CHECK(ur[0].pages == 2);   /* webp-only chapter */
            CHECK(ur[1].pages == 3);   /* jpg + gif + avif */
            CHECK(ur[2].pages == 4);   /* heic/tif/tiff/heif */
            CHECK(ur[0].flags & PICCO_LIBIDX_F_PAGES);
        }
    }

    /* Case-only variants are one FAT file: unit_rec compares paths
     * case-insensitively, so the slot probe must hash case-folded
     * too, or "Books/dune.epub" duplicates "books/Dune.epub" and
     * manga pages under case-variant folders split into two
     * records. Also after sort (slot rebuild) and with the stored
     * path_hash staying exact-case for the reader .pos join. */
    {
        static picco_libidx_rec_t kr[8];
        static char kp[2048];
        static uint32_t ks[128];
        picco_libidx_builder_t kb;
        picco_libidx_builder_init(&kb, kr, 8, kp, sizeof(kp), ks, 128);
        const char *paths[] = {
            "books/Dune.epub",
            "Books/dune.epub",
            "manga/Gantz/Ch.0001/001.jpg",
            "Manga/gantz/CH.0001/002.jpg",
        };
        for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
            picco_libidx_entry_t e = { paths[i], 100, 1 };
            CHECK(picco_libidx_add(&kb, &e));
        }
        CHECK(kb.rec_count == 2);
        picco_libidx_sort(&kb);
        picco_libidx_entry_t e = { "MANGA/GANTZ/ch.0001/003.jpg", 100, 2 };
        CHECK(picco_libidx_add(&kb, &e));
        CHECK(kb.rec_count == 2);
        for (size_t i = 0; i < kb.rec_count; i++) {
            if (strstr(kp + kr[i].path_off, "h.0001"))
                CHECK(kr[i].pages == 3);
            CHECK(kr[i].path_hash ==
                  picco_libidx_path_hash(kp + kr[i].path_off));
        }
    }

    /* Replace guard: an empty-but-valid manifest (items:[]) must not
     * wipe a good index to 0 records; partial/dropped never replace;
     * a first sync with no previous index may still write empty. */
    CHECK(picco_libidx_replace_ok(true, 120, 0, 120, true));
    CHECK(!picco_libidx_replace_ok(true, 0, 0, 120, true));
    CHECK(picco_libidx_replace_ok(true, 0, 0, 0, true));
    CHECK(!picco_libidx_replace_ok(false, 120, 0, 120, true));
    CHECK(!picco_libidx_replace_ok(true, 120, 3, 120, true));
    CHECK(!picco_libidx_replace_ok(false, 0, 0, 0, true));
    /* Total shrink: local-dominant index (30 manifest + 70 local)
     * after Harry deletes the locals via USB/SD. A complete local
     * walk proves the deletion, so replacement must proceed or
     * the index freezes forever; an incomplete walk (budget/
     * cancel/opendir) still refuses. Manifest shrink is guarded
     * separately (shrink_refused on manifest counts). */
    CHECK(picco_libidx_replace_ok(true, 30, 0, 100, true));
    CHECK(!picco_libidx_replace_ok(true, 30, 0, 100, false));
    CHECK(picco_libidx_replace_ok(true, 60, 0, 120, false));
    CHECK(picco_libidx_replace_ok(true, 5, 0, 20, false));
    CHECK(picco_libidx_shrink_refused(59, 120));
    CHECK(!picco_libidx_shrink_refused(60, 120));

    /* prev_unknown heal: a torn index header/sidecar must not freeze
     * Search/counts forever, but healing must never launder a halved
     * manifest into the trusted sidecar baseline. Valid sidecar:
     * heal iff the manifest is not shrink-refused vs prev_manifest.
     * Header only (sidecar torn): heal iff manifest*2 >= prev_total
     * (prev_manifest <= prev_total, so not provably halved). Both
     * torn: no baseline, fail closed. Empty/partial never heal. */
    /* torn header, valid sidecar, healthy manifest heals */
    CHECK(picco_libidx_heal_ok(true, 120, false, 0, true, 120));
    CHECK(picco_libidx_heal_ok(true, 60, false, 0, true, 120));
    /* halved manifest vs valid sidecar still blocks */
    CHECK(!picco_libidx_heal_ok(true, 59, false, 0, true, 120));
    /* torn sidecar, valid header: manifest*2 >= prev_total heals */
    CHECK(picco_libidx_heal_ok(true, 60, true, 120, false, 0));
    CHECK(picco_libidx_heal_ok(true, 120, true, 120, false, 0));
    /* provably halved vs total blocks (locals could explain some,
     * but a halved manifest must not become the new baseline) */
    CHECK(!picco_libidx_heal_ok(true, 59, true, 120, false, 0));
    /* both torn: no baseline, fail closed however healthy it looks */
    CHECK(!picco_libidx_heal_ok(true, 500, false, 0, false, 0));
    /* empty manifest never heals, either baseline */
    CHECK(!picco_libidx_heal_ok(true, 0, false, 0, true, 120));
    CHECK(!picco_libidx_heal_ok(true, 0, true, 0, false, 0));
    /* partial pass never heals */
    CHECK(!picco_libidx_heal_ok(false, 120, false, 0, true, 120));
    CHECK(!picco_libidx_heal_ok(false, 120, true, 120, false, 0));
    /* valid sidecar wins over a stale/larger header total: locals
     * inflated prev_total, manifest vs prev_manifest is the test */
    CHECK(picco_libidx_heal_ok(true, 30, true, 200, true, 30));
    CHECK(!picco_libidx_heal_ok(true, 14, true, 200, true, 30));

    /* Duplicate manifest page entry counts once with page scratch
     * (exact and case-only repeats; FAT is case-insensitive), a
     * distinct page still counts, and a newer duplicate stamp
     * still lands. */
    {
        static picco_libidx_rec_t dr[8];
        static char dp[4096];
        static uint32_t ds[32];
        static uint64_t dps[64];
        picco_libidx_builder_t db2;
        picco_libidx_builder_init(&db2, dr, 8, dp, sizeof(dp), ds, 32);
        picco_libidx_builder_page_scratch(&db2, dps, 64);
        picco_libidx_entry_t p1 = { "manga/Gantz/Ch.0001/001.jpg", 100, 10 };
        picco_libidx_entry_t p1b = { "MANGA/GANTZ/CH.0001/001.JPG", 100, 20 };
        picco_libidx_entry_t p2 = { "manga/Gantz/Ch.0001/002.jpg", 50, 10 };
        CHECK(picco_libidx_add(&db2, &p1));
        CHECK(picco_libidx_add(&db2, &p1));
        CHECK(picco_libidx_add(&db2, &p1b));
        CHECK(picco_libidx_add(&db2, &p2));
        CHECK(db2.rec_count == 1);
        CHECK(dr[0].pages == 2);
        CHECK(dr[0].size == 150);
        CHECK(dr[0].added_ts == 20);
    }

    /* Local-only scan eligibility: USB/upload/SD adds under the
     * shelves index beside Drive items; staging/hidden/other
     * folders never do. */
    CHECK(picco_libidx_local_scan_path("books/Local Book.epub"));
    CHECK(picco_libidx_local_scan_path("Manga/Series/Ch.1/001.jpg"));
    CHECK(!picco_libidx_local_scan_path("news/story.txt"));
    CHECK(!picco_libidx_local_scan_path("books/.hidden.epub"));
    CHECK(!picco_libidx_local_scan_path("books/sub/.draft.epub"));
    CHECK(!picco_libidx_local_scan_path("books/book.epub.part"));
    CHECK(!picco_libidx_local_scan_path("books/book.epub.bak"));
    CHECK(!picco_libidx_local_scan_path("books"));
    CHECK(!picco_libidx_local_scan_path(NULL));

    /* Orphan .bak canonical: a crash between the download swap's
     * two renames parks the only copy of a book/page in .bak;
     * the local scan restores it under its canonical name. Only
     * a .bak whose stripped name is itself a scannable shelf
     * file qualifies — never .part, hidden, or other shelves. */
    {
        char canon[320];
        CHECK(picco_libidx_bak_canonical(
                  "manga/Gantz/Ch.0001/001.jpg.bak", canon, sizeof(canon)));
        CHECK(strcmp(canon, "manga/Gantz/Ch.0001/001.jpg") == 0);
        CHECK(picco_libidx_bak_canonical("books/Dune.epub.BAK",
                                         canon, sizeof(canon)));
        CHECK(strcmp(canon, "books/Dune.epub") == 0);
        CHECK(!picco_libidx_bak_canonical("books/Dune.epub.part",
                                          canon, sizeof(canon)));
        CHECK(!picco_libidx_bak_canonical("books/Dune.epub",
                                          canon, sizeof(canon)));
        CHECK(!picco_libidx_bak_canonical("comics/xkcd/1.png.bak",
                                          canon, sizeof(canon)));
        CHECK(!picco_libidx_bak_canonical("books/.hidden.epub.bak",
                                          canon, sizeof(canon)));
        CHECK(!picco_libidx_bak_canonical("manga/S/001.jpg.bak.bak",
                                          canon, sizeof(canon)));
        CHECK(!picco_libidx_bak_canonical(NULL, canon, sizeof(canon)));
        CHECK(!picco_libidx_bak_canonical("books/Dune.epub.bak",
                                          canon, 8));
    }

    if (failures)
        printf("%d failures\n", failures);
    else
        printf("all libindex tests passed\n");
    return failures ? 1 : 0;
}
