/* Manga page strip render: decoded gray row strips -> 480x800
 * bw1 (Floyd-Steinberg), box-averaged to fit like fit_to_size.
 * Exists because the gray-page path needs 384K for the page plus
 * the whole JPEG plus its decode buffer, and at manga-open time
 * PSRAM free can be ~135K (Harry 2026-12-23, Gantz E: every page
 * ESP_ERR_NO_MEM). This path holds one MCU strip, one accumulator
 * row and the dither errors: tens of KB. Landscape spreads (the
 * fit path rotates them) and EXIF-rotated pages are refused so
 * the caller falls back to the gray path. */
#ifndef PICCO_MANGA_STRIP_H
#define PICCO_MANGA_STRIP_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef PICCO_STRIP_MALLOC
#define PICCO_STRIP_MALLOC(n) malloc(n)
#endif
#ifndef PICCO_STRIP_FREE
#define PICCO_STRIP_FREE(p) free(p)
#endif

typedef struct {
    uint8_t *bw1;          /* 60 x 800, set bit = ink */
    int sw, sh;            /* decoded (scaled) page size */
    int dw, dh, ox, oy;    /* fitted rect on the 480x800 screen */
    int dy;                /* next fitted row to emit */
    uint32_t *acc;         /* dw column sums for the current row */
    int acc_rows;          /* source rows summed into acc */
    int16_t *e0, *e1;      /* dither error rows, 482 each */
} picco_strip_t;

/* Landscape refusal shared by init and callers: callers must
 * check the SCALED dims they will pass — truncation can cross
 * the 1.2 threshold (1472x1227 passes, scaled 736x613 refuses)
 * and a refusal mapped to NO_MEM never falls back to gray. */
static inline bool picco_strip_refuses_landscape(int sw, int sh)
{
    return sw > 0 && sh > 0 && sw > sh * 12 / 10;
}

static inline bool picco_strip_init(picco_strip_t *s, uint8_t *bw1,
                                    int sw, int sh)
{
    memset(s, 0, sizeof(*s));
    if (!bw1 || sw <= 0 || sh <= 0) return false;
    if (picco_strip_refuses_landscape(sw, sh)) return false;
    s->bw1 = bw1;
    s->sw = sw;
    s->sh = sh;
    s->dw = 480;
    s->dh = sh * 480 / sw;
    if (s->dh > 800) {
        s->dh = 800;
        s->dw = sw * 800 / sh;
    }
    if (s->dw < 1) s->dw = 1;
    if (s->dh < 1) s->dh = 1;
    s->ox = (480 - s->dw) / 2;
    s->oy = (800 - s->dh) / 2;
    s->acc = (uint32_t *)PICCO_STRIP_MALLOC((size_t)s->dw * sizeof(uint32_t));
    s->e0 = (int16_t *)PICCO_STRIP_MALLOC(482 * sizeof(int16_t));
    s->e1 = (int16_t *)PICCO_STRIP_MALLOC(482 * sizeof(int16_t));
    if (!s->acc || !s->e0 || !s->e1) {
        PICCO_STRIP_FREE(s->acc);
        PICCO_STRIP_FREE(s->e0);
        PICCO_STRIP_FREE(s->e1);
        memset(s, 0, sizeof(*s));
        return false;
    }
    memset(s->acc, 0, (size_t)s->dw * sizeof(uint32_t));
    memset(s->e0, 0, 482 * sizeof(int16_t));
    memset(s->e1, 0, 482 * sizeof(int16_t));
    memset(bw1, 0, 60 * 800);
    return true;
}

static inline void picco_strip_free(picco_strip_t *s)
{
    PICCO_STRIP_FREE(s->acc);
    PICCO_STRIP_FREE(s->e0);
    PICCO_STRIP_FREE(s->e1);
    memset(s, 0, sizeof(*s));
}

static inline void picco_strip_emit(picco_strip_t *s)
{
    int y = s->oy + s->dy;
    memset(s->e1, 0, 482 * sizeof(int16_t));
    for (int dx = 0; dx < s->dw; ++dx) {
        int rx0 = dx * s->sw / s->dw, rx1 = (dx + 1) * s->sw / s->dw;
        if (rx1 <= rx0) rx1 = rx0 + 1;
        unsigned n = (unsigned)s->acc_rows * (unsigned)(rx1 - rx0);
        int x = s->ox + dx;
        int v = (int)(s->acc[dx] / (n ? n : 1)) + s->e0[x + 1];
        int out = v < 128 ? 0 : 255;
        if (!out) s->bw1[y * 60 + (x >> 3)] |= (uint8_t)(0x80 >> (x & 7));
        int q = v - out;
        s->e0[x + 2] += (int16_t)(q * 7 / 16);
        s->e1[x] += (int16_t)(q * 3 / 16);
        s->e1[x + 1] += (int16_t)(q * 5 / 16);
        s->e1[x + 2] += (int16_t)(q / 16);
    }
    int16_t *t = s->e0;
    s->e0 = s->e1;
    s->e1 = t;
    memset(s->acc, 0, (size_t)s->dw * sizeof(uint32_t));
    s->acc_rows = 0;
    s->dy++;
}

/* Feed `rows` decoded gray rows starting at source row `top`,
 * each `stride` bytes (stride >= sw). Rows must arrive in order. */
static inline void picco_strip_rows(picco_strip_t *s, const uint8_t *gray,
                                    int stride, int top, int rows)
{
    for (int r = 0; r < rows; ++r) {
        int sy = top + r;
        if (sy < 0 || sy >= s->sh) continue;
        const uint8_t *row = gray + (size_t)r * stride;
        /* One source row can serve several fitted rows (upscale)
         * or part of one (downscale): keep adding it until the
         * current fitted row's source range moves past it. */
        while (s->dy < s->dh) {
            int ry0 = s->dy * s->sh / s->dh;
            int ry1 = (s->dy + 1) * s->sh / s->dh;
            if (ry1 <= ry0) ry1 = ry0 + 1;
            if (sy < ry0) break;            /* row belongs to a later dy */
            for (int dx = 0; dx < s->dw; ++dx) {
                int rx0 = dx * s->sw / s->dw, rx1 = (dx + 1) * s->sw / s->dw;
                if (rx1 <= rx0) rx1 = rx0 + 1;
                unsigned sum = 0;
                for (int rx = rx0; rx < rx1 && rx < s->sw; ++rx)
                    sum += row[rx];
                s->acc[dx] += sum;
            }
            s->acc_rows++;
            if (sy + 1 < ry1) break;        /* fitted row needs more rows */
            picco_strip_emit(s);
            if (s->dy < s->dh) {
                int nry0 = s->dy * s->sh / s->dh;
                if (nry0 > sy) break;       /* next row starts later */
            }
        }
    }
}

static inline bool picco_strip_finish(picco_strip_t *s)
{
    return s->dy >= s->dh;
}

#endif
