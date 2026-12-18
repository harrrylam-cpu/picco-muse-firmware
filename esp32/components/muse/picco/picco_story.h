/*
 * AI Story + AI Manga generator: pure logic, no ESP-IDF, host-tested.
 *
 * Harry: "Ai story generator / Ai manga generator / And needs to load
 * fast / Without crashing / Without freezing". Tap-choice only, no
 * typing: pick hero/setting/tone, dash (live, picco_muse_text) writes
 * the next chapter/scene with 3-4 choices; bundled offline starters
 * make the first tap instant and keep it playable with no link.
 * This file owns: the setup tables, story state, the prompt sent to
 * dash, tolerant reply parsing (TITLE / body-or-PANEL lines /
 * OPTIONS), and the offline chapters. The UI page owns rendering,
 * the live turn, and the /sdcard/stories/ cache.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { PICCO_STORY_MODE_STORY = 0, PICCO_STORY_MODE_MANGA = 1 };
#define PICCO_STORY_HEROES 6
#define PICCO_STORY_SETTINGS 6
#define PICCO_STORY_TONES 5
#define PICCO_STORY_MAX_CHOICES 4
#define PICCO_STORY_MAX_PANELS 4
#define PICCO_STORY_TITLE_MAX 64
#define PICCO_STORY_CHOICE_MAX 96
#define PICCO_STORY_PANEL_MAX 192
#define PICCO_STORY_BODY_MAX 3072   /* one chapter/scene, bounded */
#define PICCO_STORY_CHAPTER_MAX 999

typedef struct {
    uint8_t mode;       /* PICCO_STORY_MODE_* */
    uint8_t hero;       /* index into the hero table */
    uint8_t setting;    /* index into the setting table */
    uint8_t tone;       /* index into the tone table */
    uint16_t chapter;   /* chapter/scene being shown, 1-based */
    char title[PICCO_STORY_TITLE_MAX];
    char last_choice[PICCO_STORY_CHOICE_MAX]; /* how we got here */
} picco_story_state_t;

/* One parsed chapter: body (story prose, or manga panel captions
 * joined) + panels (manga) + the tappable choices. Fixed-size so the
 * UI can keep it in PSRAM/BSS; parsing never allocates. */
typedef struct {
    char title[PICCO_STORY_TITLE_MAX];
    char body[PICCO_STORY_BODY_MAX];
    char panels[PICCO_STORY_MAX_PANELS][PICCO_STORY_PANEL_MAX];
    uint8_t panel_count;
    char choices[PICCO_STORY_MAX_CHOICES][PICCO_STORY_CHOICE_MAX];
    uint8_t choice_count;
} picco_story_chapter_t;

const char *picco_story_hero(int i);     /* clamped */
const char *picco_story_setting(int i);  /* clamped */
const char *picco_story_tone(int i);     /* clamped */
const char *picco_story_mode_name(int mode); /* "Story" / "AI Manga" */

void picco_story_init(picco_story_state_t *st, int mode);
void picco_story_clamp(picco_story_state_t *st); /* any saved state -> sane */

/* Prompt for dash to write chapter+1 after `choice` was tapped
 * (choice may be "" for a fresh start). Bounded; returns length
 * written (excluding NUL), 0 if cap too small. Asks for exactly the
 * format picco_story_parse understands, short enough to land fast. */
int picco_story_prompt(const picco_story_state_t *st, const char *choice,
                       char *out, size_t cap);

/* Parse dash's reply into a chapter. Tolerant: optional TITLE: line,
 * OPTIONS:/CHOICES: block ("1." / "1)" / "- "), PANEL n: lines for
 * manga. Missing choices get related defaults so the page is never
 * a dead end; missing title keeps the state's. Returns false only
 * for empty/NULL input. Output is always NUL-terminated + bounded. */
bool picco_story_parse(const picco_story_state_t *st, const char *reply,
                       picco_story_chapter_t *out);

/* Bundled offline chapter for the state's current chapter: instant,
 * no link needed. Chapter 1 is a real starter per hero/setting/tone;
 * later chapters continue from last_choice so offline play works.
 * Always fills choices. */
void picco_story_offline(const picco_story_state_t *st,
                         picco_story_chapter_t *out);

/* Advance after a choice tap: chapter+1 (capped), remember choice. */
void picco_story_advance(picco_story_state_t *st, const char *choice);

/* Cache file name under /sdcard/stories/ for this state+chapter,
 * e.g. "story-h0-s2-t1-ch003.txt". Bounded; false if cap too small. */
bool picco_story_cache_name(const picco_story_state_t *st,
                            char *out, size_t cap);

#ifdef __cplusplus
}
#endif
