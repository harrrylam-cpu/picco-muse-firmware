/*
 * BOOX Picco — Dash Says, Daily Puzzle and the drawing pad: pure
 * logic only (no drawing, NVS, timers or files), so it host-tests
 * as-is (tests/test_picco_play.c). The hub pages in picco_ui.cpp own
 * rendering, persistence and the SD card.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ─── Dash Says: watch dash flash a sequence, tap it back ─────────── */
enum { PICCO_SAYS_PADS = 4, PICCO_SAYS_MAX = 64 };

typedef struct {
    uint32_t rng;
    uint8_t seq[PICCO_SAYS_MAX];
    int len;        /* sequence length this level */
    int pos;        /* how much the player has repeated */
    int level;      /* 1-based; len == level + 2, capped */
    int score;
    bool over;
} picco_says_t;

void picco_says_init(picco_says_t *g, uint32_t seed);
/* Start the next level (or the first): appends one pad. Returns the
 * new length. At the cap the sequence just replays. */
int picco_says_next_level(picco_says_t *g);
/* Tap a pad while repeating. Returns 1 correct-so-far, 2 level
 * complete, 0 wrong (game over), -1 ignored (bad pad / already over). */
int picco_says_tap(picco_says_t *g, int pad);
/* Replay the current sequence from the top (side-key replay /
 * reopening mid-level): the points for pads already tapped this
 * level are handed back, so replaying the same pads can't farm
 * score (or a banked best) forever. */
void picco_says_replay(picco_says_t *g);

/* ─── Daily Puzzle: unscramble the word, same for everyone that day ── */
enum { PICCO_PUZZLE_CHOICES = 4, PICCO_PUZZLE_WORD_MAX = 12 };

typedef struct {
    char answer[PICCO_PUZZLE_WORD_MAX + 1];
    char scrambled[PICCO_PUZZLE_WORD_MAX + 1];
    char choices[PICCO_PUZZLE_CHOICES][PICCO_PUZZLE_WORD_MAX + 1];
    int answer_pos;
    uint32_t seed;
} picco_puzzle_t;

/* Deterministic from the seed (the hub passes YYYYMMDD for the daily,
 * a timer seed for practice): same seed, same puzzle, every boot.
 * The scramble is never the answer itself. */
void picco_puzzle_make(picco_puzzle_t *p, uint32_t seed);
bool picco_puzzle_check(const picco_puzzle_t *p, int choice);
int picco_puzzle_word_count(void);
/* Daily streak credit: only a first-try solve counts. The hub
 * records the day of a wrong daily guess (try_day); retrying the
 * same puzzle after the answer was revealed still solves it, but
 * earns no streak. today/done_day/try_day are YYYYMMDD, 0 = unset. */
bool picco_puzzle_streak_credit(bool daily, uint32_t today,
                                uint32_t done_day, uint32_t try_day);

/* ─── Drawing pad canvas: 1-bit, MSB first, set bit = ink ────────────
 * File format (.pdr): "PDR1" + uint16le width + uint16le height +
 * rows of (w+7)/8 bytes. Same bit order as FreeInk BW1, so a saved
 * drawing renders as a bitmap with no conversion (photo frame). */
enum {
    PICCO_DRAW_W = 440,
    PICCO_DRAW_H = 520,
    PICCO_DRAW_STRIDE = (PICCO_DRAW_W + 7) / 8,
    PICCO_DRAW_BYTES = PICCO_DRAW_STRIDE * PICCO_DRAW_H,
    PICCO_DRAW_HEADER = 8,
};

void picco_draw_clear(uint8_t *bits);
bool picco_draw_get(const uint8_t *bits, int x, int y);
/* Stamp a round brush (radius 0..12) centred at x,y; ink=false erases. */
void picco_draw_stamp(uint8_t *bits, int x, int y, int radius, bool ink);
/* Brush line between two points (drag segments interpolate). */
void picco_draw_line(uint8_t *bits, int x0, int y0, int x1, int y1,
                     int radius, bool ink);
int picco_draw_ink_count(const uint8_t *bits);
/* Serialize into out (needs PICCO_DRAW_HEADER + PICCO_DRAW_BYTES).
 * Returns bytes written, 0 if cap is too small. */
size_t picco_draw_serialize(const uint8_t *bits, uint8_t *out, size_t cap);
/* Parse a .pdr image into bits. False on bad magic/dims or a length
 * other than exactly header+canvas (a truncated save, or trailing
 * junk from a torn write); bits are left untouched then. */
bool picco_draw_parse(const uint8_t *data, size_t len, uint8_t *bits);
/* A gallery-safe drawing filename: 5..63 chars, no path separators
 * or controls, not a dotfile, ".pdr" suffix (any case). The length
 * cap matches the hub's name slots, so a listed name always fits
 * whole instead of truncating into a different file. */
bool picco_draw_name_valid(const char *name);
/* Gallery order, newest first (negative: a before b). Two exact
 * draw-YYYYMMDD-HHMMSS[-N].pdr save names compare by stamp, then by
 * suffix number (bare name = first save that second), because plain
 * strcmp ranked the bare name and -2 ahead of the newer -10.
 * Hand-named files sort strcmp-descending against a stamped name's
 * zero-padded-suffix key, so the order stays transitive (the raw
 * mix cycled bare < hand "-1x" < -10 < bare). NULL sorts last. */
int picco_draw_name_cmp(const char *a, const char *b);

/* Draft persistence decision: the hub keeps a draft-dirty flag
 * separate from canvas-dirty (unsaved vs gallery). Only a dirty
 * draft is written on pause; blank ink removes the draft instead
 * of resurrecting it. The flag clears only after the save/remove
 * actually lands, so a failed write retries next pause instead
 * of latching as saved. */
enum picco_draw_draft_action {
    PICCO_DRAW_DRAFT_NONE,
    PICCO_DRAW_DRAFT_SAVE,
    PICCO_DRAW_DRAFT_REMOVE,
};
enum picco_draw_draft_action picco_draw_draft_action(bool draft_dirty,
                                                     int ink_count);
bool picco_draw_draft_dirty_after(bool draft_dirty, bool action_ok);

/* Draft restore pick from the canonical/.bak file states at open:
 * the first parse-ok file with ink wins (canonical first); absent
 * or readable-blank files hold nothing to protect, so they never
 * block saving the next drawing. */
enum picco_draw_draft_file_state {
    PICCO_DRAW_DRAFT_FILE_ABSENT,
    PICCO_DRAW_DRAFT_FILE_BLANK,
    PICCO_DRAW_DRAFT_FILE_INK,
    PICCO_DRAW_DRAFT_FILE_UNREADABLE,
};
enum picco_draw_draft_pick {
    PICCO_DRAW_DRAFT_PICK_NONE,
    PICCO_DRAW_DRAFT_PICK_CANONICAL,
    PICCO_DRAW_DRAFT_PICK_BAK,
    PICCO_DRAW_DRAFT_PICK_UNKNOWN,
};
enum picco_draw_draft_pick picco_draw_draft_pick(
    enum picco_draw_draft_file_state canonical,
    enum picco_draw_draft_file_state bak);

/* Unknown protection after the restore pick: an unreadable
 * canonical may be the intact NEWER draft behind a transient
 * SD/OOM failure, so restoring the older .bak must keep saving
 * latched off — otherwise the next pause swap demotes canonical
 * to .bak, installs the older drawing, and canonical-ink-wins
 * picks bury the newer copy until a later swap overwrites it.
 * Only explicit Save/Clear/Load resolves it. A readable-blank or
 * absent canonical holds nothing to protect, and canonical ink
 * wins over an unreadable older .bak. */
bool picco_draw_draft_unknown_on_pick(
    enum picco_draw_draft_file_state canonical,
    enum picco_draw_draft_file_state bak);

/* Unseen-draft guard: the restore probe only runs with SD mounted
 * on a blank canvas, so opening the pad during USB drive mode (or
 * card out) and drawing leaves any stored draft never shown.
 * While unchecked, an existing draft file blocks the pause save
 * from overwriting it; only the probe itself or an explicit
 * Save/Clear/Load marks the draft checked. */
bool picco_draw_draft_unseen(bool draft_checked, bool draft_exists);

/* Protected (unknown) draft resolution: only an explicit Save,
 * Clear or Load discards/replaces a draft Harry never saw. A
 * stroke must not: the restore probe marks the draft checked even
 * when it could not read it (transient SD error or OOM with the
 * file intact), so checked+unknown is exactly the unreadable
 * case, and unprotecting on the first stroke let the next pause
 * overwrite that intact drawing with no explicit discard. */
enum picco_draw_draft_resolution {
    PICCO_DRAW_DRAFT_RESOLVE_STROKE,
    PICCO_DRAW_DRAFT_RESOLVE_SAVE,
    PICCO_DRAW_DRAFT_RESOLVE_CLEAR,
    PICCO_DRAW_DRAFT_RESOLVE_LOAD,
};
bool picco_draw_draft_unknown_after(
    bool draft_unknown, enum picco_draw_draft_resolution how);

#ifdef __cplusplus
}
#endif
