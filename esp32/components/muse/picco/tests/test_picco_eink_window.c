#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_eink_window.h"

int main(void)
{
    /* 100x480 panel geometry: 100 bytes x 480 rows. */
    static uint8_t shown[100 * 480], next[100 * 480];
    memset(shown, 0xFF, sizeof(shown));
    memcpy(next, shown, sizeof(next));

    picco_eink_window_t w = picco_eink_compute_window(shown, next, 100, 480);
    assert(!w.changed && !w.full && w.changed_bytes == 0);
    assert(picco_eink_clean_frac(w, 100, 480) == 0.0f);

    /* No baseline / bad geometry: full. */
    w = picco_eink_compute_window(NULL, next, 100, 480);
    assert(w.changed && w.full && w.w == 800 && w.h == 480);
    w = picco_eink_compute_window(shown, next, 0, 480);
    assert(w.full);

    /* One byte at (col 10, row 20): 8x1 window, floor frac. */
    next[20 * 100 + 10] = 0x00;
    w = picco_eink_compute_window(shown, next, 100, 480);
    assert(w.changed && !w.full && w.x == 80 && w.y == 20 && w.w == 8 && w.h == 1);
    assert(w.changed_bytes == 1);
    assert(picco_eink_clean_frac(w, 100, 480) == 0.01f);

    /* Two small changes in opposite corners: huge box (full), but only
     * 2 changed bytes, so the clean budget barely moves. */
    next[479 * 100 + 99] = 0x00;
    w = picco_eink_compute_window(shown, next, 100, 480);
    assert(w.full && w.changed_bytes == 2);
    assert(picco_eink_clean_frac(w, 100, 480) == 0.01f);

    /* A text-like page: 1/8 of bytes change -> about 3/4 of a page. */
    memcpy(next, shown, sizeof(next));
    for (int i = 0; i < (int)sizeof(next); i += 8) next[i] = 0x00;
    w = picco_eink_compute_window(shown, next, 100, 480);
    float f = picco_eink_clean_frac(w, 100, 480);
    assert(f > 0.7f && f < 0.8f);

    /* Everything changes: capped at one full screen. */
    memset(next, 0x00, sizeof(next));
    w = picco_eink_compute_window(shown, next, 100, 480);
    assert(w.full && picco_eink_clean_frac(w, 100, 480) == 1.0f);

    /* Window edges: last byte only. */
    memcpy(next, shown, sizeof(next));
    next[sizeof(next) - 1] = 0x0F;
    w = picco_eink_compute_window(shown, next, 100, 480);
    assert(!w.full && w.x == 792 && w.y == 479 && w.w == 8 && w.h == 1);

    /* Absurd geometry saturates, never wraps negative; a window
     * claiming changed with no changed bytes burns no budget. */
    w = picco_eink_compute_window(NULL, NULL, 1000000000, 1000000000);
    assert(w.full && w.w > 0 && w.h > 0 && w.changed_bytes > 0);
    w = picco_eink_compute_window(shown, next, -5, -5);
    assert(w.full && w.w == 0 && w.h == 0);
    picco_eink_window_t bogus = {0, 0, 800, 480, true, true, -3};
    assert(picco_eink_clean_frac(bogus, 100, 480) == 0.0f);
    bogus.changed_bytes = 0;
    assert(picco_eink_clean_frac(bogus, 100, 480) == 0.0f);

    printf("all eink window tests passed\n");
    return 0;
}
