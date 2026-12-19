/* Host tests: QOL batch logic.
 * cc -Wall -Wextra -Werror test_picco_qol.c ../picco_qol.c */
#include <assert.h>
#include <stdio.h>
#include "../picco_qol.h"

int main(void)
{
    int cx, cy;
    picco_qol_zoom_centre(240, 400, 480, 800, &cx, &cy);
    assert(cx == 500 && cy == 500);
    picco_qol_zoom_centre(0, 0, 480, 800, &cx, &cy);
    assert(cx == 250 && cy == 250);          /* clamped inside page */
    picco_qol_zoom_centre(479, 799, 480, 800, &cx, &cy);
    assert(cx == 750 && cy == 750);
    picco_qol_zoom_centre(120, 600, 480, 800, &cx, &cy);
    assert(cx == 250 && cy == 750);
    cx = 500; cy = 500;
    picco_qol_zoom_pan(&cx, &cy, 96, -160, 480, 800);
    assert(cx == 400 && cy == 600);          /* content follows finger */
    picco_qol_zoom_pan(&cx, &cy, -10000, 10000, 480, 800);
    assert(cx == 750 && cy == 250);          /* clamped */

    assert(picco_qol_series_pct(0, 0, 0, 0) == -1);
    assert(picco_qol_series_pct(5, 10, 0, 0) == 50);
    assert(picco_qol_series_pct(10, 10, 0, 0) == 100);
    assert(picco_qol_series_pct(5, 10, 20, 40) == 55);
    assert(picco_qol_series_pct(99, 10, 0, 0) == 100);

    assert(!picco_qol_series_new(2000, 0));  /* never opened: no badge */
    assert(picco_qol_series_new(2000, 1000));
    assert(!picco_qol_series_new(1000, 2000));

    const char *saved[] = {"H Wifi", "Home5G"};
    assert(picco_qol_wifi_known("H Wifi", saved, 2));
    assert(!picco_qol_wifi_known("CoffeeShop", saved, 2));
    assert(!picco_qol_wifi_known("", saved, 2));
    assert(!picco_qol_wifi_known("H Wifi", saved, 0));

    bool dirs[] = {true, false, true, true, false, true, true};
    int out[3];
    assert(picco_qol_prefetch_next(0, dirs, 7, 3, out) == 3);
    assert(out[0] == 2 && out[1] == 3 && out[2] == 5);
    assert(picco_qol_prefetch_next(5, dirs, 7, 3, out) == 1 && out[0] == 6);
    assert(picco_qol_prefetch_next(6, dirs, 7, 3, out) == 0);
    assert(picco_qol_prefetch_next(-1, dirs, 7, 3, out) == 0);

    assert(picco_qol_turn_fold(0) > 0 && picco_qol_turn_fold(2) > 0);
    assert(picco_qol_turn_fold(3) == 0 && picco_qol_turn_fold(-1) == 0);

    assert(picco_qol_resume_page(24));       /* Tetris */
    assert(picco_qol_resume_page(16));       /* mini-app */
    assert(!picco_qol_resume_page(0));       /* Home */
    assert(!picco_qol_resume_page(30));      /* BT Remote: no silent BLE */
    assert(!picco_qol_resume_page(38));      /* Glasses: no silent BLE */
    assert(picco_qol_resume_page(39));       /* Reddit picker resumes */
    assert(!picco_qol_resume_page(9));       /* Boot */
    assert(!picco_qol_resume_page(99));
    puts("qol ok");
    return 0;
}
