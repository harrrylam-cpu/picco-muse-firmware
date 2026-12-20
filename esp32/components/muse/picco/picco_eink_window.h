/* Pure refresh-window math for the Picco e-ink board layer, host-tested.
 * The panel is a 1-bpp framebuffer: row_bytes across, rows down. */
#ifndef PICCO_EINK_WINDOW_H
#define PICCO_EINK_WINDOW_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int x, y, w, h;      /* byte-aligned window (x/w in pixels, x % 8 == 0) */
    bool changed;        /* any byte differs */
    bool full;           /* window covers (nearly) the whole panel */
    int changed_bytes;   /* bytes that actually differ */
} picco_eink_window_t;

/* Bounding box of the differing bytes. A change covering over 3/4 of the
 * panel is reported full: a windowed update that big saves nothing.
 * shown == NULL (no baseline) is a full change. */
static inline picco_eink_window_t picco_eink_compute_window(const uint8_t *shown,
                                                            const uint8_t *next,
                                                            int row_bytes, int rows)
{
    /* Saturate instead of overflowing int on absurd geometry: the
     * caller only needs "full" back, never a wrapped negative size
     * handed to the panel driver. */
    int64_t full_w = row_bytes > 0 ? (int64_t)row_bytes * 8 : 0;
    int64_t full_bytes = (row_bytes > 0 && rows > 0)
                             ? (int64_t)row_bytes * rows : 0;
    picco_eink_window_t full = {0, 0,
                                full_w > INT32_MAX ? INT32_MAX : (int)full_w,
                                rows > 0 ? rows : 0, true, true,
                                full_bytes > INT32_MAX ? INT32_MAX
                                                       : (int)full_bytes};
    if (!shown || !next || row_bytes <= 0 || rows <= 0) return full;
    int left = row_bytes, right = -1, top = rows, bottom = -1, changed = 0;
    for (int y = 0; y < rows; ++y) {
        const uint8_t *srow = shown + (size_t)y * (size_t)row_bytes;
        const uint8_t *nrow = next + (size_t)y * (size_t)row_bytes;
        for (int x = 0; x < row_bytes; ++x) {
            if (srow[x] == nrow[x]) continue;
            ++changed;
            if (x < left) left = x;
            if (x > right) right = x;
            if (y < top) top = y;
            if (y > bottom) bottom = y;
        }
    }
    if (right < 0) {
        picco_eink_window_t none = {0, 0, 0, 0, false, false, 0};
        return none;
    }
    int64_t win_x = (int64_t)left * 8;
    int64_t win_w = (int64_t)(right - left + 1) * 8;
    picco_eink_window_t w = {win_x > INT32_MAX ? INT32_MAX : (int)win_x,
                             top,
                             win_w > INT32_MAX ? INT32_MAX : (int)win_w,
                             bottom - top + 1, true, false, changed};
    if ((int64_t)w.w * w.h * 4 > (int64_t)full.w * full.h * 3) {
        full.changed_bytes = changed;
        return full;
    }
    return w;
}

/* How much of the periodic full-clean budget one fast refresh burns, in
 * full screens. The differential waveform only drives pixels that change,
 * so the changed-byte fraction is the honest measure -- the bounding box
 * made a pet blink (small change, big box) burn a fifth of a page and
 * forced a full flash about once a minute on Home. The x6 factor keeps
 * text page turns (roughly 1/8 of bytes change) near one page each, so
 * "clean every 10 pages" still means about 10 page turns. The floor keeps
 * even a one-digit clock update counting a little. */
static inline float picco_eink_clean_frac(picco_eink_window_t win, int row_bytes, int rows)
{
    if (!win.changed || win.changed_bytes <= 0 ||
        row_bytes <= 0 || rows <= 0) return 0.0f;
    float frac = (float)win.changed_bytes / (float)((int64_t)row_bytes * rows) * 6.0f;
    if (frac < 0.01f) frac = 0.01f;
    if (frac > 1.0f) frac = 1.0f;
    return frac;
}

#ifdef __cplusplus
}
#endif
#endif
