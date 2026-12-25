/*
 * BOOX Picco — lock / sleep screen cards (Harry: dash in the
 * lockscreen, cards rotate every 15 s, scrollable, useful offline).
 *
 * Pure logic only: the quote/fortune tables, the moon phase, headline
 * extraction from the cached briefing, news-filename headlines and
 * rotation arithmetic. The UI (picco_ui.cpp) builds the card list from
 * cached/local data only — no network on the lock screen, ever — and
 * renders it. Cards whose data source has no cache yet (stocks, gas,
 * sports, tides, transit, weather) are simply not built; there are no
 * placeholder cards. Their fetchers are scoped in the slice report.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_LOCK_MAX_CARDS 18

typedef enum {
    PICCO_LOCK_HEADLINE = 0, /* cached briefing / news headline */
    PICCO_LOCK_QUOTE,        /* quote of the day (local table) */
    PICCO_LOCK_FORTUNE,      /* dash fortune (local table) */
    PICCO_LOCK_MOON,         /* moon phase, computed locally */
    PICCO_LOCK_STREAK,       /* reading streak + continue title */
    PICCO_LOCK_COMIC,        /* newest cached xkcd title */
    PICCO_LOCK_NOTE,         /* dash's note.txt / dream line */
    PICCO_LOCK_WEATHER,      /* cached Open-Meteo Vancouver (picco_apicards) */
    PICCO_LOCK_AIR,          /* cached Open-Meteo air quality */
    PICCO_LOCK_MARKETS,      /* cached Frankfurter CAD/USD */
    PICCO_LOCK_ALERTS,       /* cached Environment Canada alerts */
    PICCO_LOCK_LEMMY,        /* cached Lemmy top post */
    PICCO_LOCK_WIKI,         /* cached Wikipedia summary */
    PICCO_LOCK_NASA,         /* cached NASA APOD */
    PICCO_LOCK_TIDES,        /* cached CHS Vancouver tides */
} picco_lock_kind_t;

typedef struct {
    picco_lock_kind_t kind;
    char title[32]; /* card label, e.g. "HEADLINE" */
    char body[192]; /* main text, wrapped by the renderer */
    char sub[80];   /* small line under the body, may be "" */
} picco_lock_card_t;

/* Rebuild the card list? On a clock-minute change, and at
 * least once a minute even when the clock is unset (minute -1:
 * a synced briefing/note landing under an open lock page used
 * to stay invisible until the clock set or the page reopened).
 * built_us/now_us are monotonic microseconds. */
bool picco_lock_rebuild_due(int64_t built_us, int64_t now_us,
                            int minute, int shown_minute);

/* Lock idle sleep: 60 s without a tap/key on the lock page.
 * Entering lock (including Back from a Settings/Sync detour
 * opened over it) re-arms a full window -- a deadline set
 * before the detour used to fire the moment lock returned,
 * sleeping the device under the Back tap. A running writer
 * blocks the idle sleep; deadline 0 is disarmed. */
int64_t picco_lock_idle_deadline_us(int64_t now_us);
bool picco_lock_idle_due(int64_t deadline_us, int64_t now_us,
                         bool blocked);

/* Single Power on lock sleeps once the 900 ms double-press
 * window passes with no second press. arm_us 0 is disarmed;
 * a backwards clock never fires it. Leaving lock disarms it
 * (enter_page), so a stale arm cannot sleep on return. */
bool picco_lock_power_sleep_due(int64_t arm_us, int64_t now_us);

/* Date-bound cards (alerts/tides): fresh enough to show?
 * max_age_s <= 0 means keep (labelled with its age). Otherwise
 * the epoch must be real and within max_age_s of a sane clock:
 * with the clock unset an old tide table ("next in ~2h",
 * computed at fetch time) read as current. */
bool picco_lock_card_fresh(int64_t epoch, int64_t now, int64_t max_age_s);

/* Rotation: next index in [0, count) stepping dir (+1/-1), wrapping.
 * count <= 0 returns 0; an out-of-range cur is clamped first. */
int picco_lock_next(int cur, int count, int dir);

/* Time-slot index in [0, count): which card/drawing a 15- or
 * 30-minute slot shows. Safe for unset/negative clocks (0) and
 * junk slot/count values, so a pre-NTP wake can never index
 * out of bounds. */
int picco_lock_slot_index(int64_t unix_time, int64_t slot_s, int count);

/* Local calendar day number for quote/fortune/news rotation:
 * days since epoch of local midnight, so the daily cards flip at
 * Harry's midnight, not UTC's (4 p.m. in Vancouver). h/m/s are
 * the local time of day; junk values clamp. */
uint32_t picco_lock_local_day(int64_t unix_time, int hour, int min, int sec);

/* Drop a split/invalid UTF-8 tail in place (a strlcpy/snprintf cut
 * through a multi-byte char would otherwise draw tofu). Complete
 * text is untouched. NULL-safe. */
void picco_lock_utf8_trim(char *s);

/* Dash's note.txt as one card line: leading/trailing blanks and
 * control characters (incl. newlines) become single spaces, the
 * copy is UTF-8-safe at the cap. False when nothing readable. */
bool picco_lock_clean_note(const char *src, char *out, size_t cap);

/* Quote / fortune for a day number (days since epoch; any uint32).
 * Stable within a day, different across days. Never NULL. */
const char *picco_lock_quote(uint32_t day);
const char *picco_lock_quote_author(uint32_t day);
const char *picco_lock_fortune(uint32_t day);
int picco_lock_quote_count(void);
int picco_lock_fortune_count(void);

/* Moon phase for a Unix time: age in days since the last new moon
 * (0..29.53), illumination percent 0..100, and a phase name
 * ("New moon", "Waxing crescent", ... "Full moon", ...).
 * Computed from the 2000-01-06 new moon; good to about a day, which
 * is all a lock card needs. name may be NULL. */
void picco_lock_moon(int64_t unix_time, int *illum_pct, const char **name);

/* First headline from cached briefing text: the first line that is
 * followed by a "- " bullet (the article-per-page format), else the
 * first substantial line. Markdown "#"s and surrounding "*"s are
 * stripped; OPTIONS blocks and bullets are never returned.
 * Returns false when the text has no usable headline. */
bool picco_lock_headline(const char *briefing, char *out, size_t cap);

/* A news filename ("2026-12-16_Hacker_News_big_story.txt") as a
 * headline ("Hacker News big story"): date prefix and extension
 * stripped, underscores become spaces. Returns false if nothing
 * readable remains. */
bool picco_lock_news_name(const char *filename, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
extern "C" {
#endif
/* ── Lock/sleep styles + 4-panel picker (Harry) ───────────────────
 * Style values are the persisted s_cfg.sleep byte: 0..4 are the
 * original modes (never renumber), 5.. are the new styles. */
enum {
    PICCO_LOCK_STYLE_COVER = 0,     /* book/manga cover */
    PICCO_LOCK_STYLE_CLOCK,
    PICCO_LOCK_STYLE_KEEP_PAGE,
    PICCO_LOCK_STYLE_DASH_CARDS,
    PICCO_LOCK_STYLE_PHOTO,
    PICCO_LOCK_STYLE_SMART,         /* first unread + Continue + battery */
    PICCO_LOCK_STYLE_WEATHER,
    PICCO_LOCK_STYLE_STOCKS,
    PICCO_LOCK_STYLE_COMIC,
    PICCO_LOCK_STYLE_QUOTE,         /* quote + fortune, daily */
    PICCO_LOCK_STYLE_SLIDESHOW,     /* photo/drawing slideshow */
    PICCO_LOCK_STYLE_DASH_MOOD,
    PICCO_LOCK_STYLE_FRONT_PAGE,    /* top headlines, newspaper */
    PICCO_LOCK_STYLE_PANELS,        /* Harry's picked 4 panels */
    PICCO_LOCK_STYLE_ROTATE,        /* a different style each day */
    PICCO_LOCK_STYLE_COUNT
};
const char *picco_lock_style_name(int style);
/* Next/prev style wrapping; junk clamps to cover first. */
int picco_lock_style_cycle(int style, int dir);
/* Rotate-daily: the style for a local day number. Only styles that
 * render from cached data full-screen (never Keep-page/Photo, so a
 * rotation day can't strand Harry on a blank/photo screen); day 0
 * (clock unset) is Smart sleep. Stable within a day. */
int picco_lock_rotate_style(uint32_t day);
/* Tap-dash line: the one useful thing dash says on the lock screen,
 * from cached facts only. Priority: unread news (with first
 * headline), low battery unplugged, charging state, Continue
 * progress, streak, battery. headline/doc_title may be NULL/"";
 * battery_pct/doc_pct < 0 = unknown. Always writes a line. */
void picco_lock_dash_line(char *out, size_t cap, int unread,
                          const char *headline, int battery_pct,
                          bool charging, bool plugged, int doc_pct,
                          const char *doc_title, int streak);

/* Panels for the 4-panel lock, in picker order. */
enum {
    PICCO_LOCK_PANEL_WEATHER = 0,
    PICCO_LOCK_PANEL_NEWS,
    PICCO_LOCK_PANEL_STOCKS,
    PICCO_LOCK_PANEL_CONTINUE,
    PICCO_LOCK_PANEL_COMIC,
    PICCO_LOCK_PANEL_QUOTE,
    PICCO_LOCK_PANEL_PHOTO,
    PICCO_LOCK_PANEL_DASH,
    PICCO_LOCK_PANEL_FRONT_PAGE,
    PICCO_LOCK_PANEL_CLOCK,
    PICCO_LOCK_PANEL_COVER,
    PICCO_LOCK_PANEL_COUNT
};
#define PICCO_LOCK_PANELS_MAX 4
const char *picco_lock_panel_name(int panel);
/* Default four: Weather / News / Stocks / Continue. */
void picco_lock_panels_default(uint8_t out[PICCO_LOCK_PANELS_MAX]);
/* Sanitize a stored pick in place: drop junk/dupes, keep order,
 * fill from the defaults until exactly 4. Always returns 4. */
int picco_lock_panels_sanitize(uint8_t panels[PICCO_LOCK_PANELS_MAX],
                               int count);
/* Position of panel in the pick, or -1. */
int picco_lock_panel_pos(const uint8_t panels[PICCO_LOCK_PANELS_MAX],
                         int count, int panel);
/* Tap-toggle in the picker: present -> remove (order of the rest
 * kept), absent -> append if a slot is free. Returns new count,
 * or -1 when full (caller toasts; pick unchanged). */
int picco_lock_panel_toggle(uint8_t panels[PICCO_LOCK_PANELS_MAX],
                            int count, int panel);
#ifdef __cplusplus
}
#endif
