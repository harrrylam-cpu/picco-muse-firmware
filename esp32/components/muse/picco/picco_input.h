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
    if (screen < 1) return 0;
    int v = screen - (int)raw;
    if (v < 0) v = 0;
    if (v >= screen) v = screen - 1;
    if (v > 32767) v = 32767;   /* int16 result must not wrap */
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

/* Stop draining touch reports at a lift that ended a gesture when
 * more reports are already queued: draining on into the next press
 * merged two quick taps (or a release+re-press between polls) into
 * one held press, so the second tap fired as a long-press/swipe
 * from the first tap's point. The queued reports are read on the
 * next poll, after the UI has seen the release edge. A lift that
 * ends nothing (already released, no live report this drain) does
 * not stop the drain: the press behind it is a fresh gesture the
 * UI is already idle for. */
static inline bool picco_tma_drain_stop(bool gesture_ended,
                                        bool more_pending)
{
    return gesture_ended && more_pending;
}

/* ─── Gesture classification ─────────────────────────────────────────
 * Release displacement decides tap vs swipe. A diagonal release
 * past the threshold on both axes is a swipe, never a tap: the
 * strict > comparisons in the caller let dx == dy == 80 fall
 * through both swipe branches and tap whatever was under the
 * touch-down point. */
typedef enum {
    PICCO_GESTURE_TAP = 0,
    PICCO_GESTURE_SWIPE_V,
    PICCO_GESTURE_SWIPE_H,
    PICCO_GESTURE_SWIPE_DIAG,   /* past threshold both axes, no winner */
} picco_gesture_t;

static inline picco_gesture_t picco_gesture_classify(int dx, int dy,
                                                     int swipe_px)
{
    if (swipe_px < 1) swipe_px = 1;
    int64_t adx = dx < 0 ? -(int64_t)dx : dx;
    int64_t ady = dy < 0 ? -(int64_t)dy : dy;
    if (adx < swipe_px && ady < swipe_px) return PICCO_GESTURE_TAP;
    if (ady > adx) return PICCO_GESTURE_SWIPE_V;
    if (adx > ady) return PICCO_GESTURE_SWIPE_H;
    return PICCO_GESTURE_SWIPE_DIAG;
}

/* ─── Side-button pending press ──────────────────────────────────────
 * A short press waits 450 ms so a double-press can become Search.
 * It may only fire on the page it was pressed on: a touch in between
 * (Back, a tile, sleep) must not let it turn the new page. It also
 * expires: the tick that fires it is gated off in some states
 * (device Settings), and a press left pending there used to fire
 * minutes later on return. Two seconds is generous for a busy UI. */
#define PICCO_PENDING_KEY_MAX_US 2000000
static inline bool picco_pending_key_fires(int pending_key, int pending_page,
                                           int page, bool overlay,
                                           int64_t elapsed_us)
{
    return pending_key != 0 && pending_page == page && !overlay &&
           elapsed_us >= 450000 && elapsed_us <= PICCO_PENDING_KEY_MAX_US;
}

static inline bool picco_pending_key_stale(int pending_key, int pending_page,
                                           int page, bool overlay,
                                           int64_t elapsed_us)
{
    return pending_key != 0 &&
           (pending_page != page || overlay ||
            elapsed_us > PICCO_PENDING_KEY_MAX_US);
}

/* A following key flushes the waiting press ahead of itself, but
 * only while that press is still live: the flush path used to skip
 * the expiry, so a press queued behind a busy UI fired minutes
 * later ahead of Select and opened the wrong row. Page identity
 * alone is not enough either — a touch into a folder/book on the
 * same page type keeps the enum — so the caller also drops the
 * pending press on any touch-down in between. */
static inline bool picco_pending_key_flushable(int pending_key,
                                               int pending_page, int page,
                                               bool overlay,
                                               int64_t elapsed_us)
{
    return pending_key != 0 &&
           !picco_pending_key_stale(pending_key, pending_page, page,
                                    overlay, elapsed_us);
}

/* Double-press is judged on the physical release times carried in
 * the key queue, never on when a busy UI task drains it: two single
 * presses 600 ms apart queued behind a refresh used to drain
 * back-to-back and become a false double-press. */
static inline bool picco_key_double_press(int pending_key, int key,
                                          int64_t pending_at_us,
                                          int64_t at_us)
{
    return pending_key != 0 && pending_key == key &&
           at_us >= pending_at_us && at_us - pending_at_us < 450000;
}

/* Drag ownership is latched at touch-down. Re-asking "does the hub
 * want drag?" on every move/release let a page change mid-gesture
 * steal the release (a tap became a pan) or orphan the drag state
 * (the next stroke joined the last one). */
typedef enum {
    PICCO_DRAG_NONE = 0,
    PICCO_DRAG_START,
    PICCO_DRAG_MOVE,
    PICCO_DRAG_RELEASE,
    PICCO_DRAG_CANCEL,   /* navigation changed under the finger */
} picco_drag_action_t;

typedef struct {
    bool down;
    bool owned;
} picco_drag_owner_t;

static inline picco_drag_action_t picco_drag_owner_feed(
    picco_drag_owner_t *o, bool down, bool move, bool wants_drag,
    bool epoch_ok)
{
    if (!o) return PICCO_DRAG_NONE;
    if (!epoch_ok) {
        bool was_owned = o->owned;
        /* Swallow the rest of this gesture: clearing down let the
         * same finger re-latch as a fresh drag on the next move. */
        o->down = down;
        o->owned = false;
        return was_owned ? PICCO_DRAG_CANCEL : PICCO_DRAG_NONE;
    }
    if (down && !o->down) {
        o->down = true;
        o->owned = wants_drag;
        return o->owned ? PICCO_DRAG_START : PICCO_DRAG_NONE;
    }
    if (down) {
        return (move && o->owned) ? PICCO_DRAG_MOVE : PICCO_DRAG_NONE;
    }
    if (!o->down) return PICCO_DRAG_NONE;   /* orphan release */
    bool was_owned = o->owned;
    o->down = false;
    o->owned = false;
    return was_owned ? PICCO_DRAG_RELEASE : PICCO_DRAG_NONE;
}

/* Board power-off fallback: the Hub normally deep-sleeps itself.
 * Force only after a grace period, never over a writer that became
 * busy after the first check, and give a pending sleep screen time
 * to finish (arm its timer) before forcing. USB drive mode refuses
 * at the cap instead of vanishing the card. */
typedef enum {
    PICCO_POWER_OFF_WAIT = 0,
    PICCO_POWER_OFF_FORCE,
    PICCO_POWER_OFF_REFUSE,
} picco_power_off_action_t;

static inline picco_power_off_action_t picco_power_off_fallback(
    int64_t waited_ms, int64_t unblocked_ms, bool blocked,
    bool sleep_pending, bool usb_drive)
{
    const int64_t cap_ms = 65LL * 60 * 1000;
    if (waited_ms >= cap_ms)
        return usb_drive ? PICCO_POWER_OFF_REFUSE : PICCO_POWER_OFF_FORCE;
    if (waited_ms < 5000 || blocked || usb_drive)
        return PICCO_POWER_OFF_WAIT;
    if (sleep_pending && unblocked_ms < 10000)
        return PICCO_POWER_OFF_WAIT;
    return PICCO_POWER_OFF_FORCE;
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
    /* A backwards timestamp (clock source swapped across sleep)
     * restarts the settle window instead of parking the candidate
     * until the clock catches up with its own future. */
    if (now_us < d->candidate_since_us) {
        d->candidate_since_us = now_us;
        return false;
    }
    if (now_us - d->candidate_since_us >= 120000) {
        d->accepted = raw;
        return true;
    }
    return false;
}
