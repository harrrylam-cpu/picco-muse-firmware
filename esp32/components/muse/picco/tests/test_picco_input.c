/* Host tests: touch/buttons helpers.
 * cc -Wall -Wextra -Werror test_picco_input.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_input.h"

static void put_rec(uint8_t *buf, int i, int event, uint16_t x, uint16_t y)
{
    uint8_t *rec = &buf[7 + i * 10];
    memset(rec, 0, 10);
    rec[1] = (uint8_t)(event << 5);
    rec[2] = (uint8_t)(x & 0xFF);
    rec[3] = (uint8_t)(x >> 8);
    rec[4] = (uint8_t)(y & 0xFF);
    rec[5] = (uint8_t)(y >> 8);
}

int main(void)
{
    uint8_t buf[PICCO_TMA_MAX_REPORT];
    int16_t x = -1, y = -1;

    /* Live record, stock inversion: raw (80, 200) -> (400, 600). */
    memset(buf, 0, sizeof(buf));
    buf[2] = 0x01;
    buf[5] = 1;
    put_rec(buf, 0, 0, 80, 200);
    assert(picco_tma_parse(buf, 17, 480, 800, &x, &y) == PICCO_TMA_LIVE);
    assert(x == 400 && y == 600);

    /* Edges clamp onto the panel, never wrap to the far side. */
    put_rec(buf, 0, 0, 0, 0);
    assert(picco_tma_parse(buf, 17, 480, 800, &x, &y) == PICCO_TMA_LIVE);
    assert(x == 479 && y == 799);
    put_rec(buf, 0, 0, 480, 800);
    assert(picco_tma_parse(buf, 17, 480, 800, &x, &y) == PICCO_TMA_LIVE);
    assert(x == 0 && y == 0);
    put_rec(buf, 0, 0, 4000, 60000);
    assert(picco_tma_parse(buf, 17, 480, 800, &x, &y) == PICCO_TMA_LIVE);
    assert(x == 0 && y == 0);

    /* Lift-only and empty reports are the finger leaving. */
    put_rec(buf, 0, 3, 80, 200);
    assert(picco_tma_parse(buf, 17, 480, 800, &x, &y) == PICCO_TMA_LIFT);
    buf[5] = 0;
    assert(picco_tma_parse(buf, 7, 480, 800, &x, &y) == PICCO_TMA_LIFT);

    /* A lift record ahead of a live one (second finger) still reads live. */
    buf[5] = 2;
    put_rec(buf, 0, 3, 10, 10);
    put_rec(buf, 1, 1, 240, 400);
    assert(picco_tma_parse(buf, 27, 480, 800, &x, &y) == PICCO_TMA_LIVE);
    assert(x == 240 && y == 400);

    /* Non-touch / short / NULL reports keep state, never fake a lift. */
    buf[2] = 0x02;
    assert(picco_tma_parse(buf, 27, 480, 800, &x, &y) == PICCO_TMA_NONE);
    buf[2] = 0x01;
    assert(picco_tma_parse(buf, 6, 480, 800, &x, &y) == PICCO_TMA_NONE);
    assert(picco_tma_parse(NULL, 27, 480, 800, &x, &y) == PICCO_TMA_NONE);
    assert(picco_tma_parse(buf, 27, 480, 800, NULL, NULL) == PICCO_TMA_LIVE);

    /* Count claims more records than the report carries: the whole
     * records still parse, the truncated tail is ignored. */
    buf[5] = 31;
    put_rec(buf, 0, 3, 10, 10);
    assert(picco_tma_parse(buf, 20, 480, 800, &x, &y) == PICCO_TMA_LIFT);

    /* Truncated before any whole record: keep state, never fake lift. */
    buf[5] = 1;
    assert(picco_tma_parse(buf, 10, 480, 800, &x, &y) == PICCO_TMA_NONE);
    assert(picco_tma_parse(buf, 16, 480, 800, &x, &y) == PICCO_TMA_NONE);

    /* Oversize drain is exact, then bounded against garbage lengths. */
    assert(picco_tma_drain_bytes(100, 128) == 0);
    assert(picco_tma_drain_bytes(128, 128) == 0);
    assert(picco_tma_drain_bytes(317, 128) == 189);
    assert(picco_tma_drain_bytes(65535, 128) == 512);

    /* Drain stops at a gesture-ending lift with more queued, so
     * two quick taps never merge into one held press. */
    assert(picco_tma_drain_stop(true, true));
    assert(!picco_tma_drain_stop(true, false));
    assert(!picco_tma_drain_stop(false, true));
    assert(!picco_tma_drain_stop(false, false));

    /* Gesture: diagonal past threshold both axes is never a tap. */
    assert(picco_gesture_classify(0, 0, 80) == PICCO_GESTURE_TAP);
    assert(picco_gesture_classify(79, -79, 80) == PICCO_GESTURE_TAP);
    assert(picco_gesture_classify(80, 80, 80) == PICCO_GESTURE_SWIPE_DIAG);
    assert(picco_gesture_classify(-120, 120, 80) == PICCO_GESTURE_SWIPE_DIAG);
    assert(picco_gesture_classify(10, -80, 80) == PICCO_GESTURE_SWIPE_V);
    assert(picco_gesture_classify(-80, 79, 80) == PICCO_GESTURE_SWIPE_H);
    assert(picco_gesture_classify(0, 0, 0) == PICCO_GESTURE_TAP);

    /* Pending side press: fires only on its own page, after 450 ms. */
    assert(!picco_pending_key_fires(0, 3, 3, false, 999999));
    assert(!picco_pending_key_fires(1, 3, 3, false, 449999));
    assert(picco_pending_key_fires(1, 3, 3, false, 450000));
    assert(!picco_pending_key_fires(1, 3, 4, false, 999999));
    assert(!picco_pending_key_fires(1, 3, 3, true, 999999));
    assert(picco_pending_key_stale(1, 3, 4, false, 0));
    assert(picco_pending_key_stale(1, 3, 3, true, 0));
    assert(!picco_pending_key_stale(1, 3, 3, false, 0));
    assert(!picco_pending_key_stale(0, 3, 4, true, 0));
    /* Expired pending press (tick gated off in Settings) never fires. */
    assert(picco_pending_key_fires(1, 3, 3, false, 2000000));
    assert(!picco_pending_key_fires(1, 3, 3, false, 2000001));
    assert(!picco_pending_key_fires(1, 3, 3, false, 60000000));
    assert(picco_pending_key_stale(1, 3, 3, false, 60000000));
    /* Flush ahead of a following key honours the same expiry/page:
     * an expired press must not fire ahead of Select minutes later. */
    assert(picco_pending_key_flushable(1, 3, 3, false, 0));
    assert(picco_pending_key_flushable(1, 3, 3, false, 2000000));
    assert(!picco_pending_key_flushable(1, 3, 3, false, 2000001));
    assert(!picco_pending_key_flushable(1, 3, 3, false, 60000000));
    assert(!picco_pending_key_flushable(1, 3, 4, false, 0));
    assert(!picco_pending_key_flushable(1, 3, 3, true, 0));
    assert(!picco_pending_key_flushable(0, 3, 3, false, 0));
    assert(picco_tma_clamp_axis(0, 0) == 0);
    assert(picco_tma_clamp_axis(0, -5) == 0);
    assert(picco_tma_clamp_axis(0, 40000) == 32767);

    /* Double-press uses physical times, not UI drain times. */
    assert(picco_key_double_press(1, 1, 1000000, 1449999));
    assert(!picco_key_double_press(1, 1, 1000000, 1450000));
    assert(!picco_key_double_press(1, 1, 1000000, 1600000));
    assert(!picco_key_double_press(1, 2, 1000000, 1100000));
    assert(!picco_key_double_press(0, 1, 1000000, 1100000));
    assert(!picco_key_double_press(1, 1, 1100000, 1000000));

    /* Drag ownership latches at touch-down, whatever the page does. */
    picco_drag_owner_t drag = {0};
    assert(picco_drag_owner_feed(&drag, true, false, false, true) ==
           PICCO_DRAG_NONE);
    assert(picco_drag_owner_feed(&drag, true, true, true, true) ==
           PICCO_DRAG_NONE);   /* became drag page mid-touch: no steal */
    assert(picco_drag_owner_feed(&drag, false, false, true, true) ==
           PICCO_DRAG_NONE);
    assert(picco_drag_owner_feed(&drag, true, false, true, true) ==
           PICCO_DRAG_START);
    assert(picco_drag_owner_feed(&drag, true, true, false, true) ==
           PICCO_DRAG_MOVE);   /* page changed: still the drag's move */
    assert(picco_drag_owner_feed(&drag, false, false, false, true) ==
           PICCO_DRAG_RELEASE);
    assert(picco_drag_owner_feed(&drag, false, false, true, true) ==
           PICCO_DRAG_NONE);   /* orphan release */
    assert(picco_drag_owner_feed(&drag, true, false, true, true) ==
           PICCO_DRAG_START);
    assert(picco_drag_owner_feed(&drag, true, true, true, false) ==
           PICCO_DRAG_CANCEL);   /* navigation under the finger */
    assert(picco_drag_owner_feed(&drag, true, true, true, true) ==
           PICCO_DRAG_NONE);   /* same finger must not re-latch */
    assert(picco_drag_owner_feed(&drag, false, false, true, true) ==
           PICCO_DRAG_NONE);
    assert(picco_drag_owner_feed(&drag, true, false, true, true) ==
           PICCO_DRAG_START);   /* next gesture is fresh */
    assert(picco_drag_owner_feed(NULL, true, false, true, true) ==
           PICCO_DRAG_NONE);

    /* Power-off fallback: grace, writers, pending sleep, USB, cap. */
    assert(picco_power_off_fallback(4999, 4999, false, false, false) ==
           PICCO_POWER_OFF_WAIT);
    assert(picco_power_off_fallback(5000, 0, false, false, false) ==
           PICCO_POWER_OFF_FORCE);
    assert(picco_power_off_fallback(60000, 0, true, true, false) ==
           PICCO_POWER_OFF_WAIT);
    assert(picco_power_off_fallback(60000, 9999, false, true, false) ==
           PICCO_POWER_OFF_WAIT);
    assert(picco_power_off_fallback(60000, 10000, false, true, false) ==
           PICCO_POWER_OFF_FORCE);
    assert(picco_power_off_fallback(60000, 60000, false, false, true) ==
           PICCO_POWER_OFF_WAIT);
    assert(picco_power_off_fallback(65LL * 60 * 1000, 0, true, true,
                                    false) == PICCO_POWER_OFF_FORCE);
    assert(picco_power_off_fallback(65LL * 60 * 1000, 0, true, true,
                                    true) == PICCO_POWER_OFF_REFUSE);

    /* Slide debounce: bounce never lands, a held change lands once. */
    picco_slide_debounce_t d = {0};
    assert(!picco_slide_debounce_feed(&d, true, 0));        /* prime */
    assert(d.accepted);
    assert(!picco_slide_debounce_feed(&d, false, 10000));   /* bounce off */
    assert(!picco_slide_debounce_feed(&d, true, 30000));    /* back on */
    assert(!picco_slide_debounce_feed(&d, false, 50000));   /* off again */
    assert(!picco_slide_debounce_feed(&d, false, 100000));  /* 50 ms held */
    assert(picco_slide_debounce_feed(&d, false, 170000));   /* settled */
    assert(!d.accepted);
    assert(!picco_slide_debounce_feed(&d, false, 300000));  /* no repeat */
    assert(!picco_slide_debounce_feed(NULL, true, 0));
    /* Backwards timestamp restarts the settle window, then lands. */
    assert(!picco_slide_debounce_feed(&d, true, 400000));
    assert(!picco_slide_debounce_feed(&d, true, 100000));   /* clock went back */
    assert(!picco_slide_debounce_feed(&d, true, 200000));   /* 100 ms held */
    assert(picco_slide_debounce_feed(&d, true, 220000));    /* settled */
    assert(d.accepted);

    printf("all input tests passed\n");
    return 0;
}
