/* Host test: cc -Wall -Wextra -Werror -I.. test_picco_reader_logic.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "../picco_reader_logic.h"

static int cmp_calls;
static int cmp_int(const void *a, const void *b)
{
    cmp_calls++;
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

/* Minimal BMP header (54 bytes, DIB 40) for decode tests. */
static void bmp_hdr(uint8_t *b, int32_t w, int32_t h, uint16_t bpp,
                    uint32_t data_off, uint32_t colors_used)
{
    memset(b, 0, 54);
    b[0] = 'B'; b[1] = 'M';
    memcpy(b + 10, &data_off, 4);
    uint32_t dib = 40;
    memcpy(b + 14, &dib, 4);
    memcpy(b + 18, &w, 4);
    memcpy(b + 22, &h, 4);
    uint16_t planes = 1;
    memcpy(b + 26, &planes, 2);
    memcpy(b + 28, &bpp, 2);
    memcpy(b + 46, &colors_used, 4);
}

int main(void)
{
    const uint32_t chaps[] = {0, 1000, 2500, 4000};
    size_t out = 999;

    /* Next chapter: from inside, from a heading, and from one byte
     * before a heading (must land on it, not skip it). */
    assert(picco_reader_chapter_target(chaps, 4, 100, 1, 5000, &out) && out == 1000);
    assert(picco_reader_chapter_target(chaps, 4, 1000, 1, 5000, &out) && out == 2500);
    assert(picco_reader_chapter_target(chaps, 4, 999, 1, 5000, &out) && out == 1000);
    assert(!picco_reader_chapter_target(chaps, 4, 4000, 1, 5000, &out));
    assert(!picco_reader_chapter_target(chaps, 4, 4999, 1, 5000, &out));

    /* Previous: well into a chapter -> its start; at its start ->
     * the chapter before; at the book start -> no move. */
    assert(picco_reader_chapter_target(chaps, 4, 2000, -1, 5000, &out) && out == 1000);
    assert(picco_reader_chapter_target(chaps, 4, 1100, -1, 5000, &out) && out == 0);
    assert(picco_reader_chapter_target(chaps, 4, 2500, -1, 5000, &out) && out == 1000);
    assert(!picco_reader_chapter_target(chaps, 4, 0, -1, 5000, &out));

    /* No chapters: 10% steps, tiny books still move, ends refuse. */
    assert(picco_reader_chapter_target(NULL, 0, 0, 1, 5000, &out) && out == 500);
    assert(picco_reader_chapter_target(NULL, 0, 4600, 1, 5000, &out) == false);
    assert(picco_reader_chapter_target(NULL, 0, 300, -1, 5000, &out) && out == 0);
    assert(picco_reader_chapter_target(NULL, 0, 0, 1, 5, &out) && out == 1);
    assert(!picco_reader_chapter_target(chaps, 4, 5000, 1, 5000, &out));
    assert(!picco_reader_chapter_target(chaps, 4, 0, 1, 0, &out));

    /* Page history: full stack drops the oldest, never freezes --
     * Prev after 100 turns must land on page 99, not page 64. */
    {
        size_t hist[64];
        int hlen = 0;
        for (size_t i = 0; i < 100; i++)
            picco_reader_history_push(hist, &hlen, 64, i * 650);
        assert(hlen == 64);
        assert(hist[hlen - 1] == 99 * 650);
        assert(hist[0] == 36 * 650);
        picco_reader_history_push(NULL, &hlen, 64, 1);
        picco_reader_history_push(hist, NULL, 64, 1);
        picco_reader_history_push(hist, &hlen, 0, 1);
        assert(hlen == 64 && hist[hlen - 1] == 99 * 650);
    }

    /* Plain-text load retry caps: the caller always tries the
     * exact size first, so a book under the 256 KB floor still
     * gets its attempt (the old loop condition skipped allocation
     * entirely and every txt/md under 256 KB failed NO_MEM).
     * After a failed attempt: halve, never below the floor, and
     * give up at the floor. */
    assert(picco_reader_load_retry_cap(1000) == 0);
    assert(picco_reader_load_retry_cap(256 * 1024 - 1) == 0);
    assert(picco_reader_load_retry_cap(256 * 1024) == 0);
    assert(picco_reader_load_retry_cap(256 * 1024 + 1) == 256 * 1024);
    assert(picco_reader_load_retry_cap(300 * 1024) == 256 * 1024);
    assert(picco_reader_load_retry_cap(1024 * 1024) == 512 * 1024);
    assert(picco_reader_load_retry_cap(4 * 1024 * 1024) == 2 * 1024 * 1024);
    assert(picco_reader_load_retry_cap(0) == 0);

    /* Prev-page snap: word boundary, start, long token, CJK. */
    const char *txt = "alpha beta gamma delta epsilon zeta eta theta";
    size_t off = strlen(txt);
    size_t t = picco_reader_prev_snap(txt, off, 10);
    assert(t > 0 && txt[t - 1] == ' ');          /* starts a word */
    assert(picco_reader_prev_snap(txt, 5, 650) == 0);
    assert(picco_reader_prev_snap(txt, 0, 650) == 0);
    char token[200];
    memset(token, 'x', sizeof(token) - 1);
    token[sizeof(token) - 1] = '\0';
    assert(picco_reader_prev_snap(token, 199, 50) == 149);
    const char *cjk = "\xe4\xb8\xad\xe6\x96\x87\xe4\xb8\xad\xe6\x96\x87"
                      "\xe4\xb8\xad\xe6\x96\x87\xe4\xb8\xad\xe6\x96\x87";
    t = picco_reader_prev_snap(cjk, strlen(cjk), 7);
    assert(((unsigned char)cjk[t] & 0xC0) != 0x80);   /* not mid-sequence */
    /* Bounded snap: an offset far past the loaded window (failed
     * window reload after preserve-release) must clamp to the
     * window, never read past it. */
    assert(picco_reader_prev_snap_bounded(txt, off, 100000, 10) ==
           picco_reader_prev_snap(txt, off, 10));
    assert(picco_reader_prev_snap_bounded(txt, off, off, 10) ==
           picco_reader_prev_snap(txt, off, 10));
    assert(picco_reader_prev_snap_bounded(txt, 0, 100000, 10) == 0);
    assert(picco_reader_prev_snap_bounded(NULL, 0, 100000, 10) == 0);
    /* Window contains: a page turn may only commit (and save) an
     * offset the loaded window can render; a failed reload that
     * leaves the target outside must roll back, not blank+save. */
    assert(picco_reader_window_contains(1000, 500, 1000));
    assert(picco_reader_window_contains(1000, 500, 1499));
    assert(!picco_reader_window_contains(1000, 500, 999));
    assert(!picco_reader_window_contains(1000, 500, 1500));
    assert(!picco_reader_window_contains(1000, 0, 1000));
    assert(!picco_reader_window_contains(0, 500, (size_t)-1));
    /* Delete: forget place/cache only after removal lands, so a
     * failed delete keeps the book and its reading state. */
    assert(!picco_reader_forget_after_delete(false));
    assert(picco_reader_forget_after_delete(true));
    /* Delete-forget capture: the forget list is captured BEFORE
     * removal (stat/opendir fail on the just-deleted path, so a
     * post-delete walk wrote no journal tombstone and cleared no
     * child chapter state). Root always captured; descendants only
     * when listable units (page images hold no state of their own).
     * State hash must stay the FNV-1a the .pos/.mread filenames use,
     * or captured entries would clear the wrong files. */
    assert(picco_forget_capture_wanted(true, false));
    assert(picco_forget_capture_wanted(false, true));
    assert(!picco_forget_capture_wanted(false, false));
    assert(picco_reader_state_hash("") == 2166136261u);
    assert(picco_reader_state_hash("a") ==
           (2166136261u ^ (uint32_t)'a') * 16777619u);
    assert(picco_reader_state_hash("/sdcard/books/x.epub") !=
           picco_reader_state_hash("/sdcard/books/y.epub"));
    /* Case-folded identity: variants share the state key (FAT is
     * case-insensitive), different paths do not, non-ASCII bytes
     * stay exact (only A-Z folds). Legacy hash keeps exact case. */
    assert(picco_reader_state_hash("/sdcard/Manga/Gantz E/Vol.01") ==
           picco_reader_state_hash("/sdcard/manga/gantz e/vol.01"));
    assert(picco_reader_state_hash("/sdcard/BOOKS/Dune.EPUB") ==
           picco_reader_state_hash("/sdcard/books/dune.epub"));
    assert(picco_reader_state_hash("/sdcard/books/Dune.epub") !=
           picco_reader_state_hash("/sdcard/books/Dune2.epub"));
    assert(picco_reader_state_hash("/sdcard/books/Caf\xc3\xa9.epub") ==
           picco_reader_state_hash("/sdcard/BOOKS/CAF\xc3\xa9.EPUB"));
    assert(picco_reader_state_hash("/sdcard/books/Caf\xc3\xa9.epub") !=
           picco_reader_state_hash("/sdcard/books/Caf\xc3\x89.epub"));
    assert(picco_reader_state_hash_legacy("/sdcard/Books/Dune.epub") !=
           picco_reader_state_hash_legacy("/sdcard/books/dune.epub"));
    assert(picco_reader_state_hash_legacy("/sdcard/books/dune.epub") ==
           picco_reader_state_hash("/sdcard/books/dune.epub"));
    assert(picco_reader_state_hash(NULL) == 2166136261u);
    /* Owner check: spelling variant validates, foreign path (hash
     * collision) rejects, non-ASCII exact. */
    assert(picco_path_ci_equal("/sdcard/Manga/Gantz E",
                               "/sdcard/manga/gantz e"));
    assert(!picco_path_ci_equal("/sdcard/manga/gantz e",
                                "/sdcard/manga/gantz f"));
    assert(!picco_path_ci_equal("/sdcard/books/a.epub",
                                "/sdcard/books/a.epub.bak"));
    assert(picco_path_ci_equal("", ""));
    assert(!picco_path_ci_equal(NULL, "/sdcard/books/a.epub"));
    assert(!picco_path_ci_equal("/sdcard/books/Caf\xc3\xa9",
                                "/sdcard/books/Caf\xc3\x89"));
    /* Merge table: places take newer mtime, tie takes larger;
     * finished/total markers always take the max. */
    assert(picco_state_ext_is_place("pos"));
    assert(picco_state_ext_is_place("mpos"));
    assert(!picco_state_ext_is_place("bread"));
    assert(!picco_state_ext_is_place("mread"));
    assert(!picco_state_ext_is_place("mpag"));
    assert(!picco_state_ext_is_place(NULL));
    /* place: src newer wins even when smaller; dst newer wins
     * even when smaller; tie -> larger either way. */
    assert(picco_state_merge_value(true, 5, 200, 40, 100) == 5);
    assert(picco_state_merge_value(true, 40, 100, 5, 200) == 5);
    assert(picco_state_merge_value(true, 40, 100, 5, 100) == 40);
    assert(picco_state_merge_value(true, 5, 100, 40, 100) == 40);
    assert(picco_state_merge_value(true, 7, 100, 7, 100) == 7);
    /* marker: max regardless of mtime (either finished wins). */
    assert(picco_state_merge_value(false, 30, 100, 12, 999) == 30);
    assert(picco_state_merge_value(false, 12, 999, 30, 100) == 30);
    assert(picco_state_merge_value(false, 0, 999, 30, 100) == 30);
    /* State filename parser: exts, .bak, FAT case variants; junk
     * (journal/index/marker/.tmp/short hash/bad ext) rejected. */
    {
        uint32_t h = 0;
        char ext[8];
        bool bak = true;
        assert(picco_state_filename_parse("0123abcd.mpos", &h, ext,
                                          sizeof(ext), &bak));
        assert(h == 0x0123abcdu && strcmp(ext, "mpos") == 0 && !bak);
        assert(picco_state_filename_parse("DEADBEEF.BREAD.BAK", &h, ext,
                                          sizeof(ext), &bak));
        assert(h == 0xdeadbeefu && strcmp(ext, "bread") == 0 && bak);
        assert(picco_state_filename_parse("00000001.mpag.bak", &h, ext,
                                          sizeof(ext), &bak) && bak);
        assert(!picco_state_filename_parse("journal.txt", &h, ext,
                                           sizeof(ext), &bak));
        assert(!picco_state_filename_parse("library.idx", &h, ext,
                                           sizeof(ext), &bak));
        assert(!picco_state_filename_parse(".casefold-v1", &h, ext,
                                           sizeof(ext), &bak));
        assert(!picco_state_filename_parse("0123abcd.pos.tmp", &h, ext,
                                           sizeof(ext), &bak));
        assert(!picco_state_filename_parse("0123abc.pos", &h, ext,
                                           sizeof(ext), &bak));
        assert(!picco_state_filename_parse("0123abcd.poss", &h, ext,
                                           sizeof(ext), &bak));
        assert(!picco_state_filename_parse("0123abcd.pos.bak2", &h, ext,
                                           sizeof(ext), &bak));
        assert(!picco_state_filename_parse("0123abcg.pos", &h, ext,
                                           sizeof(ext), &bak));
        assert(!picco_state_filename_parse(NULL, &h, ext,
                                           sizeof(ext), &bak));
    }
    {
        picco_forget_entry_t list[4];
        size_t n = 0;
        picco_forget_entry_t a = {11, 101, 12, 102, false};
        picco_forget_entry_t b = {22, 202, 23, 203, true};
        picco_forget_entry_t a2 = {11, 101, 12, 102, true};
        /* Same folded key, different legacy spelling: stays
         * separate or one spelling's legacy cleanup is dropped. */
        picco_forget_entry_t a3 = {11, 101, 13, 103, true};
        picco_forget_entry_t c = {33, 303, 34, 304, true};
        picco_forget_entry_t d = {44, 404, 45, 405, true};
        assert(picco_forget_list_add(list, 4, &n, a) && n == 1);
        assert(picco_forget_list_add(list, 4, &n, b) && n == 2);
        /* Exact duplicate merges (tombstone ORs), no new slot. */
        assert(picco_forget_list_add(list, 4, &n, a2) && n == 2);
        assert(list[0].tombstone);
        assert(picco_forget_list_add(list, 4, &n, a3) && n == 3);
        assert(picco_forget_list_add(list, 4, &n, c) && n == 4);
        /* Full: refused, list untouched, caller logs the overflow. */
        assert(!picco_forget_list_add(list, 4, &n, d) && n == 4);
        assert(!picco_forget_list_add(NULL, 4, &n, d));
        assert(!picco_forget_list_add(list, 4, NULL, d));
    }

    /* BMP fit: upscale small, downscale big, letterbox, degenerate. */
    int dw, dh, ox, oy;
    picco_bmp_fit_dims(240, 400, 480, 800, &dw, &dh, &ox, &oy);
    assert(dw == 480 && dh == 800 && ox == 0 && oy == 0);
    picco_bmp_fit_dims(960, 1600, 480, 800, &dw, &dh, &ox, &oy);
    assert(dw == 480 && dh == 800 && ox == 0 && oy == 0);
    picco_bmp_fit_dims(800, 480, 480, 800, &dw, &dh, &ox, &oy);
    assert(dw == 480 && dh == 288 && ox == 0 && oy == 256);
    picco_bmp_fit_dims(100, 10000, 480, 800, &dw, &dh, &ox, &oy);
    assert(dw == 8 && dh == 800 && ox == 236 && oy == 0);
    picco_bmp_fit_dims(0, 0, 480, 800, &dw, &dh, &ox, &oy);
    assert(dw == 480 && dh == 800);

    /* In-memory BMP decode (CBZ entries): 24bpp bottom-up 2x2
     * (top red/green, bottom blue/white), palette 8bpp, 1bpp,
     * top-down 32bpp with zero alpha, and refusals. */
    {
        uint8_t bmp[80];
        uint8_t gray[16];
        bmp_hdr(bmp, 2, 2, 24, 54, 0);
        uint8_t px24[] = {255,0,0, 255,255,255, 0,0,   /* bottom: blue, white */
                          0,0,255, 0,255,0, 0,0};      /* top: red, green */
        memcpy(bmp + 54, px24, sizeof(px24));
        memset(gray, 0xAA, sizeof(gray));
        assert(picco_bmp_decode_gray_mem(bmp, 54 + sizeof(px24), gray, 2, 2));
        assert(gray[0] == 76 && gray[1] == 149);       /* red, green */
        assert(gray[2] == 28 && gray[3] == 255);       /* blue, white */
        assert(!picco_bmp_decode_gray_mem(bmp, 53, gray, 2, 2));
        bmp[0] = 'Z';
        assert(!picco_bmp_decode_gray_mem(bmp, 54 + sizeof(px24), gray, 2, 2));
        bmp[0] = 'B';
        bmp[30] = 1;                                   /* RLE compression */
        assert(!picco_bmp_decode_gray_mem(bmp, 54 + sizeof(px24), gray, 2, 2));

        bmp_hdr(bmp, 2, 1, 8, 62, 2);
        uint8_t pal[] = {0,0,0,0, 255,255,255,0};      /* black, white */
        memcpy(bmp + 54, pal, sizeof(pal));
        bmp[62] = 0; bmp[63] = 1; bmp[64] = 0; bmp[65] = 0;
        assert(picco_bmp_decode_gray_mem(bmp, 66, gray, 2, 1));
        assert(gray[0] == 0 && gray[1] == 255);

        bmp_hdr(bmp, 8, 1, 1, 62, 2);
        memcpy(bmp + 54, pal, sizeof(pal));
        bmp[62] = 0xAA; bmp[63] = 0; bmp[64] = 0; bmp[65] = 0;
        assert(picco_bmp_decode_gray_mem(bmp, 66, gray, 8, 1));
        assert(gray[0] == 255 && gray[1] == 0 && gray[7] == 0);   /* 0xAA MSB-first */

        bmp_hdr(bmp, 1, -2, 32, 54, 0);                /* top-down */
        uint8_t px32[] = {0,0,0,0, 255,255,255,0};     /* alpha ignored */
        memcpy(bmp + 54, px32, sizeof(px32));
        assert(picco_bmp_decode_gray_mem(bmp, 62, gray, 1, 2));
        assert(gray[0] == 0 && gray[1] == 255);

        /* Truncated bottom-up (the common orientation): the file
         * tail that is missing holds the TOP rows, so breaking on
         * the first missing row placeholdered the whole page even
         * though the bottom rows are present. Present rows render,
         * missing rows stay white. */
        bmp_hdr(bmp, 2, 2, 24, 54, 0);
        memcpy(bmp + 54, px24, 8);                     /* bottom row only */
        memset(gray, 0xAA, sizeof(gray));
        assert(picco_bmp_decode_gray_mem(bmp, 62, gray, 2, 2));
        assert(gray[0] == 255 && gray[1] == 255);      /* top missing: white */
        assert(gray[2] == 28 && gray[3] == 255);       /* blue, white */

        /* A colors_used past 2^31 must clamp to the palette size,
         * not wrap negative and skip the palette entirely. */
        assert(picco_bmp_palette_entries(8, 0xFFFFFFFFu, 40,
                                         54 + 256 * 4) == 256);
    }

    /* 16bpp BMPs (ffmpeg rgb555le comp0 / rgb565le+bgr565le
     * BI_BITFIELDS comp3, 2x2) decode via generic masks instead
     * of placeholdering while counted seen. Top row gray 79/150
     * (555: 79/154), bottom 28/242. */
    {
        uint8_t gray[4];
        static const uint8_t bmp555[] = {66,77,62,0,0,0,0,0,0,0,54,0,0,0,40,0,0,0,2,0,0,0,2,0,0,0,1,0,16,0,0,0,0,0,8,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,82,4,191,123,96,45,165,82};
        assert(picco_bmp_decode_gray_mem(bmp555, sizeof(bmp555), gray, 2, 2));
        assert(gray[0] == 79 && gray[1] == 154);
        assert(gray[2] == 28 && gray[3] == 242);
        static const uint8_t bmp565[] = {66,77,74,0,0,0,0,0,0,0,66,0,0,0,40,0,0,0,2,0,0,0,2,0,0,0,1,0,16,0,3,0,0,0,8,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,248,0,0,224,7,0,0,31,0,0,0,146,8,127,247,192,90,37,165};
        assert(picco_bmp_decode_gray_mem(bmp565, sizeof(bmp565), gray, 2, 2));
        assert(gray[0] == 79 && gray[1] == 150);
        assert(gray[2] == 28 && gray[3] == 242);
        static const uint8_t bmpbgr[] = {66,77,74,0,0,0,0,0,0,0,66,0,0,0,40,0,0,0,2,0,0,0,2,0,0,0,1,0,16,0,3,0,0,0,8,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,248,0,0,224,7,0,0,31,0,0,0,146,8,127,247,192,90,37,165};
        assert(picco_bmp_decode_gray_mem(bmpbgr, sizeof(bmpbgr), gray, 2, 2));
        assert(gray[0] == 79 && gray[2] == 28);
        /* Hand-built 32bpp BI_BITFIELDS, RGBA masks (R low byte):
         * generic mask extraction, not fixed BGRA order. */
        uint8_t bmp32[66 + 8];
        bmp_hdr(bmp32, 2, 1, 32, 66, 0);
        uint32_t comp3 = 3, rm = 0x000000FFu, gm = 0x0000FF00u,
                 bm = 0x00FF0000u;
        memcpy(bmp32 + 30, &comp3, 4);
        memcpy(bmp32 + 54, &rm, 4);
        memcpy(bmp32 + 58, &gm, 4);
        memcpy(bmp32 + 62, &bm, 4);
        uint32_t px[2] = {0x000000FFu, 0x00FF0000u};  /* red, blue */
        memcpy(bmp32 + 66, px, sizeof(px));
        assert(picco_bmp_decode_gray_mem(bmp32, sizeof(bmp32), gray, 2, 1));
        assert(gray[0] == 76 && gray[1] == 28);
        /* Overlapping/zero masks refuse, not garbage. */
        memcpy(bmp32 + 58, &rm, 4);
        assert(!picco_bmp_decode_gray_mem(bmp32, sizeof(bmp32), gray, 2, 1));
    }

    /* Manga read state: unread / in progress / read / grown. */
    {
        int pg = -1, pgs = -1;
        assert(picco_manga_state_decide(0, false, 0, 48, false, &pg, &pgs) == 0);
        assert(pg == 0 && pgs == 0);
        assert(picco_manga_state_decide(0, true, 0, 48, false, &pg, &pgs) == 1);
        assert(pg == 1 && pgs == 48);            /* page 1 counts */
        assert(picco_manga_state_decide(0, true, 11, 48, false, &pg, &pgs) == 1);
        assert(pg == 12 && pgs == 48);
        assert(picco_manga_state_decide(0, true, 11, 0, false, &pg, &pgs) == 1);
        assert(pg == 12 && pgs == 0);            /* cbz, total unknown */
        assert(picco_manga_state_decide(48, true, 47, 48, false, &pg, &pgs) == 2);
        assert(pg == 48 && pgs == 48);
        assert(picco_manga_state_decide(48, true, 47, 0, false, &pg, &pgs) == 2);
        /* Grew after finishing: in progress again at the old end. */
        assert(picco_manga_state_decide(48, true, 47, 60, false, &pg, &pgs) == 1);
        assert(pg == 48 && pgs == 60);
        assert(picco_manga_state_decide(48, false, 0, 60, false, &pg, &pgs) == 1);
        assert(pg == 48 && pgs == 60);
        /* Position past a shrunk chapter clamps. */
        assert(picco_manga_state_decide(0, true, 99, 48, false, &pg, &pgs) == 1);
        assert(pg == 48 && pgs == 48);
        assert(picco_manga_state_decide(48, true, 47, -3, false, NULL, NULL) == 2);
        /* Replaced after finishing, same page count: in progress,
         * not Read -- Delete-all-read must not take the new
         * edition. Also with no saved position, and shrunk. */
        assert(picco_manga_state_decide(48, true, 47, 48, true, &pg, &pgs) == 1);
        assert(pg == 48 && pgs == 48);
        assert(picco_manga_state_decide(48, false, 0, 48, true, &pg, &pgs) == 1);
        assert(pg == 48 && pgs == 48);
        assert(picco_manga_state_decide(48, true, 47, 40, true, &pg, &pgs) == 1);
        assert(pg == 40 && pgs == 40);
        /* Replaced flag with no finish marker changes nothing. */
        assert(picco_manga_state_decide(0, false, 0, 48, true, &pg, &pgs) == 0);
        /* Journal overlay: a journal finish restores Read only when
         * the marker state says unread (marker mirrored away). It
         * must never override a demotion to in-progress -- a grown,
         * incomplete, or replaced chapter/book re-entering the Read
         * deletion queue loses unseen pages. Same join for books. */
        assert(picco_journal_overlay_state(0, true) == 2);
        assert(picco_journal_overlay_state(0, false) == 0);
        assert(picco_journal_overlay_state(1, true) == 1);
        assert(picco_journal_overlay_state(1, false) == 1);
        assert(picco_journal_overlay_state(2, true) == 2);
        assert(picco_journal_overlay_state(2, false) == 2);
        /* End to end: grown chapter demotes to 1, overlay keeps 1. */
        int grown = picco_manga_state_decide(44, true, 43, 50, false, &pg, &pgs);
        assert(grown == 1 && picco_journal_overlay_state(grown, true) == 1);
        int swapped = picco_manga_state_decide(44, true, 43, 44, true, &pg, &pgs);
        assert(swapped == 1 && picco_journal_overlay_state(swapped, true) == 1);
        /* Book marker: replaced/grown after finishing demotes out
         * of the Read deletion queue; untouched stays finished;
         * unknown mtimes fail closed; no marker is unread. */
        assert(picco_book_marker_state(5000, 2000, 1000) == 1);
        assert(picco_book_marker_state(5000, 1000, 2000) == 2);
        assert(picco_book_marker_state(5000, 1000, 1000) == 2);
        assert(picco_book_marker_state(5000, 0, 1000) == 1);
        assert(picco_book_marker_state(5000, 1000, 0) == 1);
        assert(picco_book_marker_state(0, 2000, 1000) == 0);
        /* End to end: replaced book demotes, journal keeps it out. */
        int replaced = picco_book_marker_state(5000, 2000, 1000);
        assert(picco_journal_overlay_state(replaced, true) == 1);
    }

    /* BMP header: good, top-down, truncated tail ok; crafted
     * data_off / dims / compression refused without overflow. */
    assert(picco_bmp_header_ok(480, 800, 8, 1, 0, 40, 1078, 1078 + 480 * 800));
    assert(picco_bmp_header_ok(480, -800, 24, 1, 0, 40, 54, 54 + 1440));
    assert(picco_bmp_header_ok(480, 800, 8, 1, 0, 40, 1078, 1078 + 480));
    assert(!picco_bmp_header_ok(480, 800, 8, 1, 0, 40, 0xFFFFFFF0u, 100000));
    assert(!picco_bmp_header_ok(480, 800, 8, 1, 0, 40, 1078, 1078 + 479));
    assert(!picco_bmp_header_ok(0, 800, 8, 1, 0, 40, 54, 100000));
    assert(!picco_bmp_header_ok(480, INT32_MIN, 8, 1, 0, 40, 54, 100000));
    assert(!picco_bmp_header_ok(8193, 800, 8, 1, 0, 40, 54, 10000000));
    /* 32bpp BGRA decodes like 24bpp (stride 480*4); 16bpp still refused. */
    assert(picco_bmp_header_ok(480, 800, 32, 1, 0, 40, 54, 54 + 1920));
    assert(!picco_bmp_header_ok(480, 800, 32, 1, 0, 40, 54, 54 + 1919));
    /* 16bpp RGB555 (comp 0) and BI_BITFIELDS (comp 3, masks at
     * 54..65 so data_off >= 66) accepted; RLE still refused. */
    assert(picco_bmp_header_ok(480, 800, 16, 1, 0, 40, 54, 100000));
    assert(picco_bmp_header_ok(480, 800, 16, 1, 3, 40, 66, 100000));
    assert(!picco_bmp_header_ok(480, 800, 16, 1, 3, 40, 54, 100000));
    assert(picco_bmp_header_ok(480, 800, 32, 1, 3, 40, 66, 100000));
    assert(!picco_bmp_header_ok(480, 800, 24, 1, 3, 40, 66, 100000));
    assert(!picco_bmp_header_ok(480, 800, 16, 1, 1, 40, 54, 100000));
    assert(!picco_bmp_header_ok(480, 800, 8, 1, 1, 40, 54, 100000));
    assert(!picco_bmp_header_ok(480, 800, 8, 1, 0, 12, 54, 100000));
    assert(!picco_bmp_header_ok(480, 800, 8, 1, 0, 40, 53, 100000));
    assert(!picco_bmp_header_ok(480, 800, 8, 1, 0, 40, 54, -1));
    /* 1bpp/4bpp palette BMPs (Paint/scanner monochrome + 16-colour)
     * decode too: stride pads rows to 4 bytes (480px 1bpp = 60,
     * 481px = 64; 480px 4bpp = 240, 481px = 244). Refusing them
     * placeholdered the page while the size predicate counted it
     * seen, so the chapter could mark finished unseen. */
    assert(picco_bmp_stride(480, 1) == 60);
    assert(picco_bmp_stride(481, 1) == 64);
    assert(picco_bmp_stride(480, 4) == 240);
    assert(picco_bmp_stride(481, 4) == 244);
    assert(picco_bmp_stride(480, 8) == 480);
    assert(picco_bmp_stride(481, 24) == 1444);
    assert(picco_bmp_header_ok(480, 800, 1, 1, 0, 40, 62, 62 + 60));
    assert(!picco_bmp_header_ok(480, 800, 1, 1, 0, 40, 62, 62 + 59));
    assert(picco_bmp_header_ok(480, 800, 4, 1, 0, 40, 118, 118 + 240));
    assert(!picco_bmp_header_ok(480, 800, 4, 1, 0, 40, 118, 118 + 239));
    /* Palette entries actually present: full, short colors_used,
     * and none when pixels start right after the header. */
    assert(picco_bmp_palette_entries(8, 0, 40, 1078) == 256);
    assert(picco_bmp_palette_entries(8, 16, 40, 118) == 16);
    assert(picco_bmp_palette_entries(4, 0, 40, 118) == 16);
    assert(picco_bmp_palette_entries(1, 0, 40, 62) == 2);
    assert(picco_bmp_palette_entries(8, 0, 40, 54) == 0);
    assert(picco_bmp_palette_entries(24, 0, 40, 54) == 0);
    /* A dib_size near 2^32 wraps 14 + dib_size small: the header
     * used to pass and the palette read wrapped to the file
     * header, rendering garbage colours as a good page. */
    assert(!picco_bmp_header_ok(8, 8, 8, 1, 0, 0xFFFFFFF2u, 54, 54 + 8));
    assert(picco_bmp_palette_entries(8, 0, 0xFFFFFFF2u, 54) == 0);
    assert(!picco_bmp_header_ok(8, 8, 8, 1, 0, 124, 54, 54 + 8));
    /* Sub-byte pixel unpack: MSB first within each byte. */
    {
        const uint8_t row1[] = {0xB2};        /* 10110010 */
        const uint8_t row4[] = {0x3A, 0xF0};
        assert(picco_bmp_row_index(row1, 1, 0) == 1);
        assert(picco_bmp_row_index(row1, 1, 1) == 0);
        assert(picco_bmp_row_index(row1, 1, 7) == 0);
        assert(picco_bmp_row_index(row4, 4, 0) == 3);
        assert(picco_bmp_row_index(row4, 4, 1) == 10);
        assert(picco_bmp_row_index(row4, 4, 2) == 15);
        assert(picco_bmp_row_index(row4, 8, 1) == 0xF0);
    }

    /* Top-K offer: keeps first K in order, evicts worst, and the
     * worst cache means refused offers cost ONE compare, not a
     * rescan of every kept row (big-shelf open used to crawl). */
    {
        int kept[4] = {0, 0, 0, 0};
        int n = 0, worst = -1;
        const int in[] = {50, 10, 40, 20, 30, 5, 60, 15, 15, 1};
        for (size_t i = 0; i < sizeof(in) / sizeof(in[0]); i++)
            picco_reader_topk_offer(kept, &n, 4, sizeof(int), &in[i],
                                    cmp_int, &worst);
        assert(n == 4);
        int sum = kept[0] + kept[1] + kept[2] + kept[3];
        assert(sum == 1 + 5 + 10 + 15);   /* 15 kept once, dup refused */
        /* Cache proof: fill, prime the cache with one refusal,
         * then 1000 worse offers = 1000 compares, not 1000 x K. */
        int big[384];
        n = 0; worst = -1;
        for (int i = 0; i < 384; i++)
            picco_reader_topk_offer(big, &n, 384, sizeof(int), &i,
                                    cmp_int, &worst);
        int worse = 9999;
        assert(!picco_reader_topk_offer(big, &n, 384, sizeof(int),
                                        &worse, cmp_int, &worst));
        cmp_calls = 0;
        for (int i = 0; i < 1000; i++)
            assert(!picco_reader_topk_offer(big, &n, 384, sizeof(int),
                                            &worse, cmp_int, &worst));
        assert(cmp_calls == 1000);
        /* A better offer still evicts the true worst. */
        int better = -1;
        assert(picco_reader_topk_offer(big, &n, 384, sizeof(int),
                                       &better, cmp_int, &worst));
        int mx = big[0];
        for (int i = 1; i < n; i++) if (big[i] > mx) mx = big[i];
        assert(mx == 382);
        /* Guards. */
        assert(!picco_reader_topk_offer(NULL, &n, 4, sizeof(int),
                                        &better, cmp_int, &worst));
        assert(!picco_reader_topk_offer(big, &n, 0, sizeof(int),
                                        &better, cmp_int, &worst));
        assert(!picco_reader_topk_offer(big, &n, 4, 0, &better,
                                        cmp_int, &worst));
    }

    /* Resume offset vs a truncated window: fragmented PSRAM can
     * halve the loaded window below the saved place; resetting to
     * 0 and persisting it wiped Harry's place in the book. The
     * display offset clamps into the window, but the saved place
     * must be preserved (not overwritten on open). */
    {
        static char book[4096];
        for (size_t i = 0; i < sizeof(book) - 1; i++)
            book[i] = (i % 8 == 7) ? ' ' : 'x';
        book[sizeof(book) - 1] = '\0';
        bool preserve = false;
        size_t d = picco_reader_resume_offset(book, 6000, sizeof(book) - 1,
                                              true, &preserve);
        assert(preserve && d > 0 && d < sizeof(book) - 1);
        assert(book[d - 1] == ' ');   /* starts a word */
        /* Whole book loaded, saved past the end: stale, restart. */
        preserve = true;
        assert(picco_reader_resume_offset(book, 6000, sizeof(book) - 1,
                                          false, &preserve) == 0);
        assert(!preserve);
        /* Normal resume, truncated or not: exact saved offset. */
        preserve = true;
        assert(picco_reader_resume_offset(book, 1234, sizeof(book) - 1,
                                          true, &preserve) == 1234);
        assert(!preserve);
        assert(picco_reader_resume_offset(book, 0, 0, true, &preserve) == 0);
        /* While preserving, NOTHING saves: one turn off the
         * fresh-prefix clamp used to wipe the deep saved place
         * before conversion caught up. Without preservation
         * every save is allowed. */
        assert(!picco_reader_offset_save_ok(true, d, d));
        assert(!picco_reader_offset_save_ok(true, d + 500, d));
        assert(!picco_reader_offset_save_ok(true, 0, d));
        assert(picco_reader_offset_save_ok(false, d, d));
        /* Release only when conversion reaches the place, or
         * completes short of it (stale); a truncated text keeps
         * preserving a place past its end. */
        assert(!picco_reader_preserve_release(1000, 5000, false, false));
        assert(picco_reader_preserve_release(5001, 5000, false, false));
        assert(picco_reader_preserve_release(4000, 5000, true, false));
        assert(!picco_reader_preserve_release(4000, 5000, true, true));
        /* Preserve-release landing on the deep place moves the
         * offset under the clamp page still on screen: its page
         * measurement is stale, so a Next tap would skip the
         * resume page unseen and persist past it. The UI must
         * invalidate + redraw + drop any waited turn. A release
         * that does not move the offset (browsed away / stale
         * place) needs none of that. */
        picco_reader_land_action_t land =
            picco_reader_land_action(11264, 50000);
        assert(land.invalidate_page && land.redraw && land.clear_wait);
        land = picco_reader_land_action(11264, 11264);
        assert(!land.invalidate_page && !land.redraw && !land.clear_wait);
    }

    /* Async open: one worker, escape cancels the landing, a
     * newer tap queues (latest wins), re-tapping the same doc
     * adopts the running job instead of rescanning. */
    assert(picco_open_request_action(false, false, false) ==
           PICCO_OPEN_START);
    assert(picco_open_request_action(true, true, false) ==
           PICCO_OPEN_ADOPT);
    assert(picco_open_request_action(true, false, true) ==
           PICCO_OPEN_ADOPT);
    assert(picco_open_request_action(true, false, false) ==
           PICCO_OPEN_QUEUE);
    /* Finish: cancelled never hijacks the screen; a live queued
     * tap starts next; a cancelled queue is dropped and the
     * current job lands/discards on its own cancelled flag. */
    assert(picco_open_finish_action(false, false, false) ==
           PICCO_OPEN_LAND);
    assert(picco_open_finish_action(true, false, false) ==
           PICCO_OPEN_DISCARD);
    assert(picco_open_finish_action(true, true, false) ==
           PICCO_OPEN_DISCARD_AND_NEXT);
    assert(picco_open_finish_action(false, true, false) ==
           PICCO_OPEN_DISCARD_AND_NEXT);
    assert(picco_open_finish_action(false, true, true) ==
           PICCO_OPEN_LAND);
    assert(picco_open_finish_action(true, true, true) ==
           PICCO_OPEN_DISCARD);
    /* Adopt: re-tapping the RUNNING doc while another doc is
     * queued (tap A, tap B, tap A again) makes A the latest tap,
     * so the queued B must drop or finish lands B anyway.
     * Adopting the queued doc keeps it (it is the latest). */
    assert(picco_open_adopt_drops_queue(true, true));
    assert(!picco_open_adopt_drops_queue(true, false));
    assert(!picco_open_adopt_drops_queue(false, true));
    assert(!picco_open_adopt_drops_queue(false, false));

    printf("all reader_logic tests passed\n");
    return 0;
}
