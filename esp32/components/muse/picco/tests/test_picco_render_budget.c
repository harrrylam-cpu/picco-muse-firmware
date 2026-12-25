/* Host test: boss-graded render pass bar (batch A, 2026-12-25).
 *
 * Definitions (boss Dash, adopted): retained residency = heap
 * caches + static EXT_RAM, total <= 512K; render transient
 * <= 128K with the 48K bw1 bitmap counted separately; device
 * PSRAM-free floor >= 512K is proven-tier (Harry's screen), not
 * host-provable. This test is the ship-tier half: the real
 * picco_formats.c strip decoders, allocator-measured, with
 * retained caches pre-loaded to the 512K cap.
 *
 * Two builds (wrap counting is incompatible with ASan):
 *   # allocator-measured, cap-enforced:
 *   mkdir -p /tmp/picco_tjpgd && cp ../../../../managed_components/freeink-sdk/libs/book/FreeInkBook/third_party/tjpgd/tjpgd.* /tmp/picco_tjpgd/ && sed -i -E 's/JD_FORMAT([[:space:]]+)2/JD_FORMAT\10/' /tmp/picco_tjpgd/tjpgdcnf.h
 *   cc -Wall -Wextra -Ihost_stubs_budget -Ihost_stubs_zlib -Ihost_stubs -I.. \
 *      -DCACHE_DIR='"/tmp/picco_budget_test/cache"' -DPICCO_BUDGET_WRAP \
 *      -include host_stubs/host_compat.h \
 *      test_picco_render_budget.c ../picco_formats.c ../picco_archive.c \
 *      ../picco_textnorm.c ../picco_heavy.c /tmp/picco_tjpgd/tjpgd.c \
 *      -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
 *      -lz -o /tmp/t && /tmp/t
 *   # sanitizer build (same fixtures/poison/flips, no counting):
 *   cc -Wall -Wextra -fsanitize=address,undefined \
 *      -Ihost_stubs_budget -Ihost_stubs_zlib -Ihost_stubs -I.. \
 *      -DCACHE_DIR='"/tmp/picco_budget_test/cache"' \
 *      -include host_stubs/host_compat.h \
 *      test_picco_render_budget.c ../picco_formats.c ../picco_archive.c \
 *      ../picco_textnorm.c ../picco_heavy.c /tmp/picco_tjpgd/tjpgd.c \
 *      -lz -o /tmp/t && /tmp/t
 *
 * Fixtures are generated in-test: PNGs via zlib deflate streaming
 * (never whole-file in the fixture writer either), JPEGs via a
 * DC-only baseline encoder below (constant 8x8 blocks, custom
 * Huffman tables) so largest-by-dimensions and COM-padded
 * largest-by-file-size pages exist without binary blobs.
 * A whole-file buffer in the decoder would blow the 128K cap and
 * fail the render assert: that is the point.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>
#include "../picco_formats.h"
#include "../picco_manga_seek.h"

#define RETAINED_CAP (512u * 1024u)
#define TRANSIENT_CAP (128u * 1024u)
#define BW1_BYTES (60u * 800u)
#define DIR "/tmp/picco_budget_test"

/* ── counting allocator (wrap build) ─────────────────────────── */
#ifdef PICCO_BUDGET_WRAP
void *__real_malloc(size_t n);
void *__real_calloc(size_t a, size_t b);
void *__real_realloc(void *p, size_t n);
void __real_free(void *p);
#define MAX_TRACK 16384
static struct { void *p; size_t n; } s_track[MAX_TRACK];
static size_t s_live, s_peak, s_cap; /* cap 0 = unenforced */
static void track_add(void *p, size_t n)
{
    if (!p) return;
    for (int i = 0; i < MAX_TRACK; i++)
        if (!s_track[i].p) { s_track[i].p = p; s_track[i].n = n; break; }
    s_live += n;
    if (s_live > s_peak) s_peak = s_live;
}
static size_t track_remove(void *p)
{
    if (!p) return 0;
    for (int i = 0; i < MAX_TRACK; i++)
        if (s_track[i].p == p) {
            size_t n = s_track[i].n;
            s_track[i].p = NULL; s_track[i].n = 0;
            s_live -= n;
            return n;
        }
    return 0; /* allocated before tracking / by libc internals */
}
static bool over_cap(size_t n) { return s_cap && s_live + n > s_cap; }
void *__wrap_malloc(size_t n)
{
    if (over_cap(n)) return NULL;
    void *p = __real_malloc(n);
    track_add(p, n);
    return p;
}
void *__wrap_calloc(size_t a, size_t b)
{
    if (over_cap(a * b)) return NULL;
    void *p = __real_calloc(a, b);
    track_add(p, a * b);
    return p;
}
void *__wrap_realloc(void *p, size_t n)
{
    size_t old = 0;
    for (int i = 0; i < MAX_TRACK; i++)
        if (s_track[i].p == p) old = s_track[i].n;
    if (s_cap && s_live - old + n > s_cap) return NULL;
    void *q = __real_realloc(p, n);
    if (q) { track_remove(p); track_add(q, n); }
    return q;
}
void __wrap_free(void *p) { track_remove(p); __real_free(p); }
#endif

/* Snapshot live/peak and arm the cap for one render. Returns the
 * transient peak in bytes (wrap build), 0 otherwise. */
static size_t s_base;
static void budget_begin(void)
{
#ifdef PICCO_BUDGET_WRAP
    s_base = s_live;
    s_peak = s_live;
    s_cap = s_live + TRANSIENT_CAP;
#endif
}
static size_t budget_end(const char *what)
{
#ifdef PICCO_BUDGET_WRAP
    size_t transient = s_peak - s_base;
    printf("  %-34s transient %6zu B (cap %u) live-after %+zd\n",
           what, transient, TRANSIENT_CAP, (long)s_live - (long)s_base);
    assert(transient <= TRANSIENT_CAP);
    assert(s_live == s_base); /* render frees everything it took */
    s_cap = 0;
    return transient;
#else
    (void)what;
    return 0;
#endif
}

/* Retained caches pre-loaded to cap: cover thumbs 128K (the
 * instrumentation LRU cap) + Dash News archive 128K + library/
 * misc retained 256K = 512K total residency ceiling. */
static uint8_t *s_retained[4];
static void preload_retained(void)
{
    static const size_t caps[4] = {128u << 10, 128u << 10,
                                   128u << 10, 128u << 10};
    size_t total = 0;
    for (int i = 0; i < 4; i++) {
        s_retained[i] = malloc(caps[i]);
        assert(s_retained[i]);
        memset(s_retained[i], 0xA5, caps[i]);
        total += caps[i];
    }
    assert(total == RETAINED_CAP);
}
static void drop_retained(void)
{
    for (int i = 0; i < 4; i++) { free(s_retained[i]); s_retained[i] = NULL; }
}

/* ── PNG fixture writer (streaming deflate) ──────────────────── */
static void be32(uint8_t *p, uint32_t v)
{
    p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
}
static void png_chunk(FILE *f, const char *type, const uint8_t *d, size_t n)
{
    uint8_t hdr[8];
    be32(hdr, (uint32_t)n);
    memcpy(hdr + 4, type, 4);
    fwrite(hdr, 1, 8, f);
    if (n) fwrite(d, 1, n, f);
    uLong crc = crc32(crc32(0, (const Bytef *)type, 4), d, (uInt)n);
    uint8_t c[4];
    be32(c, (uint32_t)crc);
    fwrite(c, 1, 4, f);
}
/* mode: 0 = solid gray, 1 = LCG noise (incompressible, big file) */
static void write_png(const char *path, int w, int h, int ctype, int mode,
                      int interlace, long pad_bytes)
{
    FILE *f = fopen(path, "wb");
    assert(f);
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);
    uint8_t ihdr[13];
    be32(ihdr, (uint32_t)w);
    be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = (uint8_t)ctype; ihdr[10] = ihdr[11] = 0;
    ihdr[12] = (uint8_t)interlace;
    png_chunk(f, "IHDR", ihdr, 13);
    if (pad_bytes > 0) { /* ancillary tEXt padding: file size only */
        uint8_t *pad = malloc(65536);
        assert(pad);
        memset(pad, 'x', 65536);
        memcpy(pad, "Comment\0", 8);
        while (pad_bytes > 0) {
            size_t n = pad_bytes > 65536 ? 65536 : (size_t)pad_bytes;
            png_chunk(f, "tEXt", pad, n);
            pad_bytes -= (long)n;
        }
        free(pad);
    }
    int ch = ctype == 2 ? 3 : ctype == 6 ? 4 : 1;
    size_t rowbytes = (size_t)w * ch;
    uint8_t *row = malloc(rowbytes + 1);
    assert(row);
    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    assert(deflateInit(&zs, mode ? 1 : 6) == Z_OK);
    uint8_t out[16384];
    uint32_t lcg = 12345;
    for (int y = 0; y < h; y++) {
        row[0] = 0; /* filter none */
        if (mode) {
            for (size_t i = 1; i <= rowbytes; i++) {
                lcg = lcg * 1664525u + 1013904223u;
                row[i] = (uint8_t)(lcg >> 24);
            }
        } else {
            memset(row + 1, y < h / 2 ? 0 : 255, rowbytes);
        }
        zs.next_in = row;
        zs.avail_in = (uInt)(rowbytes + 1);
        int flush = y == h - 1 ? Z_FINISH : Z_NO_FLUSH;
        do {
            zs.next_out = out;
            zs.avail_out = sizeof(out);
            assert(deflate(&zs, flush) != Z_STREAM_ERROR);
            size_t have = sizeof(out) - zs.avail_out;
            if (have) png_chunk(f, "IDAT", out, have);
        } while (zs.avail_out == 0);
    }
    deflateEnd(&zs);
    free(row);
    png_chunk(f, "IEND", NULL, 0);
    fclose(f);
}

/* ── JPEG fixture writer (DC-only baseline, custom Huffman) ──── */
typedef struct { FILE *f; uint32_t acc; int nbits; } bitw_t;
static void put_bits(bitw_t *b, uint32_t code, int len)
{
    b->acc = (b->acc << len) | code;
    b->nbits += len;
    while (b->nbits >= 8) {
        uint8_t byte = (uint8_t)(b->acc >> (b->nbits - 8));
        fputc(byte, b->f);
        if (byte == 0xFF) fputc(0, b->f); /* stuffing */
        b->nbits -= 8;
        b->acc &= (1u << b->nbits) - 1;
    }
}
static void marker(FILE *f, int m) { fputc(0xFF, f); fputc(m, f); }
static void seg16(FILE *f, int v) { fputc(v >> 8, f); fputc(v & 255, f); }
/* opts: sof marker (0xC0 baseline / 0xC2 progressive), EXIF
 * orientation (0 = none), COM padding bytes before SOS. */
static void write_jpeg(const char *path, int w, int h, int gray,
                       int sof, int exif_ori, long pad_bytes)
{
    FILE *f = fopen(path, "wb");
    assert(f);
    marker(f, 0xD8); /* SOI */
    if (exif_ori) {
        marker(f, 0xE1);
        seg16(f, 2 + 6 + 8 + 2 + 12 + 4);
        fwrite("Exif\0\0", 1, 6, f);
        fwrite("II*\0\x08\0\0\0", 1, 8, f);
        seg16(f, 0x0100); /* 1 entry, little-endian */
        fputc(0x12, f); fputc(0x01, f);       /* tag 0x0112 */
        fputc(3, f); fputc(0, f);             /* type SHORT */
        fwrite("\x01\0\0\0", 1, 4, f);        /* count 1 */
        fputc(exif_ori, f); fputc(0, f); fputc(0, f); fputc(0, f);
        fwrite("\0\0\0\0", 1, 4, f);          /* next IFD */
    }
    while (pad_bytes > 0) { /* COM padding: file size only */
        long n = pad_bytes > 65533 ? 65533 : pad_bytes;
        marker(f, 0xFE);
        seg16(f, (int)n + 2);
        for (long i = 0; i < n; i++) fputc('x', f);
        pad_bytes -= n;
    }
    marker(f, 0xDB); /* DQT table 0, all 16 */
    seg16(f, 2 + 1 + 64);
    fputc(0, f);
    for (int i = 0; i < 64; i++) fputc(16, f);
    marker(f, sof); /* SOF */
    seg16(f, 2 + 1 + 2 + 2 + 1 + 3);
    fputc(8, f);
    seg16(f, h);
    seg16(f, w);
    fputc(1, f);              /* 1 component */
    fputc(1, f); fputc(0x11, f); fputc(0, f);
    /* DHT: DC table 0: 12 symbols (categories 0..11), all len 4.
     * AC table 0: 1 symbol (EOB 0x00), len 2. */
    marker(f, 0xC4);
    seg16(f, 2 + (1 + 16 + 12) + (1 + 16 + 1));
    fputc(0x00, f);
    for (int i = 0; i < 16; i++) fputc(i == 3 ? 12 : 0, f);
    for (int i = 0; i < 12; i++) fputc(i, f);
    fputc(0x10, f);
    for (int i = 0; i < 16; i++) fputc(i == 1 ? 1 : 0, f);
    fputc(0x00, f);
    marker(f, 0xDA); /* SOS */
    seg16(f, 2 + 1 + 2 + 3);
    fputc(1, f);
    fputc(1, f); fputc(0x00, f);
    fputc(0, f); fputc(63, f); fputc(0, f);
    /* Entropy: constant blocks. DC coeff = 8*(gray-128), /16 quant
     * = (gray-128)/2. Diff from previous block's DC. */
    bitw_t b = {.f = f, .acc = 0, .nbits = 0};
    int dc = (gray - 128) / 2, prev = 0;
    int bw = (w + 7) / 8, bh = (h + 7) / 8;
    for (long i = 0; i < (long)bw * bh; i++) {
        int diff = dc - prev;
        prev = dc;
        int cat = 0, v = diff < 0 ? -diff : diff;
        while (v) { cat++; v >>= 1; }
        put_bits(&b, (uint32_t)cat, 4);          /* DC code = category */
        if (cat) {
            int enc = diff < 0 ? diff - 1 : diff;
            put_bits(&b, (uint32_t)enc & ((1u << cat) - 1), cat);
        }
        put_bits(&b, 0, 2);                      /* EOB */
    }
    if (b.nbits) put_bits(&b, (1u << (8 - b.nbits)) - 1, 8 - b.nbits);
    marker(f, 0xD9); /* EOI */
    fclose(f);
}

static long file_size(const char *path)
{
    struct stat st;
    assert(stat(path, &st) == 0);
    return (long)st.st_size;
}
static void truncate_file(const char *src, const char *dst, long keep)
{
    FILE *in = fopen(src, "rb"), *out = fopen(dst, "wb");
    assert(in && out);
    uint8_t buf[8192];
    while (keep > 0) {
        size_t want = keep > (long)sizeof(buf) ? sizeof(buf) : (size_t)keep;
        size_t got = fread(buf, 1, want, in);
        if (!got) break;
        fwrite(buf, 1, got, out);
        keep -= (long)got;
    }
    fclose(in);
    fclose(out);
}
static void corrupt_byte(const char *src, const char *dst, long ofs)
{
    truncate_file(src, dst, file_size(src));
    FILE *f = fopen(dst, "r+b");
    assert(f);
    fseek(f, ofs, SEEK_SET);
    int c = fgetc(f);
    fseek(f, ofs, SEEK_SET);
    fputc(c ^ 0xFF, f);
    fclose(f);
}
static int ink(const uint8_t *bw1)
{
    int n = 0;
    for (size_t i = 0; i < BW1_BYTES; i++) {
        uint8_t x = bw1[i];
        while (x) { n += x & 1; x >>= 1; }
    }
    return n;
}

int main(void)
{
    mkdir(DIR, 0777);
    char p[256];
    uint8_t *bw1 = malloc(BW1_BYTES); /* the separate 48K bitmap */
    assert(bw1);

    /* Fixtures. Largest-by-dimensions = widest strip-accepted
     * page (PNG rowbytes at the 16K bound; JPEG dims far past
     * the 2048 scaled-row cap). Largest-by-file-size = multi-MB
     * incompressible / padded pages: a whole-file buffer would
     * blow the cap and fail the render. */
    write_png(DIR "/png_maxdim.png", 16384, 13654, 0, 0, 0, 0);
    write_png(DIR "/png_maxdim_rgb.png", 5461, 4551, 2, 0, 0, 0);
    write_png(DIR "/png_noise.png", 1600, 2400, 2, 1, 0, 0);
    write_png(DIR "/png_pad.png", 1600, 2400, 0, 0, 0, 8L << 20);
    write_png(DIR "/png_land.png", 2400, 1600, 0, 0, 0, 0);
    write_png(DIR "/png_wide.png", 16385, 13655, 0, 0, 0, 0);
    write_png(DIR "/png_inter.png", 960, 1600, 0, 0, 1, 0);
    write_png(DIR "/png_good.png", 960, 1600, 0, 0, 0, 0);
    write_jpeg(DIR "/jpg_maxdim.jpg", 8192, 8192, 64, 0xC0, 0, 0);
    write_jpeg(DIR "/jpg_pad.jpg", 1600, 2400, 64, 0xC0, 0, 8L << 20);
    write_jpeg(DIR "/jpg_land.jpg", 2400, 1600, 64, 0xC0, 0, 0);
    write_jpeg(DIR "/jpg_prog.jpg", 960, 1600, 64, 0xC2, 0, 0);
    write_jpeg(DIR "/jpg_exif.jpg", 960, 1600, 64, 0xC0, 6, 0);
    write_jpeg(DIR "/jpg_good.jpg", 960, 1600, 64, 0xC0, 0, 0);
    printf("fixtures: png_noise %ld B, png_pad %ld B, jpg_pad %ld B\n",
           file_size(DIR "/png_noise.png"), file_size(DIR "/png_pad.png"),
           file_size(DIR "/jpg_pad.jpg"));
    assert(file_size(DIR "/png_noise.png") > (4L << 20));

    preload_retained();

    /* Worst pages under cap, caches at caps. */
    struct { const char *path; bool png; } worst[] = {
        {DIR "/png_maxdim.png", true},
        {DIR "/png_maxdim_rgb.png", true},
        {DIR "/png_noise.png", true},
        {DIR "/png_pad.png", true},
        {DIR "/jpg_maxdim.jpg", false},
        {DIR "/jpg_pad.jpg", false},
    };
    for (size_t i = 0; i < sizeof(worst) / sizeof(worst[0]); i++) {
        memset(bw1, 0, BW1_BYTES);
        budget_begin();
        esp_err_t e = worst[i].png ? picco_fmt_png_file_bw1(worst[i].path, bw1)
                                   : picco_fmt_jpeg_file_bw1(worst[i].path, bw1);
        budget_end(worst[i].path);
        assert(e == ESP_OK);
        assert(ink(bw1) > 0);
    }

    /* Fallbacks refuse to the checked gray path, never crash,
     * and allocate nothing like a page buffer doing it. */
    struct { const char *path; bool png; } refuse[] = {
        {DIR "/png_land.png", true},   /* landscape rotates */
        {DIR "/png_wide.png", true},   /* rowbytes past 16K bound */
        {DIR "/png_inter.png", true},  /* interlaced out-of-order */
        {DIR "/jpg_land.jpg", false},
        {DIR "/jpg_prog.jpg", false},  /* progressive: tjpgd no */
        {DIR "/jpg_exif.jpg", false},  /* EXIF-rotated */
    };
    for (size_t i = 0; i < sizeof(refuse) / sizeof(refuse[0]); i++) {
        budget_begin();
        esp_err_t e = refuse[i].png ? picco_fmt_png_file_bw1(refuse[i].path, bw1)
                                    : picco_fmt_jpeg_file_bw1(refuse[i].path, bw1);
        budget_end(refuse[i].path);
        assert(e == ESP_ERR_NOT_SUPPORTED);
    }

    /* Zoom fallback model (reader zoom itself is device-tier):
     * the 960x1600 zoom buffer cannot fit the transient cap, so
     * under pressure it must fail soft to the fit page, and the
     * per-series zoom drops only when the fit retry renders. */
    budget_begin();
    uint8_t *big = malloc(960u * 1600u);
#ifdef PICCO_BUDGET_WRAP
    assert(!big); /* cap refuses the zoom buffer, no crash */
#endif
    free(big);
    budget_end("zoom buffer attempt");
    memset(bw1, 0, BW1_BYTES);
    budget_begin();
    assert(picco_fmt_png_file_bw1(DIR "/png_good.png", bw1) == ESP_OK);
    budget_end("zoom fit fallback");
    assert(picco_manga_zoom_drop_on_fit(true, true));
    assert(!picco_manga_zoom_drop_on_fit(true, false));
    assert(!picco_manga_zoom_drop_on_fit(false, true));

    /* Drop-caches retry: with retained at cap and the transient
     * budget squeezed to nothing, render fails soft (NO_MEM /
     * FAIL, no crash); dropping retained caches frees the room
     * and the same page renders. Models the reader OOM retry. */
#ifdef PICCO_BUDGET_WRAP
    s_cap = s_live + 4096; /* squeezed: decoder buffers cannot fit */
    esp_err_t e = picco_fmt_png_file_bw1(DIR "/png_good.png", bw1);
    assert(e != ESP_OK);
    s_cap = 0;
    printf("  squeezed render failed soft: %d\n", (int)e);
#endif
    drop_retained();
    memset(bw1, 0, BW1_BYTES);
    budget_begin();
    assert(picco_fmt_png_file_bw1(DIR "/png_good.png", bw1) == ESP_OK);
    budget_end("after drop-caches retry");
    preload_retained();

    /* Poison fixtures: corrupt/truncated mid-decode must error
     * (caller shows placeholder), never crash, and the next
     * good page still renders. */
    truncate_file(DIR "/png_noise.png", DIR "/png_trunc.png",
                  file_size(DIR "/png_noise.png") / 2);
    corrupt_byte(DIR "/png_noise.png", DIR "/png_corrupt.png", 4096);
    truncate_file(DIR "/jpg_maxdim.jpg", DIR "/jpg_trunc.jpg",
                  file_size(DIR "/jpg_maxdim.jpg") / 2);
    /* Corrupt a scan byte well past the headers. */
    corrupt_byte(DIR "/jpg_maxdim.jpg", DIR "/jpg_corrupt.jpg",
                 file_size(DIR "/jpg_maxdim.jpg") / 2);
    struct { const char *path; bool png; } poison[] = {
        {DIR "/png_trunc.png", true},
        {DIR "/png_corrupt.png", true},
        {DIR "/jpg_trunc.jpg", false},
    };
    for (size_t i = 0; i < sizeof(poison) / sizeof(poison[0]); i++) {
        budget_begin();
        esp_err_t e = poison[i].png ? picco_fmt_png_file_bw1(poison[i].path, bw1)
                                    : picco_fmt_jpeg_file_bw1(poison[i].path, bw1);
        budget_end(poison[i].path);
        assert(e != ESP_OK); /* placeholder, not a crash */
        memset(bw1, 0, BW1_BYTES);
        budget_begin();
        assert(picco_fmt_png_file_bw1(DIR "/png_good.png", bw1) == ESP_OK);
        budget_end("next good page");
        assert(ink(bw1) > 0);
    }
    /* A single flipped entropy byte may still decode (JPEG has
     * no checksum): the bar is never-crash + next page works. */
    budget_begin();
    (void)picco_fmt_jpeg_file_bw1(DIR "/jpg_corrupt.jpg", bw1);
    budget_end(DIR "/jpg_corrupt.jpg");
    memset(bw1, 0, BW1_BYTES);
    budget_begin();
    assert(picco_fmt_jpeg_file_bw1(DIR "/jpg_good.jpg", bw1) == ESP_OK);
    budget_end("next good jpeg");

    /* Fifty flips under cap, caches at caps: live returns to
     * baseline every flip (budget_end asserts), peak stable. */
    size_t first_peak = 0, last_peak = 0;
    for (int i = 0; i < 50; i++) {
        bool png = i & 1;
        memset(bw1, 0, BW1_BYTES);
        budget_begin();
        esp_err_t e = png ? picco_fmt_png_file_bw1(DIR "/png_noise.png", bw1)
                          : picco_fmt_jpeg_file_bw1(DIR "/jpg_maxdim.jpg", bw1);
        size_t t = budget_end(png ? "flip png" : "flip jpg");
        assert(e == ESP_OK);
        if (i < 2) first_peak = t > first_peak ? t : first_peak;
        if (i >= 48) last_peak = t > last_peak ? t : last_peak;
    }
    printf("  fifty-flip peak first %zu last %zu\n", first_peak, last_peak);
    assert(last_peak <= first_peak + 4096); /* no leak/fragmentation growth */

    drop_retained();
    free(bw1);
    (void)p;
    printf("render budget ok\n");
    return 0;
}
