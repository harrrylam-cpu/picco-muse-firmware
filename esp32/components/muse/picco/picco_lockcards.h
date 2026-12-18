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

/* Rotation: next index in [0, count) stepping dir (+1/-1), wrapping.
 * count <= 0 returns 0; an out-of-range cur is clamped first. */
int picco_lock_next(int cur, int count, int dir);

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
