/* Host tests: QOL batch logic.
 * cc -Wall -Wextra -Werror test_picco_qol.c ../picco_qol.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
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
    assert(!picco_qol_wifi_known("H Wifi", saved, -1));
    assert(!picco_qol_wifi_known(NULL, saved, 2));
    const char *with_null[] = {NULL, "", "H Wifi"};
    assert(picco_qol_wifi_known("H Wifi", with_null, 3));

    char line[96];
    picco_qol_wifi_line(3, "H Wifi", "", -64, line, sizeof(line));
    assert(strcmp(line, "H Wifi (-64 dBm)") == 0);
    picco_qol_wifi_line(3, "H Wifi", "", 0, line, sizeof(line));
    assert(strcmp(line, "H Wifi") == 0);
    picco_qol_wifi_line(3, "H Wifi", "", 5, line, sizeof(line));
    assert(strcmp(line, "H Wifi") == 0);   /* bogus positive RSSI omitted */
    picco_qol_wifi_line(3, "H Wifi", "", -999, line, sizeof(line));
    assert(strcmp(line, "H Wifi") == 0);
    picco_qol_wifi_line(3, "", "", -64, line, sizeof(line));
    assert(strcmp(line, "Online") == 0);
    picco_qol_wifi_line(2, "H Wifi", "Joining...", 0, line, sizeof(line));
    assert(strcmp(line, "Joining H Wifi...") == 0);
    picco_qol_wifi_line(2, NULL, NULL, 0, line, sizeof(line));
    assert(strcmp(line, "Joining...") == 0);
    picco_qol_wifi_line(4, "H Wifi", "Can't join; retrying", 0, line, sizeof(line));
    assert(strcmp(line, "Couldn't join H Wifi (Can't join; retrying)") == 0);
    picco_qol_wifi_line(4, NULL, "", 0, line, sizeof(line));
    assert(strcmp(line, "Couldn't join Wi-Fi") == 0);
    picco_qol_wifi_line(0, "H Wifi", "", 0, line, sizeof(line));
    assert(strcmp(line, "Wi-Fi is off") == 0);
    picco_qol_wifi_line(1, "", "", 0, line, sizeof(line));
    assert(strcmp(line, "No saved networks") == 0);
    picco_qol_wifi_line(5, "H Wifi", "", 0, line, sizeof(line));
    assert(strcmp(line, "No saved network nearby") == 0);
    picco_qol_wifi_line(99, "H Wifi", "", 0, line, sizeof(line));
    assert(strcmp(line, "Offline") == 0);
    /* CJK SSID cut by a small buffer: never a split character. */
    char small[13];
    picco_qol_wifi_line(2, "\xe5\xae\xb6\xe5\xba\xadWiFi", "", 0, small, sizeof(small));
    assert(strcmp(small, "Joining \xe5\xae\xb6") == 0);
    picco_qol_wifi_line(3, "H Wifi", "", -64, NULL, 0);   /* no crash */
    picco_qol_wifi_line(3, "H Wifi", "", -64, line, 1);
    assert(line[0] == '\0');

    assert(picco_qol_wifi_hint(2) == 0);   /* joining: wait */
    assert(picco_qol_wifi_hint(3) == 0);   /* connected */
    assert(picco_qol_wifi_hint(4) == 2);   /* failed */
    assert(picco_qol_wifi_hint(0) == 1);
    assert(picco_qol_wifi_hint(5) == 1);

    assert(!picco_qol_upload_idle(1000000, 1000000 + 599000000LL, 600000000LL));
    assert(picco_qol_upload_idle(1000000, 1000000 + 600000000LL, 600000000LL));
    assert(!picco_qol_upload_idle(2000000, 1000000, 600000000LL));  /* clock back */
    assert(!picco_qol_upload_idle(0, 999999999LL, 600000000LL));

    bool dirs[] = {true, false, true, true, false, true, true};
    int out[3];
    assert(picco_qol_prefetch_next(0, dirs, 7, 3, out) == 3);
    assert(out[0] == 2 && out[1] == 3 && out[2] == 5);
    assert(picco_qol_prefetch_next(5, dirs, 7, 3, out) == 1 && out[0] == 6);
    assert(picco_qol_prefetch_next(6, dirs, 7, 3, out) == 0);
    assert(picco_qol_prefetch_next(-1, dirs, 7, 3, out) == 0);

    assert(picco_qol_turn_fold(0) > 0 && picco_qol_turn_fold(2) > 0);
    assert(picco_qol_turn_fold(3) == 0 && picco_qol_turn_fold(-1) == 0);

    assert(!picco_qol_resume_page(24));      /* Tetris: wake Home */
    assert(!picco_qol_resume_page(16));      /* mini-app: wake Home */
    assert(!picco_qol_resume_page(0));       /* Home */
    assert(!picco_qol_resume_page(30));      /* BT Remote: no silent BLE */
    assert(!picco_qol_resume_page(38));      /* Glasses: no silent BLE */
    assert(picco_qol_resume_page(39));       /* Reddit resumes */
    assert(picco_qol_resume_page(2));        /* reader resumes */
    assert(picco_qol_resume_page(3));        /* manga resumes */
    assert(!picco_qol_resume_page(33));      /* Drawing: wake Home */
    assert(!picco_qol_resume_page(41));      /* Play hub: wake Home */
    assert(!picco_qol_resume_page(42));      /* Photos/Drawing: wake Home */
    assert(!picco_qol_resume_page(43));      /* Journal hub: wake Home */
    assert(picco_qol_resume_page(4));        /* Dash News wakes */
    assert(!picco_qol_resume_page(11));      /* Settings: wake Home */
    assert(!picco_qol_resume_page(22));      /* retired page: wake Home */
    assert(!picco_qol_resume_page(5));       /* retired page: wake Home */
    assert(!picco_qol_resume_page(8));       /* Keyboard never */
    assert(!picco_qol_resume_page(12));      /* Sleep never */
    assert(!picco_qol_resume_page(9));       /* Boot */
    assert(!picco_qol_resume_page(99));
    /* Zoom drag owns only the page area: Back/Home corners and
     * the dock footer stay tappable while zoomed. */
    assert(!picco_qol_manga_zoom_drag_at(48, 30, 480, 800, false));
    assert(!picco_qol_manga_zoom_drag_at(432, 30, 480, 800, false));
    assert(!picco_qol_manga_zoom_drag_at(240, 59, 480, 800, false));
    assert(picco_qol_manga_zoom_drag_at(240, 60, 480, 800, false));
    assert(picco_qol_manga_zoom_drag_at(240, 745, 480, 800, false));
    assert(!picco_qol_manga_zoom_drag_at(240, 746, 480, 800, false));
    assert(picco_qol_manga_zoom_drag_at(240, 691, 480, 800, true));
    assert(!picco_qol_manga_zoom_drag_at(240, 692, 480, 800, true));
    puts("qol ok");
    return 0;
}
