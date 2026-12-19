/* Touch/buttons pure logic, host-tested (tests/test_picco_input.c):
 * Parade TMA525C report parsing, the side-button pending-press
 * decision, and slide-switch debounce. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ─── TMA525C touch reports ──────────────────────────────────────────
 * Report: 2-byte length, ID 0x01 at byte 2, record count in byte 5
 * bits 0-4, 10-byte records from byte 7 (rec[1] bits 5-6 = event,
 * 3 = lift-off; rec[2..3] = X, rec[4..5] = Y). Stock orientation:
 * x = 480 - X, y = 800 - Y, clamped onto the panel. */
#define PICCO_TMA_MAX_REPORT (7 + 31 * 10)   /* count is 5 bits */

typedef enum {
    PICCO_TMA_NONE = 0,   /* not a touch report / malformed: keep state */
    PICCO_TMA_LIVE,       /* a finger is down at (x, y) */
    PICCO_TMA_LIFT,       /* every record is a lift-off (or none) */
} picco_tma_result_t;

static inline int16_t picco_tma_clamp_axis(uint16_t raw, int screen)
{
    int v = screen - (int)raw;
    if (v < 0) v = 0;
    if (v >= screen) v = screen - 1;
    return (int16_t)v;
}

static inline picco_tma_result_t picco_tma_parse(const uint8_t *buf, size_t len,
                                                 int screen_w, int screen_h,
                                                 int16_t *x, int16_t *y)
{
    if (!buf || len < 7 || buf[2] != 0x01) return PICCO_TMA_NONE;
    unsigned count = buf[5] & 0x1F;
    bool examined = false;
    for (unsigned i = 0; i < count; ++i) {
        size_t off = 7 + (size_t)i * 10;
        if (off + 10 > len) {
            /* Truncated before any whole record: a short read mid-touch
             * must not fake a lift. After a whole lift record, LIFT. */
            return examined ? PICCO_TMA_LIFT : PICCO_TMA_NONE;
        }
        examined = true;
        const uint8_t *rec = &buf[off];
        if (((rec[1] >> 5) & 0x03) == 3) continue;   /* lift-off record */
        uint16_t rx = (uint16_t)rec[2] | ((uint16_t)rec[3] << 8);
        uint16_t ry = (uint16_t)rec[4] | ((uint16_t)rec[5] << 8);
        if (x) *x = picco_tma_clamp_axis(rx, screen_w);
        if (y) *y = picco_tma_clamp_axis(ry, screen_h);
        return PICCO_TMA_LIVE;
    }
    return PICCO_TMA_LIFT;
}

/* Bytes still to drain after reading cap of a len-byte report, so the
 * next header read starts on a report boundary. Bounded: a garbage
 * length must not pin the touch task draining kilobytes over I2C. */
static inline size_t picco_tma_drain_bytes(size_t len, size_t cap)
{
    if (len <= cap) return 0;
    size_t left = len - cap;
    return left > 512 ? 512 : left;
}

/* ─── Side-button pending press ──────────────────────────────────────
 * A short press waits 450 ms so a double-press can become Search.
 * It may only fire on the page it was pressed on: a touch in between
 * (Back, a tile, sleep) must not let it turn the new page. */
static inline bool picco_pending_key_fires(int pending_key, int pending_page,
                                           int page, bool overlay,
                                           int64_t elapsed_us)
{
    return pending_key != 0 && pending_page == page && !overlay &&
           elapsed_us >= 450000;
}

static inline bool picco_pending_key_stale(int pending_key, int pending_page,
                                           int page, bool overlay)
{
    return pending_key != 0 && (pending_page != page || overlay);
}

/* ─── Slide-switch debounce ──────────────────────────────────────────
 * The light switch bounces like any contact; acting on the first
 * sample flickered the frontlight and saved UI state per bounce.
 * Accept a change only after it holds for the settle window. */
typedef struct {
    bool accepted;
    bool candidate;
    int64_t candidate_since_us;
    bool primed;
} picco_slide_debounce_t;

/* Feed the raw level; returns true once when a settled change lands
 * (the caller then applies *accepted). */
static inline bool picco_slide_debounce_feed(picco_slide_debounce_t *d,
                                             bool raw, int64_t now_us)
{
    if (!d) return false;
    if (!d->primed) {
        d->primed = true;
        d->accepted = raw;
        d->candidate = raw;
        d->candidate_since_us = now_us;
        return false;
    }
    if (raw == d->accepted) {
        d->candidate = raw;
        d->candidate_since_us = now_us;
        return false;
    }
    if (raw != d->candidate) {
        d->candidate = raw;
        d->candidate_since_us = now_us;
        return false;
    }
    if (now_us - d->candidate_since_us >= 120000) {
        d->accepted = raw;
        return true;
    }
    return false;
}
