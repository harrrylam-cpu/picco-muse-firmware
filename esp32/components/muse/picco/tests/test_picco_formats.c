/* Host test: cc -Wall -Wextra -Werror -I.. test_picco_formats.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_formats_parse.c"  /* out-of-line helpers (2b) */

struct kept_pages {
    const char *names[4];
    uint64_t sizes[4];
};

static void kept_page(void *ctx, int i, const char **name, uint64_t *size)
{
    const struct kept_pages *k = (const struct kept_pages *)ctx;
    *name = k->names[i];
    *size = k->sizes[i];
}

int main(void)
{
    /* PNG chunk bounds, incl. the 32-bit wrap a hostile length aims for. */
    assert(picco_fmt_chunk_fits(100, 8, 80));
    assert(picco_fmt_chunk_fits(100, 88, 0));
    assert(!picco_fmt_chunk_fits(100, 8, 81));
    assert(!picco_fmt_chunk_fits(100, 89, 0));
    assert(!picco_fmt_chunk_fits(100, 8, 0xFFFFFFF0u));
    assert(!picco_fmt_chunk_fits(0, 0, 0));

    /* Numeric entities: strict digits, no wrap, no surrogates. */
    uint32_t cp = 0;
    assert(picco_fmt_numeric_entity("#65", 3, &cp) && cp == 'A');
    assert(picco_fmt_numeric_entity("#x1F600", 7, &cp) && cp == 0x1F600);
    assert(picco_fmt_numeric_entity("#X41", 4, &cp) && cp == 'A');
    assert(!picco_fmt_numeric_entity("#12a", 4, &cp));
    assert(!picco_fmt_numeric_entity("#999999999", 10, &cp));
    assert(!picco_fmt_numeric_entity("#xD800", 6, &cp));
    assert(!picco_fmt_numeric_entity("#0", 2, &cp));
    assert(!picco_fmt_numeric_entity("#", 1, &cp));
    assert(!picco_fmt_numeric_entity("#x", 2, &cp));
    assert(!picco_fmt_numeric_entity("amp", 3, &cp));

    /* Attribute unescape: the five predefined + numeric, unknown kept. */
    char a1[] = "ch&amp;1.xhtml";
    assert(picco_fmt_attr_unescape(a1) == 10 && !strcmp(a1, "ch&1.xhtml"));
    char a2[] = "a&lt;b&gt;&quot;c&quot;&apos;d&apos;";
    picco_fmt_attr_unescape(a2);
    assert(!strcmp(a2, "a<b>\"c\"'d'"));
    char a3[] = "&#65;&#x42;C";
    picco_fmt_attr_unescape(a3);
    assert(!strcmp(a3, "ABC"));
    char a4[] = "keep &bogus; and &amp broken";
    picco_fmt_attr_unescape(a4);
    assert(!strcmp(a4, "keep &bogus; and &amp broken"));
    char a5[] = "plain.xhtml";
    assert(picco_fmt_attr_unescape(a5) == 11 && !strcmp(a5, "plain.xhtml"));
    /* Non-ASCII numeric refs decode to UTF-8: a href written
     * "caf&#233;.xhtml" names the UTF-8 archive entry, and leaving
     * the entity literal counted that chapter/image missing. */
    char a6[] = "caf&#233;.xhtml";
    assert(picco_fmt_attr_unescape(a6) == 11 &&
           !strcmp(a6, "caf\xC3\xA9.xhtml"));
    char a7[] = "ch&#x2019;1.xhtml";
    assert(picco_fmt_attr_unescape(a7) == 12 &&
           !strcmp(a7, "ch\xE2\x80\x99" "1.xhtml"));
    char a8[] = "&#x1F600;.xhtml";
    assert(picco_fmt_attr_unescape(a8) == 10 &&
           !strcmp(a8, "\xF0\x9F\x98\x80.xhtml"));

    /* Font obfuscation is not DRM; real content encryption is. */
    assert(picco_fmt_encryption_font_only(
        "<EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\"/>"));
    assert(picco_fmt_encryption_font_only(
        "<EncryptionMethod Algorithm='http://ns.adobe.com/pdf/enc#RC'/>"
        "<EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\"/>"));
    assert(!picco_fmt_encryption_font_only(
        "<EncryptionMethod Algorithm=\"http://www.w3.org/2001/04/xmlenc#aes128-cbc\"/>"));
    assert(!picco_fmt_encryption_font_only(
        "<EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\"/>"
        "<EncryptionMethod Algorithm=\"http://www.w3.org/2001/04/xmlenc#aes256-cbc\"/>"));
    assert(!picco_fmt_encryption_font_only("<encryption/>"));
    assert(!picco_fmt_encryption_font_only(NULL));

    /* PDF hex strings. */
    uint8_t out[16];
    assert(picco_pdf_hex_decode("48656C6C6F", 10, out, sizeof(out)) == 5 &&
           !memcmp(out, "Hello", 5));
    assert(picco_pdf_hex_decode("48 65\n6c", 8, out, sizeof(out)) == 3);
    assert(picco_pdf_hex_decode("486", 3, out, sizeof(out)) == 2 && out[1] == 0x60);
    assert(picco_pdf_hex_decode("", 0, out, sizeof(out)) == 0);
    assert(picco_pdf_hex_decode("48zz", 4, out, sizeof(out)) == -1);
    assert(picco_pdf_hex_decode("48656C6C6F", 10, out, 4) == -1);
    /* Segmented decode of a long hex string must split on an even
     * digit count: one leading space made the first fixed 1024-char
     * piece hold an odd digit count, padding a nibble and garbling
     * every following byte pair. */
    assert(picco_pdf_hex_segment_len("4865", 4, 1024) == 4);
    assert(picco_pdf_hex_segment_len("486", 3, 1024) == 3);
    {
        static char hex[4096];
        size_t hn = 0;
        hex[hn++] = ' ';
        for (int k = 0; k < 600; k++) { hex[hn++] = '4'; hex[hn++] = '1'; }
        uint8_t seg_out[512];
        size_t off = 0;
        int total = 0;
        while (off < hn) {
            size_t seg = picco_pdf_hex_segment_len(hex + off, hn - off, 1024);
            assert(seg > 0 && seg <= hn - off);
            int nb = picco_pdf_hex_decode(hex + off, seg, seg_out,
                                          sizeof(seg_out));
            assert(nb >= 0);
            for (int b = 0; b < nb; b++) assert(seg_out[b] == 'A');
            total += nb;
            off += seg;
        }
        assert(total == 600);
    }

    /* Entity bodies: plain "& Jerry;" must not eat the word. */
    assert(picco_fmt_entity_body_ok("amp", 3));
    assert(picco_fmt_entity_body_ok("#x1F600", 7));
    assert(picco_fmt_entity_body_ok("thetasym", 8));
    assert(!picco_fmt_entity_body_ok(" Jerry", 6));
    assert(!picco_fmt_entity_body_ok("", 0));
    assert(!picco_fmt_entity_body_ok("#", 1));
    assert(!picco_fmt_entity_body_ok("a b", 3));
    assert(picco_fmt_entity_body_ok("ZeroWidthSpace", 14));
    assert(picco_fmt_entity_body_ok("NonBreakingSpace", 16));
    /* Longest name in the entity table: at an 18-char cap this one
     * leaked literally ("&NegativeMediumSpace;") into book text. */
    assert(picco_fmt_entity_body_ok("NegativeMediumSpace", 19));
    /* 21-char names in the table leaked literally at the 19 cap. */
    assert(picco_fmt_entity_body_ok("NegativeVeryThinSpace", 21));
    assert(picco_fmt_entity_body_ok("CloseCurlyDoubleQuote", 21));
    assert(picco_fmt_entity_body_ok("InvisibleSeparator", 18));
    assert(!picco_fmt_entity_body_ok("NegativeVeryThinSpaceX", 22));

    /* ZIP names: Windows separators, "./" prefixes, doubled slashes. */
    char z1[] = "ch01\\001.jpg";
    assert(picco_zip_name_normalize(z1) == 12 && !strcmp(z1, "ch01/001.jpg"));
    char z2[] = "./OEBPS/ch1.xhtml";
    picco_zip_name_normalize(z2);
    assert(!strcmp(z2, "OEBPS/ch1.xhtml"));
    char z3[] = "/a//b///c.png";
    picco_zip_name_normalize(z3);
    assert(!strcmp(z3, "a/b/c.png"));
    char z4[] = "plain.jpg";
    picco_zip_name_normalize(z4);
    assert(!strcmp(z4, "plain.jpg"));
    char z5[] = "dir/";
    picco_zip_name_normalize(z5);
    assert(!strcmp(z5, "dir/"));
    char z6[] = "a/./b/.hidden/c.jpg";
    picco_zip_name_normalize(z6);
    assert(!strcmp(z6, "a/b/.hidden/c.jpg"));

    /* Decodable images: PNG + baseline JPEG yes, progressive no.
     * APP0 segment payload contains a fake SOF2 marker that a naive
     * scan would trip on; the segment walk must skip it. */
    static const uint8_t png_sig[33] = {
        0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
        0, 0, 0, 13, 'I', 'H', 'D', 'R',
        0, 0, 0x03, 0x41, 0, 0, 0x04, 0xB0, 8, 0, 0, 0, 0};  /* 833x1200 gray8 */
    assert(picco_fmt_image_decodable(png_sig, sizeof(png_sig)));
    assert(!picco_fmt_image_decodable(png_sig, 8));   /* truncated PNG */
    /* Chapter-opening colour PNGs: RGB/RGBA/interlaced decode, but a
     * bad depth/colour-type/dimension IHDR must not pass the sniff
     * (dedupe would keep it over a decodable duplicate). */
    uint8_t png_rgb[33];
    memcpy(png_rgb, png_sig, sizeof(png_rgb));
    png_rgb[25] = 6; png_rgb[28] = 1;                /* RGBA, Adam7 */
    assert(picco_fmt_image_decodable(png_rgb, sizeof(png_rgb)));
    png_rgb[24] = 4;                                 /* RGBA depth 4: invalid */
    assert(!picco_fmt_image_decodable(png_rgb, sizeof(png_rgb)));
    memcpy(png_rgb, png_sig, sizeof(png_rgb));
    png_rgb[25] = 1;                                 /* no such colour type */
    assert(!picco_fmt_image_decodable(png_rgb, sizeof(png_rgb)));
    memcpy(png_rgb, png_sig, sizeof(png_rgb));
    png_rgb[28] = 2;                                 /* no such interlace */
    assert(!picco_fmt_image_decodable(png_rgb, sizeof(png_rgb)));
    static const uint8_t jpg_base[] = {
        0xFF, 0xD8,                         /* SOI */
        0xFF, 0xE0, 0x00, 0x08, 0xFF, 0xC2, 0x00, 0x00, 0x00, 0x00, /* APP0 w/ fake SOF2 */
        0xFF, 0xC0, 0x00, 0x0B, 0x08, 0x00, 0x10, 0x00, 0x10, 0x01, 0x01, 0x11, 0x00,
        0xFF, 0xDA};
    assert(picco_fmt_image_decodable(jpg_base, sizeof(jpg_base)));
    static const uint8_t jpg_prog[] = {
        0xFF, 0xD8, 0xFF, 0xC2, 0x00, 0x0B, 0x08, 0x00, 0x10, 0x00, 0x10,
        0x01, 0x01, 0x11, 0x00, 0xFF, 0xDA};
    assert(!picco_fmt_image_decodable(jpg_prog, sizeof(jpg_prog)));
    static const uint8_t jpg_noframe[] = {0xFF, 0xD8, 0xFF, 0xDA, 0x00, 0x08};
    assert(!picco_fmt_image_decodable(jpg_noframe, sizeof(jpg_noframe)));
    assert(!picco_fmt_image_decodable((const uint8_t *)"GIF89a", 6));
    assert(!picco_fmt_image_decodable(NULL, 0));
    /* Baseline SOF0 is not enough: tjpgd also refuses 12-bit and
     * 4-component CMYK/YCCK colour covers (chapter-opening pages). */
    static const uint8_t jpg_cmyk[] = {
        0xFF, 0xD8, 0xFF, 0xC0, 0x00, 0x0E, 0x08, 0x04, 0xB0, 0x03, 0x41,
        0x04, 0x01, 0x11, 0x00, 0x02, 0x11, 0x00, 0x03, 0x11, 0x00,
        0x04, 0x11, 0x00, 0xFF, 0xDA};
    assert(!picco_fmt_image_decodable(jpg_cmyk, sizeof(jpg_cmyk)));
    static const uint8_t jpg_12bit[] = {
        0xFF, 0xD8, 0xFF, 0xC0, 0x00, 0x0B, 0x0C, 0x04, 0xB0, 0x03, 0x41,
        0x01, 0x01, 0x11, 0x00, 0xFF, 0xDA};
    assert(!picco_fmt_image_decodable(jpg_12bit, sizeof(jpg_12bit)));
    /* A huge baseline plate (12000x12000) is still 1500x1500 at
     * tjpgd's max 1/8 downscale: over the gray area cap, so it
     * must not pass the sniff and OOM the chapter at render.
     * Just under the cap (9792 -> 1224, area 1498176) passes, a
     * sub-8px strip decodes at scale 0 and passes, zero dims no. */
    uint8_t jpg_dims[] = {
        0xFF, 0xD8, 0xFF, 0xC0, 0x00, 0x0B, 0x08, 0x2E, 0xE0, 0x2E, 0xE0,
        0x01, 0x01, 0x11, 0x00, 0xFF, 0xDA};
    assert(!picco_fmt_image_decodable(jpg_dims, sizeof(jpg_dims)));
    jpg_dims[7] = 0x26; jpg_dims[8] = 0x40;   /* 9792 x 9792 */
    jpg_dims[9] = 0x26; jpg_dims[10] = 0x40;
    assert(picco_fmt_image_decodable(jpg_dims, sizeof(jpg_dims)));
    jpg_dims[7] = 0x03; jpg_dims[8] = 0xE8;   /* 7 x 1000 */
    jpg_dims[9] = 0x00; jpg_dims[10] = 0x07;
    assert(picco_fmt_image_decodable(jpg_dims, sizeof(jpg_dims)));
    jpg_dims[10] = 0x00;                      /* 0 x 1000 */
    assert(!picco_fmt_image_decodable(jpg_dims, sizeof(jpg_dims)));
    assert(picco_jpeg_gray_fits(1224, 1224));
    assert(!picco_jpeg_gray_fits(1500, 1500));
    assert(!picco_jpeg_gray_fits(0, 100));

    /* Manga bytes decodable (duplicate-page dedupe): GIF and BMP
     * pages render via their own decoders, so their bytes count
     * decodable beside a progressive JPEG twin -- the old
     * JPEG/PNG-only sniff kept the progressive copy and dropped
     * the BMP that would have rendered. A BMP the decoder refuses
     * (RLE compression, no whole pixel row, bad bpp) must not
     * count, or it would win dedupe and placeholder instead. */
    static const uint8_t gif89[13] = {'G', 'I', 'F', '8', '9', 'a',
                                      1, 0, 1, 0, 0, 0, 0};
    assert(picco_manga_bytes_decodable(gif89, sizeof(gif89)));
    /* GIF render cap is 1792 KiB (PICCO_MANGA_GIF_MAX_BYTES): a
     * GIF-bytes page past it must not count decodable, or same-stem
     * dedupe keeps it over a renderable twin and placeholders. */
    static uint8_t gif_big[1792u * 1024u + 1u];
    memcpy(gif_big, gif89, sizeof(gif89));
    assert(picco_manga_bytes_decodable(gif_big, 1792u * 1024u));
    assert(!picco_manga_bytes_decodable(gif_big, sizeof(gif_big)));
    assert(picco_manga_bytes_decodable(jpg_base, sizeof(jpg_base)));
    assert(!picco_manga_bytes_decodable(jpg_prog, sizeof(jpg_prog)));
    uint8_t bmp1[58] = {0};   /* 1x1 24bpp, data at 54, stride 4 */
    memcpy(bmp1, "BM", 2);
    bmp1[10] = 54; bmp1[14] = 40; bmp1[18] = 1; bmp1[22] = 1;
    bmp1[26] = 1; bmp1[28] = 24;
    assert(picco_manga_bytes_decodable(bmp1, sizeof(bmp1)));
    assert(!picco_manga_bytes_decodable(bmp1, 54));  /* no pixel row */
    bmp1[30] = 1;                                   /* RLE compression */
    assert(!picco_manga_bytes_decodable(bmp1, sizeof(bmp1)));
    bmp1[30] = 0; bmp1[28] = 16;                    /* RGB555 decodes */
    assert(picco_manga_bytes_decodable(bmp1, sizeof(bmp1)));
    bmp1[28] = 15;                                  /* unsupported bpp */
    assert(!picco_manga_bytes_decodable(bmp1, sizeof(bmp1)));
    bmp1[28] = 24;                                  /* dib_size wraps */
    bmp1[14] = 0xF2; bmp1[15] = 0xFF; bmp1[16] = 0xFF; bmp1[17] = 0xFF;
    assert(!picco_manga_bytes_decodable(bmp1, sizeof(bmp1)));
    assert(!picco_manga_bytes_decodable(NULL, 0));

    /* Duplicate first pages: sync conversion renames a progressive
     * 01.jpg to 01.png but the stale 01.jpg stays on card (manga is
     * never mirror-deleted), so Harry hit both copies back to back
     * (pg 89 01.jpg, pg 90 01.png, 2026-12-20). Same directory +
     * stem, different extension = one page, keep the decodable. */
    assert(picco_manga_same_stem("/sdcard/manga/G/Ch.2/01.jpg",
                                 "/sdcard/manga/G/Ch.2/01.png"));
    assert(picco_manga_same_stem("/sdcard/manga/G/Ch.2/01.JPG",
                                 "/sdcard/manga/G/Ch.2/01.jpeg"));
    assert(!picco_manga_same_stem("/sdcard/manga/G/Ch.2/01.jpg",
                                  "/sdcard/manga/G/Ch.2/02.png"));
    assert(!picco_manga_same_stem("/sdcard/manga/G/Ch.2/01.jpg",
                                  "/sdcard/manga/G/Ch.3/01.png"));
    assert(!picco_manga_same_stem("/sdcard/manga/G/Ch.2/01.jpg",
                                  "/sdcard/manga/G/Ch.2/01.jpg"));
    assert(picco_manga_same_stem("01.jpg", "01.png"));
    /* Case-variant stems with different extensions are the same
     * converted page too; directory case still distinguishes. */
    assert(picco_manga_same_stem("/m/ch1/Page01.jpg",
                                 "/m/ch1/page01.PNG"));
    assert(!picco_manga_same_stem("/m/Ch1/Page01.jpg",
                                  "/m/ch1/page01.png"));
    assert(!picco_manga_same_stem("/m/ch1/Page01.jpg",
                                  "/m/ch1/Page02.png"));
    assert(!picco_manga_same_stem(NULL, "01.png"));
    assert(!picco_manga_same_stem("/a/01", "/a/01.png"));

    /* CBZ grouping also folds exact/case-variant duplicate entry
     * names (a re-zipped archive holding 01.jpg twice, or 02.JPG
     * beside 02.jpg): same-stem alone let both copies through as
     * two pages back to back. Different chapters/pages stay apart. */
    assert(picco_cbz_same_page("01.jpg", "01.jpg"));
    assert(picco_cbz_same_page("02.JPG", "02.jpg"));
    assert(picco_cbz_same_page("ch1/01.jpg", "ch1/01.JPG"));
    assert(!picco_cbz_same_page("ch1/01.jpg", "CH1/01.jpg"));
    assert(picco_cbz_same_page("01.jpg", "01.png"));
    assert(picco_cbz_same_page("ch1/Page01.jpg", "ch1/page01.PNG"));
    assert(!picco_cbz_same_page("Ch1/Page01.jpg", "ch1/page01.png"));
    assert(!picco_cbz_same_page("ch1/01.jpg", "ch2/01.jpg"));
    assert(!picco_cbz_same_page("01.jpg", "02.jpg"));
    assert(!picco_cbz_same_page("01.jpg", "01a.jpg"));
    assert(!picco_cbz_same_page("", ""));
    assert(!picco_cbz_same_page(NULL, "01.jpg"));

    /* Shelf counting mirrors that dedupe: stale 01.jpg beside
     * converted 01.png counts once, in either scan order, or a
     * finished chapter flips back to in-progress when touched. */
    {
        static char seen[4][192];
        int n_seen = 0, pages = 0;
        const char *scan[] = {"/m/Ch.2/01.jpg", "/m/Ch.2/02.jpg",
                              "/m/Ch.2/01.png", "/m/Ch.3/01.png",
                              "/m/Ch.2/03.bmp"};
        for (size_t i = 0; i < sizeof(scan) / sizeof(scan[0]); i++)
            if (picco_manga_page_count_new(&seen[0][0], 192, &n_seen, 4,
                                           scan[i]))
                pages++;
        assert(pages == 4 && n_seen == 4);
        /* Past cap: counts unrecorded, never crashes or dedupes. */
        assert(picco_manga_page_count_new(&seen[0][0], 192, &n_seen, 4,
                                          "/m/Ch.2/04.jpg"));
        assert(n_seen == 4);
        /* No seen buffer (alloc failure): old count-everything. */
        assert(picco_manga_page_count_new(NULL, 192, &n_seen, 4,
                                          "/m/Ch.2/01.png"));
        assert(!picco_manga_page_count_new(&seen[0][0], 192, &n_seen, 4,
                                           NULL));
        assert(!picco_manga_page_count_new(&seen[0][0], 192, &n_seen, 4,
                                           ""));
    }

    /* Central-directory entry cap. */
    assert(picco_zip_cd_cap(65535, 460) == 10);
    assert(picco_zip_cd_cap(5, 4600) == 5);
    assert(picco_zip_cd_cap(3, 10) == 1);

    /* Zip-open feasibility: CD buffer + entry table held at once.
     * Entry is 280 B on device; a directory whose pair passes the
     * 2 MiB feasible cap can never open, so it must refuse as
     * deterministic, not NO_MEM (evict/retry/cover-rescan loop). */
    assert(picco_zip_open_feasible(330000u, 5000, 280u));
    assert(!picco_zip_open_feasible(528000u, 8000, 280u));
    assert(!picco_zip_open_feasible(4u * 1024u * 1024u, 10, 280u));
    assert(picco_zip_open_feasible(1024u * 1024u, 3744, 280u));
    assert(!picco_zip_open_feasible(1024u * 1024u, 3745, 280u));
    assert(!picco_zip_open_feasible(0u, -1, 280u));

    /* PDF feasibility: pdf_to_text holds the whole file in PSRAM
     * (~2.7 MB heap, retained caches included) beside its inflate
     * buffer, so a file past the 2 MiB feasible cap can never
     * convert; it must refuse deterministically, not NO_MEM. */
    assert(picco_pdf_feasible(1));
    assert(picco_pdf_feasible(2u * 1024u * 1024u));
    assert(!picco_pdf_feasible(2u * 1024u * 1024u + 1u));
    assert(!picco_pdf_feasible(6u * 1024u * 1024u));
    assert(!picco_pdf_feasible(0));

    /* Cover-file feasibility: standalone/dir covers hold the whole
     * image in PSRAM, so past 2 MiB they must refuse as oversize
     * (next candidate, negative cache), never as transient OOM. */
    assert(picco_cover_file_feasible(1));
    assert(picco_cover_file_feasible(2u * 1024u * 1024u));
    assert(!picco_cover_file_feasible(2u * 1024u * 1024u + 1u));
    assert(!picco_cover_file_feasible(4u * 1024u * 1024u));
    assert(!picco_cover_file_feasible(0));

    /* Multi-disk EOCD rejected; single-disk accepted. */
    assert(picco_zip_eocd_ok(0, 0, 12, 12));
    assert(!picco_zip_eocd_ok(1, 0, 12, 12));
    assert(!picco_zip_eocd_ok(0, 1, 12, 12));
    assert(!picco_zip_eocd_ok(0, 0, 11, 12));
    assert(!picco_zip_eocd_ok(0, 0, 0, 0));

    /* Prepended-data shift: directory ends at the EOCD only after
     * adding the stub length; overlap is corrupt. */
    uint64_t shift = 99;
    assert(picco_zip_shift(1000, 600, 400, &shift) && shift == 0);
    assert(picco_zip_shift(1000, 500, 400, &shift) && shift == 100);
    assert(!picco_zip_shift(1000, 700, 400, &shift));
    assert(!picco_zip_shift(1000, 0xFFFFFFF0u, 400, &shift));
    assert(!picco_zip_shift(1000, 500, 400, NULL));

    /* Entry names: embedded NUL/control unmatchable, UTF-8 fine. */
    assert(picco_zip_name_ok("ch01/001.jpg", 12));
    assert(picco_zip_name_ok("\xE3\x81\x82.jpg", 7));
    assert(!picco_zip_name_ok("a\0b.jpg", 7));
    assert(!picco_zip_name_ok("a\tb.jpg", 7));
    assert(!picco_zip_name_ok(NULL, 0));

    /* Local vs central header agreement. */
    assert(picco_zip_local_ok(8, 100, 200, 0xDEADBEEF, 8, 0, 100, 200, 0xDEADBEEF));
    assert(!picco_zip_local_ok(8, 100, 200, 1, 0, 0, 100, 200, 1));      /* method */
    assert(!picco_zip_local_ok(8, 100, 200, 1, 8, 1, 100, 200, 1));      /* encrypted */
    assert(!picco_zip_local_ok(8, 100, 200, 1, 8, 0, 99, 200, 1));       /* csize */
    assert(!picco_zip_local_ok(8, 100, 200, 1, 8, 0, 100, 201, 1));      /* usize */
    assert(!picco_zip_local_ok(8, 100, 200, 1, 8, 0, 100, 200, 2));      /* crc */
    /* Data descriptor: local zeros allowed, real-but-wrong refused. */
    assert(picco_zip_local_ok(8, 100, 200, 1, 8, 8, 0, 0, 0));
    assert(!picco_zip_local_ok(8, 100, 200, 1, 8, 8, 99, 0, 0));
    /* ZIP64 sentinel and unknown crc defer to central. */
    assert(picco_zip_local_ok(8, 100, 200, 0, 8, 0, 0xFFFFFFFFu, 0xFFFFFFFFu, 7));

    /* CBZ page cap: first 1024 kept, rest truncated; junk counts safe. */
    bool trunc = true;
    assert(picco_cbz_cap_count(0, &trunc) == 0 && !trunc);
    assert(picco_cbz_cap_count(1024, &trunc) == 1024 && !trunc);
    assert(picco_cbz_cap_count(1025, &trunc) == 1024 && trunc);
    assert(picco_cbz_cap_count(65535, &trunc) == 1024 && trunc);
    assert(picco_cbz_cap_count(-3, &trunc) == 0 && !trunc);
    assert(picco_cbz_cap_count(2000, NULL) == 1024);

    /* CBZ page renderable: only formats the decoder takes, via an
     * extractable entry. WebP pages, oversize, encrypted, and
     * unsupported-method entries can never show, so the chapter must
     * not mark itself finished over them. BMP entries decode from
     * memory like folder BMPs (54-byte header minimum). */
    assert(picco_cbz_page_renderable("ch/001.jpg", 8, 0, 100, 200));
    assert(picco_cbz_page_renderable("001.JPEG", 0, 0, 200, 200));
    assert(picco_cbz_page_renderable("001.png", 8, 0, 100, 200));
    assert(picco_cbz_page_renderable("001.jfif", 8, 0, 100, 200));  /* JPEG alias */
    assert(picco_cbz_page_renderable("001.JPE", 8, 0, 100, 200));
    assert(picco_cbz_page_renderable("001.gif", 8, 0, 100, 200));   /* GIF decoder shared with Comics */
    assert(!picco_cbz_page_renderable("001.gif", 8, 0, 100, 1792u * 1024u + 1u));
    assert(!picco_cbz_page_renderable("001.webp", 8, 0, 100, 200));
    assert(picco_cbz_page_renderable("001.bmp", 8, 0, 100, 200));
    assert(picco_cbz_page_renderable("001.BMP", 0, 0, 200, 200));
    assert(!picco_cbz_page_renderable("001.bmp", 8, 0, 40, 53));   /* under BMP header */
    assert(!picco_cbz_page_renderable("001.jpg", 8, 0, 100, 8u * 1024u * 1024u + 1u));
    assert(!picco_cbz_page_renderable("001.jpg", 8, 0, 8u * 1024u * 1024u + 1u, 200));
    assert(!picco_cbz_page_renderable("001.jpg", 8, 1, 100, 200));   /* encrypted */
    assert(!picco_cbz_page_renderable("001.jpg", 9, 0, 100, 200));   /* method */
    assert(!picco_cbz_page_renderable("001.jpg", 0, 0, 100, 200));   /* stored size mismatch */
    assert(!picco_cbz_page_renderable("001.jpg", 8, 0, 0, 0));       /* empty */
    assert(!picco_cbz_page_renderable(NULL, 8, 0, 100, 200));
    /* Extract feasibility: comp+out held at once; >2 MiB total can
     * never fit PSRAM heap, so renderable must say unseen, not OOM. */
    assert(picco_zip_extract_feasible(0, 2u*1024u*1024u, 2u*1024u*1024u));
    assert(!picco_zip_extract_feasible(0, 2u*1024u*1024u+1u, 2u*1024u*1024u+1u));
    assert(picco_zip_extract_feasible(8, 1024u*1024u, 1024u*1024u));
    assert(!picco_zip_extract_feasible(8, 1500000u, 1500000u));
    assert(!picco_cbz_page_renderable("001.jpg", 8, 0, 1500000u, 1500000u));
    assert(picco_cbz_page_renderable("001.jpg", 0, 0, 1500000u, 1500000u));

    /* Folder page renderable: same unseen-page guard for loose files.
     * An interrupted sync leaves 0-byte pages; the decoder also refuses
     * JPEGs over its 8 MiB whole-file cap, BMPs under the 54-byte
     * header it reads whole, PNGs under the 33-byte signature+IHDR,
     * and raw pages under one 480-byte row. Any of those in a chapter
     * means unseen pages, so it must not mark itself finished. */
    assert(picco_folder_page_renderable("001.jpg", 200000));
    assert(picco_folder_page_renderable("001.JPEG", 8u * 1024u * 1024u));
    assert(picco_folder_page_renderable("001.jfif", 200000));  /* JPEG alias */
    assert(picco_folder_page_renderable("001.jpe", 200000));
    assert(!picco_folder_page_renderable("001.jfif", 8u * 1024u * 1024u + 1u));
    assert(!picco_folder_page_renderable("001.jpg", 0));
    assert(!picco_folder_page_renderable("001.jpg", 2));
    assert(!picco_folder_page_renderable("001.jpg", 8u * 1024u * 1024u + 1u));
    assert(picco_folder_page_renderable("001.png", 33));
    assert(picco_folder_page_renderable("001.png", 64u * 1024u * 1024u));
    assert(!picco_folder_page_renderable("001.png", 32));
    assert(!picco_folder_page_renderable("001.png", 0));
    assert(picco_folder_page_renderable("001.bmp", 54));
    assert(!picco_folder_page_renderable("001.bmp", 53));
    assert(picco_folder_page_renderable("001.raw", 480));
    assert(!picco_folder_page_renderable("001.raw", 479));
    assert(picco_folder_page_renderable("001.gif", 200000));
    assert(!picco_folder_page_renderable("001.gif", 13));
    assert(!picco_folder_page_renderable("001.gif", 1792u * 1024u + 1u));
    assert(!picco_folder_page_renderable("001.webp", 200000));
    assert(!picco_folder_page_renderable(NULL, 200000));

    /* Fullwidth extension (Japanese-release packs, same names the
     * natural sort already folds: "００１．ｊｐｇ"): the page
     * predicates were ASCII-only, so such pages were dropped from
     * the scan/CBZ entirely -- a chapter could mark itself
     * finished with those pages never seen, and an all-fullwidth
     * chapter scanned to zero pages. Dot and letters fold, mixed
     * forms included; a stem is still required. */
    assert(picco_manga_page_ext("001．ｊｐｇ"));
    assert(picco_manga_page_ext("001.ｊｐｇ"));
    assert(picco_manga_page_ext("001．jpg"));
    assert(picco_manga_page_ext("ch/００１．ＰＮＧ"));
    assert(picco_cbz_is_image_name("ch/001．ｊｐｇ"));
    assert(picco_cbz_page_renderable("001．ｊｐｇ", 8, 0, 100, 200));
    assert(picco_folder_page_renderable("001．ｊｐｇ", 200000));
    assert(picco_folder_page_renderable("001．ｐｎｇ", 200000));
    assert(picco_manga_archive_unseen("extras．ｃｂｚ", false));
    assert(!picco_manga_page_ext("．ｊｐｇ"));       /* no stem */
    assert(!picco_manga_page_ext("001．ｊｐｇx"));   /* trailing junk */
    assert(!picco_manga_page_ext("001．ｊｐ"));
    assert(!picco_folder_page_renderable("001．ｗｅｂｐ", 200000));

    /* Kept-page unseen check runs post-dedupe: the stale 0-byte
     * 01.jpg beside converted 01.png is dropped by dedupe, so the
     * kept list alone decides — good kept pages are not truncated,
     * a kept stub still is. */
    {
        struct kept_pages good = {{"01.png", "02.jpg"}, {200000, 200000}};
        struct kept_pages stub = {{"01.png", "02.jpg"}, {200000, 0}};
        struct kept_pages over = {{"01.jpg"}, {8u * 1024u * 1024u + 1u}};
        assert(!picco_manga_kept_unseen(&good, 2, kept_page));
        assert(picco_manga_kept_unseen(&stub, 2, kept_page));
        assert(picco_manga_kept_unseen(&over, 1, kept_page));
        assert(!picco_manga_kept_unseen(&good, 0, kept_page));
        assert(!picco_manga_kept_unseen(&good, 2, NULL));
        /* Long scanlation page names overflow name[96] and lose
         * their extension there, so the reader yields the full
         * path: a good long-named page is not unseen, a stub is. */
        struct kept_pages longname = {
            {"/sdcard/manga/S/Ch 001/[Group] Series - Chapter 001 - "
             "The Long Title Page 001 - Extra Edition [Group].jpg",
             "/sdcard/manga/S/Ch 001/002.png"},
            {200000, 200000}};
        struct kept_pages longstub = {
            {"/sdcard/manga/S/Ch 001/[Group] Series - Chapter 001 - "
             "The Long Title Page 001 - Extra Edition [Group].jpg"},
            {0}};
        assert(!picco_manga_kept_unseen(&longname, 2, kept_page));
        assert(picco_manga_kept_unseen(&longstub, 1, kept_page));
    }

    /* Nested archive in a chapter folder: pages the folder scan
     * never showed, so the chapter is truncated and its last loose
     * page cannot mark it finished over the archive. At a loose
     * unit's root the same archive is a sibling chapter row and
     * must not block the loose unit finishing. */
    assert(picco_manga_archive_unseen("extras.cbz", false));
    assert(picco_manga_archive_unseen("Extras.ZIP", false));
    assert(picco_manga_archive_unseen("ch.01.cbz", false));
    assert(!picco_manga_archive_unseen("extras.cbz", true));
    assert(!picco_manga_archive_unseen("001.jpg", false));
    assert(!picco_manga_archive_unseen("notes.txt", false));
    assert(!picco_manga_archive_unseen("cbz", false));
    assert(!picco_manga_archive_unseen(".cbz", false));
    assert(!picco_manga_archive_unseen(NULL, false));

    /* Skipped scan entry (path too long / stat failed): a skipped
     * subfolder holds pages that never listed, so it truncates
     * even though its name is neither image nor archive — unless
     * it sits at a loose-pages unit's root, where it is a sibling
     * chapter. Non-page files never truncate. */
    assert(picco_manga_skipped_unseen("Extras", true, false));
    assert(picco_manga_skipped_unseen("[Group] Long Chapter Name", true, false));
    assert(!picco_manga_skipped_unseen("Chapter 002", true, true));
    assert(picco_manga_skipped_unseen("001.jpg", false, false));
    assert(picco_manga_skipped_unseen("001.jpg", false, true));
    assert(picco_manga_skipped_unseen("extras.cbz", false, false));
    assert(!picco_manga_skipped_unseen("extras.cbz", false, true));
    assert(!picco_manga_skipped_unseen("ComicInfo.xml", false, false));
    assert(!picco_manga_skipped_unseen("notes.txt", false, false));
    assert(!picco_manga_skipped_unseen(NULL, false, false));

    /* Unsupported book formats are indexed/listed as books but have
     * no converter: opening one must refuse, not raw-load binary
     * garbage that can page to a false finished mark. Supported
     * and plain-text names stay openable. */
    assert(picco_book_unsupported_ext("/sdcard/books/novel.mobi"));
    assert(picco_book_unsupported_ext("novel.AZW3"));
    assert(picco_book_unsupported_ext("novel.azw"));
    assert(picco_book_unsupported_ext("novel.fb2"));
    assert(picco_book_unsupported_ext("comic.cbr"));
    assert(picco_book_unsupported_ext("vol.01.mobi"));
    assert(!picco_book_unsupported_ext("novel.epub"));
    assert(!picco_book_unsupported_ext("novel.pdf"));
    assert(!picco_book_unsupported_ext("novel.txt"));
    assert(!picco_book_unsupported_ext("notes.md"));
    assert(!picco_book_unsupported_ext("notes.markdown"));
    assert(!picco_book_unsupported_ext("novel.mobi.txt"));
    assert(!picco_book_unsupported_ext("mobi"));
    assert(!picco_book_unsupported_ext(".mobi"));
    assert(!picco_book_unsupported_ext("Vol.01"));
    assert(!picco_book_unsupported_ext(NULL));
    /* Allowlist: the shelf deny-list lists any non-junk extension,
     * so unknown binary formats refuse too, not just the five
     * indexed ones. CBZ/ZIP open via manga, never as text. */
    assert(picco_book_unsupported_ext("novel.mobix"));
    assert(picco_book_unsupported_ext("novel.docx"));
    assert(picco_book_unsupported_ext("novel.rtf"));
    assert(picco_book_unsupported_ext("novel.djvu"));
    assert(picco_book_unsupported_ext("novel.kfx"));
    assert(picco_book_unsupported_ext("archive.rar"));
    assert(picco_book_unsupported_ext("archive.7z"));
    assert(picco_book_unsupported_ext("audiobook.m4b"));
    assert(picco_book_unsupported_ext("article.html"));
    assert(picco_book_unsupported_ext("comic.cbz"));
    assert(picco_book_unsupported_ext("comic.zip"));
    assert(picco_book_unsupported_ext("novel.verylongextension"));
    /* Folded/trailing-dot forms refuse too: an ASCII-dot pre-check
     * let these raw-load while the EPUB detector folded the same
     * names. Supported folded forms stay openable, and a trailing
     * dot no longer hides an EPUB from its converter. */
    assert(picco_book_unsupported_ext("novel．mobi"));
    assert(picco_book_unsupported_ext("novel．ｍｏｂｉ"));
    assert(picco_book_unsupported_ext("novel.mobi."));
    assert(picco_book_unsupported_ext("novel.mobi.."));
    assert(picco_book_unsupported_ext("novel.verylongextension."));
    assert(!picco_book_unsupported_ext("novel．epub"));
    assert(!picco_book_unsupported_ext("novel.epub."));
    assert(!picco_book_unsupported_ext("novel.txt."));
    assert(!picco_book_unsupported_ext("Vol．０１"));
    assert(picco_manga_page_ext("001.jpg."));

    /* Cover negative cache: hit until expiry, refresh, clear, and
     * oldest-expiry eviction when full (no duplicate slot for a key
     * re-recorded after a neighbour was cleared). */
    picco_cover_neg_t neg[3] = {{0, 0}, {0, 0}, {0, 0}};
    assert(!picco_cover_neg_hit(neg, 3, 42, 100));
    picco_cover_neg_record(neg, 3, 42, 1000);
    assert(picco_cover_neg_hit(neg, 3, 42, 999));
    assert(!picco_cover_neg_hit(neg, 3, 42, 1000));   /* expiry self-heals */
    assert(!picco_cover_neg_hit(neg, 3, 43, 100));
    picco_cover_neg_record(neg, 3, 42, 2000);          /* refresh in place */
    assert(picco_cover_neg_hit(neg, 3, 42, 1500));
    picco_cover_neg_record(neg, 3, 7, 500);
    picco_cover_neg_record(neg, 3, 8, 600);
    picco_cover_neg_record(neg, 3, 9, 700);            /* evicts 7 (oldest) */
    assert(!picco_cover_neg_hit(neg, 3, 7, 100));
    assert(picco_cover_neg_hit(neg, 3, 8, 100));
    assert(picco_cover_neg_hit(neg, 3, 42, 100));
    picco_cover_neg_clear(neg, 3, 8);
    assert(!picco_cover_neg_hit(neg, 3, 8, 100));
    picco_cover_neg_record(neg, 3, 42, 3000);
    picco_cover_neg_clear(neg, 3, 42);
    assert(!picco_cover_neg_hit(neg, 3, 42, 100));
    picco_cover_neg_record(neg, 3, 0, 1000);           /* key 0 = empty slot */
    assert(picco_cover_neg_hit(neg, 3, 0, 100));
    assert(!picco_cover_neg_hit(NULL, 3, 42, 100));
    /* Non-Flate filtered content streams must fail closed, not
     * vanish: LZW/ASCII85/RunLength pages were silently dropped
     * and the book marked complete over unseen pages. */
    assert(picco_pdf_stream_action("<< /Filter /LZWDecode >>", strlen("<< /Filter /LZWDecode >>"), false) == 3);
    assert(picco_pdf_stream_action("<< /Filter /ASCII85Decode >>", strlen("<< /Filter /ASCII85Decode >>"), false) == 3);
    assert(picco_pdf_stream_action("<< /Filter /RunLengthDecode >>", strlen("<< /Filter /RunLengthDecode >>"), false) == 3);
    assert(picco_pdf_stream_action("<< /Filter /FlateDecode >>", strlen("<< /Filter /FlateDecode >>"), false) == 1);
    assert(picco_pdf_stream_action("<< /Subtype /Image /Filter /DCTDecode >>", strlen("<< /Subtype /Image /Filter /DCTDecode >>"), false) == 0);
    assert(picco_pdf_stream_action("<< /Length 42 >>", strlen("<< /Length 42 >>"), true) == 2);
    assert(picco_pdf_stream_action("<< /Length 42 >>", strlen("<< /Length 42 >>"), false) == 0);
    /* "stream" inside uncompressed object text (e.g. a link
     * annotation /URI .../stream/...) must not match the stream
     * keyword: the scan classified it skip and jumped past the
     * next real page stream, finish-marking over an unseen page. */
    {
        const char *uri = "<< /URI (http://x/stream/y) >> endobj\n"
                          "<< /Length 9 >>\nstream\nBT text\nendstream\n";
        const char *hit = strstr(uri, "stream");
        assert(hit && !picco_pdf_stream_keyword_at(
                          uri, strlen(uri), (size_t)(hit - uri)));
        hit = strstr(hit + 6, "stream");
        assert(hit && picco_pdf_stream_keyword_at(
                          uri, strlen(uri), (size_t)(hit - uri)));
        const char *crlf = ">> stream\r\nBT";
        assert(picco_pdf_stream_keyword_at(crlf, strlen(crlf), 3));
        const char *tight = ">>stream\nBT";
        assert(picco_pdf_stream_keyword_at(tight, strlen(tight), 2));
        const char *endkw = "endstream\n";
        assert(!picco_pdf_stream_keyword_at(endkw, strlen(endkw), 3));
        const char *word = " upstream\n";
        assert(!picco_pdf_stream_keyword_at(word, strlen(word), 4));
        const char *sfx = ">> streamx\n";
        assert(!picco_pdf_stream_keyword_at(sfx, strlen(sfx), 3));
        /* The word at a line end inside annotation text is not a
         * keyword either: no dictionary close before it. */
        const char *annot = "<< /Contents (the stream\nflows) >> endobj\n"
                            "<< /Length 9 >>\nstream\nBT text\nendstream\n";
        hit = strstr(annot, "stream");
        assert(hit && !picco_pdf_stream_keyword_at(
                          annot, strlen(annot), (size_t)(hit - annot)));
        hit = strstr(hit + 6, "stream");
        assert(hit && picco_pdf_stream_keyword_at(
                          annot, strlen(annot), (size_t)(hit - annot)));
        /* Real keywords with non-spec EOLs still count: rejecting
         * one drops its page with no failed-stream mark. */
        const char *cronly = ">> stream\rBT";
        assert(picco_pdf_stream_keyword_at(cronly, strlen(cronly), 3));
        const char *spaced = ">> stream \nBT";
        assert(picco_pdf_stream_keyword_at(spaced, strlen(spaced), 3));
        const char *tabbed = ">>\nstream\t\r\nBT";
        assert(picco_pdf_stream_keyword_at(tabbed, strlen(tabbed), 3));
        const char *junk = ">> stream x\nBT";
        assert(!picco_pdf_stream_keyword_at(junk, strlen(junk), 3));
        const char *tail = ">> stream";
        assert(!picco_pdf_stream_keyword_at(tail, strlen(tail), 3));
        const char *head = "stream\nBT";
        assert(!picco_pdf_stream_keyword_at(head, strlen(head), 0));
        assert(!picco_pdf_stream_keyword_at(NULL, 0, 0));
        assert(!picco_pdf_stream_keyword_at(head, strlen(head), 99));
    }
    assert(!picco_pdf_text_partial(false, 0, false));
    assert(picco_pdf_text_partial(true, 0, false));
    assert(picco_pdf_text_partial(false, 1, false));
    assert(picco_pdf_text_partial(false, 0, true));
    assert(picco_cover_neg_should_record(false, true));
    assert(!picco_cover_neg_should_record(true, true));
    assert(!picco_cover_neg_should_record(false, false));
    picco_cover_neg_record(NULL, 3, 42, 1000);
    picco_cover_neg_clear(NULL, 3, 42);

    /* SOF1 (extended sequential) is rejected by tjpgd like SOF2:
     * claiming it decodable blocked cover fallback. */
    static const uint8_t jpg_sof1[] = {
        0xFF, 0xD8, 0xFF, 0xC1, 0x00, 0x0B, 0x08, 0x00, 0x10, 0x00, 0x10,
        0x01, 0x01, 0x11, 0x00, 0xFF, 0xDA};
    assert(!picco_fmt_image_decodable(jpg_sof1, sizeof(jpg_sof1)));

    /* ZIP64 extra: sentinel fields resolve in order; missing extra
     * or truncated values fail; no sentinels is a no-op. */
    {
        /* extra: tag 0x0001, len 24, usize=123456, csize=789, lh=4096 */
        uint8_t ex[28] = {0x01, 0x00, 24, 0};
        uint64_t vals[3] = {123456, 789, 4096};
        for (int i = 0; i < 3; i++)
            for (int k = 0; k < 8; k++) ex[4 + i * 8 + k] = (uint8_t)(vals[i] >> (8 * k));
        uint32_t u = 0xFFFFFFFFu, c = 0xFFFFFFFFu, o = 0xFFFFFFFFu;
        uint16_t dk = 0;
        assert(picco_zip64_extra(ex, sizeof(ex), &u, &c, &o, &dk));
        assert(u == 123456 && c == 789 && o == 4096 && dk == 0);
        /* Only usize sentinel: first value is usize. */
        u = 0xFFFFFFFFu; c = 55; o = 66;
        assert(picco_zip64_extra(ex, sizeof(ex), &u, &c, &o, &dk));
        assert(u == 123456 && c == 55 && o == 66);
        /* No sentinels: extra ignored entirely. */
        u = 1; c = 2; o = 3;
        assert(picco_zip64_extra(NULL, 0, &u, &c, &o, &dk));
        assert(u == 1 && c == 2 && o == 3);
        /* Sentinel with no/short extra fails. */
        u = 0xFFFFFFFFu;
        assert(!picco_zip64_extra(NULL, 0, &u, &c, &o, &dk));
        assert(!picco_zip64_extra(ex, 10, &u, &c, &o, &dk));
        /* A non-ZIP64 extra before it is skipped. */
        uint8_t ex2[36] = {0x55, 0x54, 4, 0, 1, 2, 3, 4};
        memcpy(ex2 + 8, ex, sizeof(ex));
        u = 0xFFFFFFFFu; c = 0xFFFFFFFFu; o = 0xFFFFFFFFu;
        assert(picco_zip64_extra(ex2, sizeof(ex2), &u, &c, &o, &dk));
        assert(u == 123456 && c == 789 && o == 4096);
    }

    /* EXIF orientation: little- and big-endian TIFF, absent = 1. */
    {
        /* SOI, APP1 "Exif\0\0" + II*\0 IFD@8, 1 entry: 0x0112 type3
         * count1 value6, then SOF0. */
        static const uint8_t exif_le[] = {
            0xFF, 0xD8, 0xFF, 0xE1, 0x00, 0x22,
            'E', 'x', 'i', 'f', 0, 0,
            'I', 'I', 42, 0, 8, 0, 0, 0,
            1, 0,
            0x12, 0x01, 3, 0, 1, 0, 0, 0, 6, 0, 0, 0,
            0, 0, 0, 0,
            0xFF, 0xC0};
        assert(picco_jpeg_exif_orientation(exif_le, sizeof(exif_le)) == 6);
        static const uint8_t exif_be[] = {
            0xFF, 0xD8, 0xFF, 0xE1, 0x00, 0x22,
            'E', 'x', 'i', 'f', 0, 0,
            'M', 'M', 0, 42, 0, 0, 0, 8,
            0, 1,
            0x01, 0x12, 0, 3, 0, 0, 0, 1, 0, 8, 0, 0,
            0, 0, 0, 0,
            0xFF, 0xC0};
        assert(picco_jpeg_exif_orientation(exif_be, sizeof(exif_be)) == 8);
        assert(picco_jpeg_exif_orientation(jpg_base, sizeof(jpg_base)) == 1);
        assert(picco_jpeg_exif_orientation(NULL, 0) == 1);
        assert(picco_jpeg_exif_orientation(exif_le, 10) == 1);   /* truncated */
        /* Hostile IFD offsets: near 4 GB the old ifd + 2 guard
         * wrapped on the ESP32's 32-bit size_t and the count read
         * landed before the buffer; past-the-end offsets likewise. */
        uint8_t exif_bad[sizeof(exif_le)];
        memcpy(exif_bad, exif_le, sizeof(exif_le));
        exif_bad[16] = 0xFF; exif_bad[17] = 0xFF;
        exif_bad[18] = 0xFF; exif_bad[19] = 0xFF;   /* IFD @ 0xFFFFFFFF */
        assert(picco_jpeg_exif_orientation(exif_bad, sizeof(exif_bad)) == 1);
        exif_bad[16] = 0xFE;                        /* IFD @ 0xFFFFFFFE */
        assert(picco_jpeg_exif_orientation(exif_bad, sizeof(exif_bad)) == 1);
        exif_bad[16] = 200; exif_bad[17] = 0;
        exif_bad[18] = 0; exif_bad[19] = 0;         /* IFD past segment */
        assert(picco_jpeg_exif_orientation(exif_bad, sizeof(exif_bad)) == 1);
        /* Head-limited walk: 0 = unsettled, never read as upright.
         * A camera EXIF APP1 (with thumbnail) or EXIF behind a
         * large ICC APP2 sits past the bw1 path's 32 KB head; the
         * old parse returned 1 there and the strip path rendered
         * the sideways page upright, blocking the gray reorient. */
        assert(picco_jpeg_exif_orientation_head(exif_le,
                                                sizeof(exif_le)) == 6);
        assert(picco_jpeg_exif_orientation_head(exif_le, 10) == 0);
        /* APP2 segment reaching past the buffer: EXIF may follow. */
        static const uint8_t icc_head[] = {
            0xFF, 0xD8, 0xFF, 0xE2, 0x9C, 0x40, 'I', 'C', 'C', '_'};
        assert(picco_jpeg_exif_orientation_head(icc_head,
                                                sizeof(icc_head)) == 0);
        assert(picco_jpeg_exif_orientation(icc_head,
                                           sizeof(icc_head)) == 1);
        /* SOS reached with no EXIF: settled upright. */
        static const uint8_t sos_head[] = {
            0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 'J', 'F',
            0xFF, 0xDA, 0x00, 0x08};
        assert(picco_jpeg_exif_orientation_head(sos_head,
                                                sizeof(sos_head)) == 1);
        /* Buffer ends right after a complete segment, before SOS. */
        assert(picco_jpeg_exif_orientation_head(sos_head, 8) == 0);
    }

    /* <pre> verse/code: line breaks and indent survive conversion,
     * unlike flowing text where txt_char collapses all whitespace. */
    {
        picco_fmt_pre_t pre = {0};
        int n = -1;
        /* Outside <pre> everything is ordinary flowing text. */
        assert(picco_fmt_pre_feed(&pre, '\n', &n) == PICCO_PRE_CHAR);
        assert(picco_fmt_pre_feed(&pre, ' ', &n) == PICCO_PRE_CHAR);
        picco_fmt_pre_open(&pre);
        /* The newline right after <pre> is markup, not a blank line. */
        assert(picco_fmt_pre_feed(&pre, '\r', &n) == PICCO_PRE_NONE);
        assert(picco_fmt_pre_feed(&pre, '\n', &n) == PICCO_PRE_NONE);
        /* Indent preserved (tab = 4), run capped so a huge indent
         * cannot push the line off the narrow screen. */
        assert(picco_fmt_pre_feed(&pre, ' ', &n) == PICCO_PRE_SPACES && n == 1);
        assert(picco_fmt_pre_feed(&pre, '\t', &n) == PICCO_PRE_SPACES && n == 4);
        for (int i = 0; i < 40; i++) picco_fmt_pre_feed(&pre, ' ', &n);
        assert(n == 0);   /* cap reached: extra spaces dropped */
        assert(picco_fmt_pre_feed(&pre, 'R', &n) == PICCO_PRE_CHAR);
        assert(picco_fmt_pre_feed(&pre, '\n', &n) == PICCO_PRE_NEWLINE);
        assert(picco_fmt_pre_feed(&pre, '\n', &n) == PICCO_PRE_NEWLINE);  /* blank line */
        /* CRLF is one break, not two. */
        assert(picco_fmt_pre_feed(&pre, '\r', &n) == PICCO_PRE_NEWLINE);
        assert(picco_fmt_pre_feed(&pre, '\n', &n) == PICCO_PRE_NONE);
        /* CR-only blank line is two breaks (old-Mac verse): the
         * second CR is a new break, not CRLF's second half. */
        assert(picco_fmt_pre_feed(&pre, '\r', &n) == PICCO_PRE_NEWLINE);
        assert(picco_fmt_pre_feed(&pre, '\r', &n) == PICCO_PRE_NEWLINE);
        assert(picco_fmt_pre_feed(&pre, 'x', &n) == PICCO_PRE_CHAR);
        /* "<pre>\r\rx": markup CR swallowed, second CR is one
         * leading blank line, not zero. */
        picco_fmt_pre_t pre2 = {0};
        picco_fmt_pre_open(&pre2);
        assert(picco_fmt_pre_feed(&pre2, '\r', &n) == PICCO_PRE_NONE);
        assert(picco_fmt_pre_feed(&pre2, '\r', &n) == PICCO_PRE_NEWLINE);
        assert(picco_fmt_pre_feed(&pre2, 'x', &n) == PICCO_PRE_CHAR);
        /* Nested <pre> needs both closes before flowing resumes. */
        picco_fmt_pre_open(&pre);
        assert(picco_fmt_pre_close(&pre));
        assert(picco_fmt_pre_feed(&pre, '\n', &n) == PICCO_PRE_NEWLINE);
        assert(picco_fmt_pre_close(&pre));
        assert(!picco_fmt_pre_close(&pre));   /* stray close: no-op */
        assert(picco_fmt_pre_feed(&pre, '\n', &n) == PICCO_PRE_CHAR);
    }

    /* Block-tag newlines: <br><br> is a paragraph/scene break in
     * older EPUBs without <p>, so each <br> adds one newline capped
     * at a blank line; <hr> is a scene break outright. */
    assert(picco_fmt_block_newlines("br", false, 0) == 1);
    assert(picco_fmt_block_newlines("br", false, 1) == 2);
    assert(picco_fmt_block_newlines("br", false, 2) == 2);   /* triple <br> capped */
    assert(picco_fmt_block_newlines("BR", false, 1) == 2);
    assert(picco_fmt_block_newlines("hr", false, 0) == 2);
    assert(picco_fmt_block_newlines("p", true, 0) == 2);
    assert(picco_fmt_block_newlines("h2", true, 0) == 2);
    assert(picco_fmt_block_newlines("p", false, 0) == 1);
    assert(picco_fmt_block_newlines("div", true, 0) == 1);
    assert(picco_fmt_block_newlines(NULL, false, 0) == 1);

    /* Block tags separate text in minified EPUBs: a chapter written
     * <article>Alpha</article><aside>Beta</aside> with no whitespace
     * between tags ran together ("AlphaBeta") for every block tag
     * the old list missed. Inline tags must stay non-block or
     * <em>word</em>s would split mid-sentence. */
    static const char *block_tags[] = {
        "p", "div", "br", "hr", "h1", "h2", "h3", "h4", "h5", "h6",
        "li", "ul", "ol", "tr", "td", "th", "table", "blockquote",
        "section", "header", "footer", "figure", "figcaption", "title",
        "article", "aside", "main", "nav", "address", "dl", "dt", "dd",
        "details", "summary", "caption", "menu", "fieldset", "legend",
        "form", "hgroup", "search", "dialog", "thead", "tbody", "tfoot",
        /* Legacy blocks in older EPUBs: <center> scene breaks, <dir>
         * lists and <listing>/<xmp> verse glued to neighbours. */
        "center", "dir", "listing", "xmp",
        /* Inline SVG: <title> already separated, but <desc> and
         * chart-label <text> elements glued ("Sales20242025"), and
         * the <svg> container glued to surrounding paragraphs. */
        "svg", "desc", "text",
        /* Media/form containers: fallback and <option> text glued
         * to neighbours in minified EPUB3 interactive chapters
         * ("AlphaBeta"); <math> stays inline (see inline list). */
        "audio", "video", "canvas", "object", "iframe", "picture",
        "select", "option", "optgroup", "textarea",
        /* Remaining interactive controls + <noscript> fallback:
         * minified quiz chapters glued choices ("Choice AChoice B"
         * from two <label>s); noscript is the rendered text here
         * because the reader runs no script. */
        "button", "label", "output", "progress", "meter", "noscript",
    };
    for (size_t i = 0; i < sizeof(block_tags) / sizeof(block_tags[0]); i++)
        assert(picco_fmt_is_block_tag(block_tags[i]));
    assert(picco_fmt_is_block_tag("ARTICLE"));
    assert(picco_fmt_is_block_tag("Dt"));
    static const char *inline_tags[] = {
        "a", "em", "strong", "span", "i", "b", "sup", "sub", "code",
        "small", "mark", "abbr", "cite", "q", "time", "wbr", "",
        "math", "mi", "mo", "mn",   /* inline formulae stay inline */
    };
    for (size_t i = 0; i < sizeof(inline_tags) / sizeof(inline_tags[0]); i++)
        assert(!picco_fmt_is_block_tag(inline_tags[i]));
    assert(!picco_fmt_is_block_tag(NULL));
    assert(!picco_fmt_is_block_tag("articles"));   /* no prefix match */
    assert(!picco_fmt_is_block_tag("p2"));

    /* Ruby annotation: <ruby>base<rt>reading</rt></ruby> renders the
     * reading above the base; flattened naively it interleaves into
     * the sentence ("base reading" glued per word, rp fallback
     * parens included). rt/rp/rtc content is annotation, not book
     * text; the ruby base itself stays. */
    assert(picco_fmt_is_annotation_tag("rt"));
    assert(picco_fmt_is_annotation_tag("rp"));
    assert(picco_fmt_is_annotation_tag("rtc"));
    assert(picco_fmt_is_annotation_tag("RT"));
    /* MathML <annotation> beside <semantics> presentation markup
     * is a second copy of the formula (TeX source); flattened it
     * printed the formula twice, glued. annotation-xml arrives
     * from the tag-name parser as "annotation" (hyphen stops it),
     * but the helper recognises the full name too. */
    assert(picco_fmt_is_annotation_tag("annotation"));
    assert(picco_fmt_is_annotation_tag("ANNOTATION"));
    assert(picco_fmt_is_annotation_tag("annotation-xml"));
    assert(!picco_fmt_is_annotation_tag("annotations"));
    assert(!picco_fmt_is_annotation_tag("annotation2"));
    assert(!picco_fmt_is_annotation_tag("ruby"));
    assert(!picco_fmt_is_annotation_tag("rb"));
    assert(!picco_fmt_is_annotation_tag("r"));
    assert(!picco_fmt_is_annotation_tag("rt2"));
    assert(!picco_fmt_is_annotation_tag(""));
    assert(!picco_fmt_is_annotation_tag(NULL));

    /* Shared manga page-ext set: folder scan, chapter page count
     * (read-state growth protection) and the subdir-mtime gate must
     * agree, or a finished chapter gaining webp/gif/tif/heic pages
     * still counts unchanged, stays in the Read lane, and
     * Delete-all-read takes pages never seen. */
    assert(picco_manga_page_ext("001.jpg"));
    assert(picco_manga_page_ext("002.JPEG"));
    assert(picco_manga_page_ext("003.png"));
    assert(picco_manga_page_ext("004.bmp"));
    assert(picco_manga_page_ext("005.raw"));
    assert(picco_manga_page_ext("006.webp"));
    assert(picco_manga_page_ext("007.avif"));
    assert(picco_manga_page_ext("008.gif"));
    assert(picco_manga_page_ext("009.tif"));
    assert(picco_manga_page_ext("010.TIFF"));
    assert(picco_manga_page_ext("011.heic"));
    assert(picco_manga_page_ext("012.heif"));
    assert(picco_manga_page_ext("013.jfif"));   /* JPEG aliases: a pack */
    assert(picco_manga_page_ext("014.JPE"));    /* of these scanned to 0 */
    assert(picco_manga_page_ext("015.jxl"));    /* JPEG XL: counted as */
    assert(picco_manga_page_ext("016.JXL"));    /* unseen, never dropped */
    assert(picco_manga_page_ext("ch.01/013.jpg"));   /* basename ext */
    assert(!picco_manga_page_ext("notes.txt"));
    assert(!picco_manga_page_ext("001.jpg.txt"));
    assert(!picco_manga_page_ext("001jpg"));
    assert(!picco_manga_page_ext(".jpg"));            /* no stem */
    assert(!picco_manga_page_ext("dir.jpg/page"));    /* dot in dir only */
    assert(!picco_manga_page_ext(""));
    assert(!picco_manga_page_ext(NULL));

    /* CBZ page names: every image ext the folder scan counts as a
     * page must count inside a CBZ too, or gif/avif/heic pages are
     * silently dropped and the chapter marks finished over pages
     * never seen (renderable still refuses them -> truncated). */
    assert(picco_cbz_is_image_name("001.jpg"));
    assert(picco_cbz_is_image_name("ch/002.JPEG"));
    assert(picco_cbz_is_image_name("003.png"));
    assert(picco_cbz_is_image_name("004.webp"));
    assert(picco_cbz_is_image_name("005.bmp"));
    assert(picco_cbz_is_image_name("006.gif"));
    assert(picco_cbz_is_image_name("007.avif"));
    assert(picco_cbz_is_image_name("008.tif"));
    assert(picco_cbz_is_image_name("009.tiff"));
    assert(picco_cbz_is_image_name("010.heic"));
    assert(picco_cbz_is_image_name("011.heif"));
    assert(picco_cbz_is_image_name("012.raw"));
    assert(picco_cbz_is_image_name("013.jfif"));
    assert(picco_cbz_is_image_name("ch/014.jpe"));
    assert(picco_cbz_is_image_name("015.jxl"));
    /* JXL counts as a page but cannot render: kept-unseen /
     * truncated, so the chapter never marks finished over it. */
    assert(!picco_folder_page_renderable("015.jxl", 50000));
    assert(!picco_cbz_page_renderable("015.jxl", 8, 0, 40000, 50000));
    assert(!picco_cbz_is_image_name("ComicInfo.xml"));
    assert(!picco_cbz_is_image_name("__MACOSX/._001.jpg"));
    assert(!picco_cbz_is_image_name(".hidden.jpg"));
    assert(!picco_cbz_is_image_name("ch/.001.jpg"));
    assert(!picco_cbz_is_image_name("001.jpg.txt"));
    assert(!picco_cbz_is_image_name("noext"));
    assert(!picco_cbz_is_image_name(NULL));
    /* Length-bounded twin judges raw central-directory names of
     * entries blanked at zip-open (not NUL-terminated, >= 256
     * chars, control bytes): a blanked page must still count as a
     * page so CBZ open reports truncated, a blanked ComicInfo.xml
     * must not. The slice is not NUL-terminated at len. */
    {
        char raw[320];
        memset(raw, 'a', sizeof(raw));
        memcpy(raw, "chapter/", 8);
        memcpy(raw + 300, "/002.JPG", 8);
        assert(picco_cbz_is_image_name_len(raw, 308));
        memcpy(raw + 300, "/ComicInfo.xml", 14);
        assert(!picco_cbz_is_image_name_len(raw, 314));
        assert(picco_cbz_is_image_name_len("ch/001.jpgXYZ", 10));
        assert(!picco_cbz_is_image_name_len("ch/.001.jpg", 11));
        assert(!picco_cbz_is_image_name_len("__MACOSX/._001.jpg", 18));
        assert(picco_cbz_is_image_name_len("ch/001\x01.jpg", 11));
        assert(!picco_cbz_is_image_name_len("", 0));
        assert(!picco_cbz_is_image_name_len(NULL, 3));
        assert(picco_cbz_is_image_name_len("ch/001．ｊｐｇ",
                                           strlen("ch/001．ｊｐｇ")));
    }

    /* EPUB srcset-only <img>: first-candidate-only took the
     * smallest of a conventional ascending srcset (240w shown at
     * the 460px picture width, blurry), split a comma-bearing
     * filename at the comma (picture lost, alt only), and a
     * srcset value past the old 256-byte copy buffer failed
     * whole. Pick the smallest width that covers the picture
     * width, else the largest below it, else the first. */
    {
        char out[64];
        const char *asc = "images/map-240.jpg 240w, "
                          "images/map-480.jpg 480w, "
                          "images/map-960.jpg 960w";
        assert(picco_fmt_srcset_pick(asc, strlen(asc), 460,
                                     out, sizeof(out)));
        assert(!strcmp(out, "images/map-480.jpg"));
        const char *below = "a-120.jpg 120w, a-240.jpg 240w";
        assert(picco_fmt_srcset_pick(below, strlen(below), 460,
                                     out, sizeof(out)));
        assert(!strcmp(out, "a-240.jpg"));
        const char *above = "a-960.jpg 960w, a-1920.jpg 1920w";
        assert(picco_fmt_srcset_pick(above, strlen(above), 460,
                                     out, sizeof(out)));
        assert(!strcmp(out, "a-960.jpg"));
        /* Comma inside the filename is not a separator; only a
         * trailing comma is. */
        const char *comma = "images/map,detail.jpg 480w, "
                            "images/map,small.jpg 240w";
        assert(picco_fmt_srcset_pick(comma, strlen(comma), 460,
                                     out, sizeof(out)));
        assert(!strcmp(out, "images/map,detail.jpg"));
        const char *trailing = "images/only.jpg,";
        assert(picco_fmt_srcset_pick(trailing, strlen(trailing), 460,
                                     out, sizeof(out)));
        assert(!strcmp(out, "images/only.jpg"));
        /* Density-only srcset: first candidate (1x by convention). */
        const char *dens = "a.jpg 1x, a@2x.jpg 2x";
        assert(picco_fmt_srcset_pick(dens, strlen(dens), 460,
                                     out, sizeof(out)));
        assert(!strcmp(out, "a.jpg"));
        /* A candidate that cannot fit whole is skipped, not
         * truncated into a wrong path. */
        char small[16];
        const char *longfirst =
            "images/a-very-long-name-480.jpg 480w, b.jpg 240w";
        assert(picco_fmt_srcset_pick(longfirst, strlen(longfirst),
                                     460, small, sizeof(small)));
        assert(!strcmp(small, "b.jpg"));
        assert(!picco_fmt_srcset_pick("", 0, 460, out, sizeof(out)));
        assert(!picco_fmt_srcset_pick(NULL, 0, 460, out, sizeof(out)));
    }

    puts("all formats tests passed");
    return 0;
}
