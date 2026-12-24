/* Host test: Adam7 interlaced PNG through picco_formats.c with a
 * zlib-backed tinfl stub (host_stubs_zlib). Regression: the first
 * row of each pass unfilters against a zero prior row; the decoder
 * zeroed prev before the cur/prev swap, so Up/Average/Paeth first
 * rows (and rows chained below them) decoded garbled -- 2688 of
 * 4096 pixels wrong on a 64x64 gray page.
 *
 *   cc -Wall -Wextra -Ihost_stubs_zlib -Ihost_stubs -I.. \
 *      -DCACHE_DIR='"/tmp/picco_png_test/cache"' \
 *      -include host_stubs/host_compat.h \
 *      test_picco_png_interlace.c ../picco_formats.c \
 *      ../picco_archive.c ../picco_textnorm.c ../picco_heavy.c \
 *      -lz -o /tmp/t && /tmp/t
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "../picco_formats.h"

static const int X0[7] = {0, 4, 0, 2, 0, 1, 0};
static const int Y0[7] = {0, 0, 4, 0, 2, 0, 1};
static const int XS[7] = {8, 8, 4, 4, 2, 2, 1};
static const int YS[7] = {8, 8, 8, 4, 4, 2, 2};

static uint8_t px(int x, int y, int ch)
{
    return (uint8_t)(x * (3 + ch * 2) + y * (7 + ch * 4) + 40 + ch * 31);
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
}

/* Encode a gray (ch=1) or RGB (ch=3) PNG, filters cycling 1..4 so
 * pass first rows hit Sub/Up/Average/Paeth. Returns malloc'd PNG. */
static uint8_t *encode_png(int w, int h, int ch, int interlace, size_t *out_len)
{
    size_t raw_cap = (size_t)(w * ch + 1) * h * 2 + 64;
    uint8_t *raw = malloc(raw_cap);
    assert(raw);
    size_t rn = 0;
    int passes = interlace ? 7 : 1;
    for (int p = 0; p < passes; p++) {
        int pw = 0, ph = 0;
        for (int x = interlace ? X0[p] : 0; x < w; x += interlace ? XS[p] : 1) pw++;
        for (int y = interlace ? Y0[p] : 0; y < h; y += interlace ? YS[p] : 1) ph++;
        if (!pw || !ph) continue;
        uint8_t *prev = calloc((size_t)pw * ch, 1);   /* zero prior row */
        assert(prev);
        int py = 0;
        for (int y = interlace ? Y0[p] : 0; y < h; y += interlace ? YS[p] : 1, py++) {
            uint8_t *row = malloc((size_t)pw * ch);
            assert(row);
            int xi = 0;
            for (int x = interlace ? X0[p] : 0; x < w; x += interlace ? XS[p] : 1, xi++)
                for (int c = 0; c < ch; c++)
                    row[xi * ch + c] = px(x, y, c);
            int filter = 1 + ((p + py) % 4);
            raw[rn++] = (uint8_t)filter;
            for (int i = 0; i < pw * ch; i++) {
                int left = i >= ch ? row[i - ch] : 0;
                int up = prev[i];
                int upleft = i >= ch ? prev[i - ch] : 0;
                int pred = filter == 1 ? left
                         : filter == 2 ? up
                         : filter == 3 ? (left + up) / 2
                         : paeth(left, up, upleft);
                raw[rn++] = (uint8_t)(row[i] - pred);
            }
            memcpy(prev, row, (size_t)pw * ch);
            free(row);
        }
        free(prev);
    }
    uLongf clen = compressBound((uLong)rn);
    uint8_t *comp = malloc(clen);
    assert(comp && compress(comp, &clen, raw, (uLong)rn) == Z_OK);
    free(raw);

    size_t cap = 8 + 25 + 12 + clen + 12;
    uint8_t *png = malloc(cap);
    assert(png);
    size_t n = 0;
    memcpy(png + n, "\x89PNG\r\n\x1a\n", 8); n += 8;
    uint8_t ihdr[13] = {(uint8_t)(w >> 24), (uint8_t)(w >> 16),
                        (uint8_t)(w >> 8), (uint8_t)w,
                        (uint8_t)(h >> 24), (uint8_t)(h >> 16),
                        (uint8_t)(h >> 8), (uint8_t)h,
                        8, (uint8_t)(ch == 3 ? 2 : 0), 0, 0,
                        (uint8_t)interlace};
    struct { const char *type; const uint8_t *data; size_t len; } chunks[3] = {
        {"IHDR", ihdr, 13}, {"IDAT", comp, clen}, {"IEND", NULL, 0}};
    for (int i = 0; i < 3; i++) {
        size_t len = chunks[i].len;
        png[n++] = (uint8_t)(len >> 24); png[n++] = (uint8_t)(len >> 16);
        png[n++] = (uint8_t)(len >> 8); png[n++] = (uint8_t)len;
        size_t crc_start = n;
        memcpy(png + n, chunks[i].type, 4); n += 4;
        if (len) { memcpy(png + n, chunks[i].data, len); n += len; }
        uint32_t crc = (uint32_t)crc32(0, png + crc_start, (uInt)(4 + len));
        png[n++] = (uint8_t)(crc >> 24); png[n++] = (uint8_t)(crc >> 16);
        png[n++] = (uint8_t)(crc >> 8); png[n++] = (uint8_t)crc;
    }
    free(comp);
    *out_len = n;
    return png;
}

static void check(int w, int h, int ch, int interlace)
{
    size_t len;
    uint8_t *png = encode_png(w, h, ch, interlace, &len);
    uint8_t *gray = malloc((size_t)w * h);
    assert(gray);
    esp_err_t e = picco_fmt_image_sized(png, len, gray, w, h);
    assert(e == ESP_OK);
    int bad = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int want = ch == 1 ? px(x, y, 0)
                     : (px(x, y, 0) * 77 + px(x, y, 1) * 150 +
                        px(x, y, 2) * 29) >> 8;
            if (gray[y * w + x] != want) bad++;
        }
    if (bad)
        printf("FAIL %dx%d ch%d interlace%d: %d bad pixels\n",
               w, h, ch, interlace, bad);
    assert(bad == 0);
    free(gray);
    free(png);
}

/* Strip bw1 path (Harry 2026-12-23: PNG pages OOMed the gray
 * path at ~135K free PSRAM): a big portrait PNG decodes row by
 * row into the 48K bitmap; interlaced/landscape refuse to the
 * checked gray path instead of crashing. */
static void check_bw1(int w, int h, int interlace, esp_err_t want)
{
    size_t len = 0;
    uint8_t *png = encode_png(w, h, 1, interlace, &len);
    const char *path = "/tmp/picco_png_bw1_test.png";
    FILE *f = fopen(path, "wb");
    assert(f);
    assert(fwrite(png, 1, len, f) == len);
    fclose(f);
    static uint8_t bw1[60 * 800];
    memset(bw1, 0xA5, sizeof(bw1));
    esp_err_t e = picco_fmt_png_file_bw1(path, bw1);
    if (e != want)
        printf("FAIL bw1 %dx%d interlace%d: err %d want %d\n",
               w, h, interlace, (int)e, (int)want);
    assert(e == want);
    if (want == ESP_OK) {
        int ink = 0;
        for (size_t i = 0; i < sizeof(bw1); i++) {
            uint8_t b = bw1[i];
            while (b) { ink += b & 1; b >>= 1; }
        }
        assert(ink > 1000 && ink < 480 * 800 - 1000);
    }
    free(png);
}

int main(void)
{
    check(64, 64, 1, 1);   /* the regression */
    check(64, 64, 1, 0);   /* plain control */
    check(37, 53, 3, 1);   /* RGB, odd size, Adam7 */
    check(37, 53, 3, 0);
    check(9, 11, 1, 1);    /* tiny: several passes nearly empty */
    check_bw1(1200, 1800, 0, ESP_OK);          /* manga-size page */
    check_bw1(64, 64, 1, ESP_ERR_NOT_SUPPORTED); /* interlaced: gray path */
    check_bw1(1600, 960, 0, ESP_ERR_NOT_SUPPORTED); /* landscape spread */
    printf("png interlace ok\n");
    return 0;
}
