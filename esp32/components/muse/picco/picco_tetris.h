/*
 * BOOX Picco — Tetris, landscape (Harry: "Make a full working tetris
 * game, Its landscape game"). Pure game logic only: no drawing, no
 * timers, no NVS — the hub page in picco_ui.cpp owns those, so this
 * module host-tests as-is (tests/test_picco_tetris.c).
 *
 * Board 10x20, 7-bag randomiser, simple wall kicks (no SRS tables:
 * e-ink gravity is slow, kicks just need to feel forgiving),
 * guideline-ish scoring. Gravity starts at 800 ms — slow enough for
 * a partial e-ink refresh per step — and tightens per level.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_TET_W 10
#define PICCO_TET_H 20
#define PICCO_TET_PIECES 7   /* I O T S Z J L, in that order */

/* Event bits returned by step / soft_drop / hard_drop. */
enum {
    PICCO_TET_EV_LOCKED = 1,  /* the piece landed and the next spawned */
    PICCO_TET_EV_LINES = 2,   /* last_clear rows went away (dash cheers) */
    PICCO_TET_EV_OVER = 4,    /* game over; score/lines/level are final */
};

typedef struct {
    uint8_t board[PICCO_TET_H][PICCO_TET_W];  /* 0 empty, else piece + 1 */
    int piece;        /* falling piece, 0..6 */
    int next;         /* preview piece, 0..6 */
    int rot;          /* 0..3, clockwise turns from spawn */
    int x, y;         /* falling piece origin, board cells (y down) */
    int score;
    int lines;
    int level;        /* lines / 10 + 1 */
    int last_clear;   /* rows cleared by the most recent lock, 0..4 */
    bool over;
    uint32_t rng;
    uint8_t bag[PICCO_TET_PIECES];
    int bag_pos;      /* next slot to deal from the bag */
} picco_tetris_t;

/* Fresh game. seed 0 is replaced (xorshift sticks at 0). */
void picco_tetris_init(picco_tetris_t *g, uint32_t seed);

/* The four cells of a piece at a rotation, relative to its origin. */
void picco_tetris_cells(int piece, int rot, int out[4][2]);

/* True if the falling piece could sit at (x, y, rot). Cells above the
 * board (y < 0) are allowed; walls, floor and stack are not. */
bool picco_tetris_fits(const picco_tetris_t *g, int x, int y, int rot);

/* Where the falling piece would land: its y after a hard drop. */
int picco_tetris_ghost_y(const picco_tetris_t *g);

/* Move sideways; false (no change) against a wall or the stack. */
bool picco_tetris_move(picco_tetris_t *g, int dx);

/* Rotate clockwise, trying small kicks; false if nothing fits. */
bool picco_tetris_rotate(picco_tetris_t *g);

/* One gravity step: fall one row, or lock + clear + spawn. */
int picco_tetris_step(picco_tetris_t *g);

/* Player-pushed step: same as gravity, +1 point per row fallen. */
int picco_tetris_soft_drop(picco_tetris_t *g);

/* Slam to the ghost position (+2 points per row) and lock at once. */
int picco_tetris_hard_drop(picco_tetris_t *g);

/* Milliseconds between gravity steps at a level: 800 ms at level 1,
 * 60 ms tighter per level, never under 280 ms (the panel's partial
 * refresh and the hub tick set the real floor). */
int picco_tetris_gravity_ms(int level);

/* Save pack/unpack (versioned, FNV-checksummed, range-checked,
 * same pattern as Barrel Climb / Bubble Trap): the hub page owns
 * the NVS blob, this stays pure and host-tested. Layout: version,
 * board cells, 12 i32 fields, 7 bag bytes, FNV-1a. Unpack leaves
 * *g untouched and returns false on any corruption, so the caller
 * starts fresh instead of resuming junk. */
#define PICCO_TET_SAVE_VER 1
#define PICCO_TET_SAVE_LEN \
    (1 + PICCO_TET_H * PICCO_TET_W + 12 * 4 + PICCO_TET_PIECES + 4)
int picco_tetris_pack(const picco_tetris_t *g, uint8_t *buf, int cap);
bool picco_tetris_unpack(picco_tetris_t *g, const uint8_t *buf, int len);

#ifdef __cplusplus
}
#endif
