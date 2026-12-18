/*
 * BOOX Picco — night schedule, Pomodoro, highlights and sync ETA:
 * pure logic only (no drawing, NVS, timers or files), so it
 * host-tests as-is (tests/test_picco_ui_layout.py compiles it).
 * The hub pages in picco_ui.cpp own rendering and persistence;
 * picco_sync.c owns the network.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ─── Night schedule: quiet hours, wrapping past midnight ──────────
 * Minutes since local midnight. start == end (or disabled) is never
 * active, so a half-set schedule can't dim the device all day. */
bool picco_night_active(bool enabled, int start_min, int end_min,
                        int now_min);
/* Dimmed frontlight level inside quiet hours: never above the saved
 * level, never fully dark while Harry is reading. */
int picco_night_brightness(int saved_pct);

/* ─── Pomodoro: 25 min focus / 5 min break with dash ─────────────── */
enum {
    PICCO_POMO_IDLE = 0,
    PICCO_POMO_FOCUS = 1,
    PICCO_POMO_BREAK = 2,
    PICCO_POMO_FOCUS_S = 25 * 60,
    PICCO_POMO_BREAK_S = 5 * 60,
    PICCO_POMO_LONG_BREAK_S = 15 * 60,   /* after every 4th focus */
};

typedef struct {
    int phase;          /* PICCO_POMO_* */
    int remaining_s;    /* seconds left in this phase */
    int cycles;         /* focus sessions finished (this sitting) */
    bool running;
} picco_pomo_t;

void picco_pomo_init(picco_pomo_t *p);
/* Start from idle, or pause/resume. Returns true if now running. */
bool picco_pomo_toggle(picco_pomo_t *p);
void picco_pomo_reset(picco_pomo_t *p);
/* Advance by elapsed seconds (only while running). Returns 0, or
 * 1 = focus finished (break starts), 2 = break finished (next focus
 * starts). Leftover seconds carry into the next phase; at most one
 * transition per call, so a long sleep can't skip a whole cycle. */
int picco_pomo_tick(picco_pomo_t *p, int elapsed_s);
/* XP for a finished focus session (Dash World). */
int picco_pomo_xp(int cycles_done);

/* ─── Highlights: clean page text into one quotable line ────────────
 * Collapses whitespace/newlines, drops the reader's \x01IMG picture
 * markers, trims. Writes at most cap-1 chars, NUL-terminated,
 * ending on a word boundary with "..." when truncated.
 * Returns chars written (0 = nothing quotable). */
size_t picco_highlight_clean(const char *in, char *out, size_t cap);
/* One highlights.txt record: "Book title | 42% | the quote".
 * pct < 0 omits the position. Returns chars written, 0 on bad input. */
size_t picco_highlight_format(const char *book, int pct,
                              const char *quote, char *out, size_t cap);

/* ─── Sync progress: rate + ETA from items done ─────────────────────
 * Returns ETA seconds, or -1 when it can't know yet (nothing done,
 * no time elapsed). *rate_x10 (when non-NULL) gets items/sec x10. */
int picco_sync_eta(int done, int total, int elapsed_s, int *rate_x10);
/* "12/700 - 2.3/s, about 5 min left" (or "...checking..." early).
 * Returns chars written. */
size_t picco_sync_progress_text(char *out, size_t cap, int done,
                                int total, int elapsed_s);

/* ─── Manga sync order: series -> volume -> chapter, earliest first ─
 * Harry: Ch.1 must land before Ch.100. Key from a manifest path
 * ("manga/Gantz/Vol.01 Ch.0001/003.jpg", "manga/Series/Ch.10.cbz").
 * Unknown vol/chapter sort after known ones within a series;
 * specials/extras last. Returns false for non-manga paths. */
typedef struct {
    char series[64];
    int vol_x100;    /* -1 unknown */
    int chap_x100;   /* -1 unknown */
    int special;     /* 1 = extra/omake/special/bonus */
} picco_manga_order_t;
bool picco_manga_order_key(const char *path, picco_manga_order_t *out);
/* <0 a first, >0 b first, 0 tie (caller falls back to path). */
int picco_manga_order_cmp(const picco_manga_order_t *a,
                          const picco_manga_order_t *b);

/* ─── Version names: date-time primary, hash small ──────────────────
 * Harry's format: "2026-12-18-951" (YYYY-MM-DD-HMM, his local MST),
 * stamped by CI as PROJECT_VER "2026-12-18-951+<sha7>". Split for
 * display: name = date-time, hash = sha7 (small, for support).
 * Old "0.0.0-dev.<sha7>" and tag "1.2.0" versions split sanely too. */
void picco_version_label(const char *version, char *name, size_t name_cap,
                         char *hash, size_t hash_cap);

#ifdef __cplusplus
}
#endif
