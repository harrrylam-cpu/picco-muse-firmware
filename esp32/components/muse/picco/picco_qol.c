#include "picco_qol.h"
#include <stdio.h>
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
    if (!ssid || !ssid[0] || !saved || n <= 0) return false;
    for (int i = 0; i < n; i++)
        if (saved[i] && saved[i][0] && strcmp(ssid, saved[i]) == 0) return true;
    return false;
}

/* Copy src into out[cap], cutting only between UTF-8 characters.
 * Invalid bytes copy as-is (the renderer already tofu-guards); a
 * valid multi-byte character that doesn't fit whole is dropped. */
static void copy_utf8_fit(char *out, size_t cap, const char *src)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!src) return;
    size_t w = 0;
    while (*src) {
        unsigned char c = (unsigned char)*src;
        size_t clen = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2
                      : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
        /* A truncated/invalid sequence is one byte, not a character
         * to preserve: only honour clen when the continuations are
         * really there. */
        for (size_t k = 1; k < clen; k++) {
            if (((unsigned char)src[k] & 0xC0) != 0x80) { clen = 1; break; }
        }
        if (w + clen >= cap) break;
        memcpy(out + w, src, clen);
        w += clen;
        src += clen;
    }
    out[w] = '\0';
}

/* Drop a trailing incomplete UTF-8 sequence snprintf may have cut. */
static void trim_incomplete_utf8(char *s)
{
    size_t n = strlen(s);
    size_t i = n;
    while (i > 0 && ((unsigned char)s[i - 1] & 0xC0) == 0x80) i--;
    if (i == 0) return;   /* nothing but continuation bytes */
    unsigned char lead = (unsigned char)s[i - 1];
    size_t want = (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3
                  : (lead & 0xF8) == 0xF0 ? 4 : 1;
    if (want > 1 && n - (i - 1) < want) s[i - 1] = '\0';
}

void picco_qol_wifi_line(int state, const char *ssid, const char *detail,
                         int rssi, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    const char *name = ssid && ssid[0] ? ssid : NULL;
    char cut[40];
    switch (state) {
    case 0: snprintf(out, cap, "Wi-Fi is off"); goto done;
    case 1: snprintf(out, cap, "No saved networks"); goto done;
    case 5: snprintf(out, cap, "No saved network nearby"); goto done;
    case 2:
        if (!name) { snprintf(out, cap, "Joining..."); goto done; }
        copy_utf8_fit(cut, sizeof(cut), name);
        snprintf(out, cap, "Joining %s...", cut);
        goto done;
    case 4:
        copy_utf8_fit(cut, sizeof(cut), name ? name : "Wi-Fi");
        if (detail && detail[0] && strcmp(detail, "Joining...") != 0)
            snprintf(out, cap, "Couldn't join %s (%s)", cut, detail);
        else
            snprintf(out, cap, "Couldn't join %s", cut);
        goto done;
    case 3:
        if (!name) { snprintf(out, cap, "Online"); goto done; }
        copy_utf8_fit(cut, sizeof(cut), name);
        /* 0 is the unknown sentinel; a positive or absurd reading is a
         * driver glitch, not a signal strength worth printing. */
        if (rssi < 0 && rssi >= -100) snprintf(out, cap, "%s (%d dBm)", cut, rssi);
        else snprintf(out, cap, "%s", cut);
        goto done;
    default:
        snprintf(out, cap, "Offline");
        goto done;
    }
done:
    trim_incomplete_utf8(out);
}

int picco_qol_wifi_hint(int state)
{
    if (state == 2 || state == 3) return 0;   /* joining / connected */
    if (state == 4) return 2;                 /* failed */
    return 1;
}

bool picco_qol_upload_idle(int64_t last_activity_us, int64_t now_us,
                           int64_t limit_us)
{
    if (limit_us <= 0 || last_activity_us <= 0) return false;
    return now_us > last_activity_us && now_us - last_activity_us >= limit_us;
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
     * MAPS=37 REDDIT=39 DAILY=40 PLAY=41 PHOTOS=42 JOURNAL=43. Never boot/sleep/safe/keyboard/opening/pair/
     * btremote(30)/glasses(38): BLE must not silently re-advertise
     * after a crash. */
    switch (page) {
    /* Wake to last page (Harry): also Dash News chat(4), Catalog(5),
     * Sync(6), Light(7), Connect(10), Settings(11), Ask(17),
     * Updates(20), MangaDex(22). */
    case 1: case 2: case 3: case 4: case 5: case 6: case 7:
    case 10: case 11: case 14: case 16: case 17: case 19: case 20:
    case 22: case 23:
    case 24: case 25: case 26: case 27: case 28: case 29:
    case 31: case 32: case 33: case 34: case 35: case 36: case 37:
    case 39: case 40: case 41: case 42: case 43:
        return true;
    default:
        return false;
    }
}
