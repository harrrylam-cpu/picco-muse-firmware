/* 2048 logic (Harry's pick, generic, dash tiles).
 * Pure header, host-tested in tests/test_picco_2048.c.
 * Cells hold exponents: 0 empty, 1 = 2, 2 = 4, ... 11 = 2048.
 * Directions match the UI rows shared with Hop Frog:
 * 0 left, 1 right, 2 up, 3 down. A tile spawns (2, or 4 one
 * time in ten) only when a move actually changes the board.
 * One undo, restoring the exact pre-move board and score. */
#ifndef PICCO_2048_H
#define PICCO_2048_H

#include <stdint.h>
#include <string.h>

#define PICCO_2048_LEFT  0
#define PICCO_2048_RIGHT 1
#define PICCO_2048_UP    2
#define PICCO_2048_DOWN  3

#define PICCO_2048_EV_MOVED  1
#define PICCO_2048_EV_MERGED 2
#define PICCO_2048_EV_WIN    4
#define PICCO_2048_EV_OVER   8

typedef struct {
    uint8_t cell[16];
    uint8_t prev[16];
    int score, prev_score;
    int moves, prev_moves;
    int won, prev_won;
    int over;
    int can_undo;
    uint32_t rng;
} picco_2048_t;

static inline int picco_2048_value(int exp)
{
    return exp <= 0 ? 0 : 1 << exp;
}

static inline uint32_t picco_2048_rand(picco_2048_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline int picco_2048_has_2048(const picco_2048_t *g)
{
    for (int i = 0; i < 16; i++)
        if (g->cell[i] >= 11) return 1;
    return 0;
}

static inline int picco_2048_game_over(const picco_2048_t *g)
{
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            uint8_t c = g->cell[y * 4 + x];
            if (!c) return 0;
            if (x < 3 && g->cell[y * 4 + x + 1] == c) return 0;
            if (y < 3 && g->cell[(y + 1) * 4 + x] == c) return 0;
        }
    return 1;
}

static inline void picco_2048_spawn(picco_2048_t *g)
{
    int empty[16], n = 0;
    for (int i = 0; i < 16; i++)
        if (!g->cell[i]) empty[n++] = i;
    if (!n) return;
    int at = empty[picco_2048_rand(g) % (uint32_t)n];
    g->cell[at] = (picco_2048_rand(g) % 10 == 0) ? 2 : 1;
}

static inline void picco_2048_init(picco_2048_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x2048u;
    picco_2048_spawn(g);
    picco_2048_spawn(g);
}

/* Cell index of lane position k (0 = the edge tiles move toward)
 * for lane l (row or column) in direction dir. */
static inline int picco_2048_idx(int dir, int lane, int k)
{
    switch (dir) {
    case PICCO_2048_LEFT:  return lane * 4 + k;
    case PICCO_2048_RIGHT: return lane * 4 + (3 - k);
    case PICCO_2048_UP:    return k * 4 + lane;
    default:               return (3 - k) * 4 + lane;   /* DOWN */
    }
}

static inline int picco_2048_move(picco_2048_t *g, int dir)
{
    if (dir < 0 || dir > 3 || g->over) return 0;
    uint8_t before[16];
    memcpy(before, g->cell, 16);
    int gained = 0, merged = 0;
    for (int lane = 0; lane < 4; lane++) {
        /* Compact toward the edge, then merge equal neighbours
         * once: a tile born from a merge never merges again. */
        uint8_t line[4] = {0, 0, 0, 0};
        int n = 0;
        for (int k = 0; k < 4; k++) {
            uint8_t c = g->cell[picco_2048_idx(dir, lane, k)];
            if (c) line[n++] = c;
        }
        uint8_t out[4] = {0, 0, 0, 0};
        int m = 0;
        for (int k = 0; k < n; k++) {
            if (k + 1 < n && line[k] == line[k + 1] && line[k] < 17) {
                out[m++] = (uint8_t)(line[k] + 1);
                gained += picco_2048_value(line[k] + 1);
                merged = 1;
                k++;   /* consume the partner */
            } else {
                out[m++] = line[k];
            }
        }
        for (int k = 0; k < 4; k++)
            g->cell[picco_2048_idx(dir, lane, k)] = out[k];
    }
    if (memcmp(before, g->cell, 16) == 0) return 0;   /* no spawn */
    memcpy(g->prev, before, 16);
    g->prev_score = g->score;
    g->prev_moves = g->moves;
    g->prev_won = g->won;
    g->can_undo = 1;
    g->score += gained;
    g->moves++;
    int ev = PICCO_2048_EV_MOVED | (merged ? PICCO_2048_EV_MERGED : 0);
    if (!g->won && picco_2048_has_2048(g)) {
        g->won = 1;   /* keep going: play continues past 2048 */
        ev |= PICCO_2048_EV_WIN;
    }
    picco_2048_spawn(g);
    if (picco_2048_game_over(g)) {
        g->over = 1;
        ev |= PICCO_2048_EV_OVER;
    }
    return ev;
}

static inline int picco_2048_undo(picco_2048_t *g)
{
    if (!g->can_undo) return 0;
    memcpy(g->cell, g->prev, 16);
    g->score = g->prev_score;
    g->moves = g->prev_moves;
    g->won = g->prev_won;
    g->over = picco_2048_game_over(g);
    g->can_undo = 0;
    return 1;
}

/* Save blob for NVS: magic, cells, score, moves, won, checksum.
 * Unpack validates everything; a corrupt blob is refused so a
 * torn write starts fresh instead of resuming garbage. */
#define PICCO_2048_SAVE_SIZE 32
static inline int picco_2048_pack(const picco_2048_t *g,
                                  uint8_t *buf, int cap)
{
    if (cap < PICCO_2048_SAVE_SIZE) return 0;
    memset(buf, 0, PICCO_2048_SAVE_SIZE);
    memcpy(buf, "2048", 4);
    memcpy(buf + 4, g->cell, 16);
    uint32_t score = (uint32_t)g->score, moves = (uint32_t)g->moves;
    memcpy(buf + 20, &score, 4);
    memcpy(buf + 24, &moves, 4);
    buf[28] = (uint8_t)(g->won ? 1 : 0);
    uint8_t sum = 0;
    for (int i = 0; i < 29; i++) sum = (uint8_t)(sum + buf[i] * 31 + i);
    buf[29] = sum;
    return PICCO_2048_SAVE_SIZE;
}

static inline int picco_2048_unpack(picco_2048_t *g,
                                    const uint8_t *buf, int len,
                                    uint32_t seed)
{
    if (!buf || len < PICCO_2048_SAVE_SIZE) return 0;
    if (memcmp(buf, "2048", 4) != 0) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < 29; i++) sum = (uint8_t)(sum + buf[i] * 31 + i);
    if (sum != buf[29]) return 0;
    int tiles = 0;
    for (int i = 0; i < 16; i++) {
        if (buf[4 + i] > 17) return 0;
        if (buf[4 + i]) tiles++;
    }
    if (tiles < 2) return 0;
    uint32_t score, moves;
    memcpy(&score, buf + 20, 4);
    memcpy(&moves, buf + 24, 4);
    if (score > 100000000u || moves > 1000000u) return 0;
    memset(g, 0, sizeof(*g));
    memcpy(g->cell, buf + 4, 16);
    g->score = (int)score;
    g->moves = (int)moves;
    g->won = buf[28] ? 1 : picco_2048_has_2048(g);
    g->over = picco_2048_game_over(g);
    g->rng = seed ? seed : 0x2048u;
    return 1;
}

#endif
