#include "picco_qol.h"
#include <string.h>

static int clamp_centre(int v) { return v < 250 ? 250 : v > 750 ? 750 : v; }

void picco_qol_zoom_centre(int x, int y, int w, int h, int *cx, int *cy)
{
    if (w <= 0) w = 480;
    if (h <= 0) h = 800;
    if (cx) *cx = clamp_centre(x * 1000 / w);
    if (cy) *cy = clamp_centre(y * 1000 / h);
}

void picco_qol_zoom_pan(int *cx, int *cy, int dx, int dy, int w, int h)
{
    if (w <= 0) w = 480;
    if (h <= 0) h = 800;
    /* At 2x, one screen px is half a page px: centre moves dx/2 in
     * page permille, opposite the finger so content follows it. */
    if (cx) *cx = clamp_centre(*cx - dx * 500 / w);
    if (cy) *cy = clamp_centre(*cy - dy * 500 / h);
}

int picco_qol_series_pct(int read, int total, int cur_page, int cur_pages)
{
    if (total <= 0) return -1;
    if (read < 0) read = 0;
    if (read > total) read = total;
    int pct = read * 100 / total;
    if (read < total && cur_pages > 0 && cur_page > 0) {
        int frac = cur_page * 100 / cur_pages;
        if (frac > 100) frac = 100;
        pct += frac / total;
    }
    return pct > 100 ? 100 : pct;
}

bool picco_qol_series_new(int64_t newest_mtime, int64_t seen_ts)
{
    return seen_ts > 0 && newest_mtime > seen_ts;
}

bool picco_qol_wifi_known(const char *ssid, const char *const *saved, int n)
{
    if (!ssid || !ssid[0] || !saved) return false;
    for (int i = 0; i < n; i++)
        if (saved[i] && strcmp(ssid, saved[i]) == 0) return true;
    return false;
}

int picco_qol_prefetch_next(int cur, const bool *is_dir, int count,
                            int want, int *out)
{
    if (!is_dir || !out || cur < 0 || want <= 0) return 0;
    int got = 0;
    for (int i = cur + 1; i < count && got < want; i++)
        if (is_dir[i]) out[got++] = i;
    return got;
}

int picco_qol_turn_fold(int frame)
{
    static const int fold[PICCO_QOL_TURN_FRAMES] = {90, 170, 60};
    return (frame >= 0 && frame < PICCO_QOL_TURN_FRAMES) ? fold[frame] : 0;
}

bool picco_qol_resume_page(int page)
{
    /* HubPage: LIST=1 TEXT=2 MANGA=3 APPS=14 APP=16 PET=19 COMICS=23
     * TETRIS=24 WORDS=25 CANTONESE=26 LOCK=27 STOCKS=28 STORY=29
     * SAYS=31 PUZZLE=32 DRAW=33 POMO=34 HIGHLIGHTS=35 STATS=36
     * MAPS=37 REDDIT=39. Never boot/sleep/safe/keyboard/opening/pair/
     * btremote(30)/glasses(38): BLE must not silently re-advertise
     * after a crash. */
    switch (page) {
    case 1: case 2: case 3: case 14: case 16: case 19: case 23:
    case 24: case 25: case 26: case 27: case 28: case 29:
    case 31: case 32: case 33: case 34: case 35: case 36: case 37:
    case 39:
        return true;
    default:
        return false;
    }
}
