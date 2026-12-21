/* Minesweeper logic (Harry's pick, generic, dash flags).
 * Pure header, host-tested in tests/test_picco_mine.c.
 * Mines are placed on the first reveal, excluding the tapped cell
 * and its neighbours, so the first tap always opens a clearing. */
#ifndef PICCO_MINE_H
#define PICCO_MINE_H

#include <stdint.h>
#include <string.h>

#define PICCO_MINE_MAX_COLS 15
#define PICCO_MINE_MAX_ROWS 12
#define PICCO_MINE_MAX_CELLS (PICCO_MINE_MAX_COLS * PICCO_MINE_MAX_ROWS)

#define PICCO_MINE_EV_OPEN 1
#define PICCO_MINE_EV_FLAG 2
#define PICCO_MINE_EV_BOOM 4
#define PICCO_MINE_EV_WIN  8

typedef struct {
    int cols, rows, mines;
    const char *name;
} picco_mine_diff_t;

/* Sized for 800x480 landscape with a side panel: cells stay
 * >=36 px even on Hard (misclick rule). */
static const picco_mine_diff_t PICCO_MINE_DIFFS[3] = {
    { 9,  9, 10, "EASY" },
    { 12, 10, 20, "MED"  },
    { 15, 12, 35, "HARD" },
};

static inline const picco_mine_diff_t *picco_mine_diff(int d)
{
    if (d < 0 || d > 2) d = 0;
    return &PICCO_MINE_DIFFS[d];
}

typedef struct {
    int cols, rows, mines, diff;
    uint32_t rng;
    int started, over, won;
    int revealed, flags;
    int boom_x, boom_y;
    uint8_t mine[PICCO_MINE_MAX_CELLS];
    uint8_t open[PICCO_MINE_MAX_CELLS];
    uint8_t flag[PICCO_MINE_MAX_CELLS];
} picco_mine_t;

static inline uint32_t picco_mine_rand(picco_mine_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void picco_mine_init(picco_mine_t *g, int diff, uint32_t seed)
{
    const picco_mine_diff_t *d = picco_mine_diff(diff);
    memset(g, 0, sizeof(*g));
    g->cols = d->cols; g->rows = d->rows; g->mines = d->mines;
    g->diff = (diff < 0 || diff > 2) ? 0 : diff;
    g->rng = seed ? seed : 0x4D494E45u;
    g->boom_x = g->boom_y = -1;
}

static inline int picco_mine_inside(const picco_mine_t *g, int x, int y)
{
    return x >= 0 && y >= 0 && x < g->cols && y < g->rows;
}

/* Neighbouring mine count, -1 outside. */
static inline int picco_mine_count(const picco_mine_t *g, int x, int y)
{
    if (!picco_mine_inside(g, x, y)) return -1;
    int n = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            if (!dx && !dy) continue;
            if (picco_mine_inside(g, x + dx, y + dy))
                n += g->mine[(y + dy) * g->cols + x + dx] ? 1 : 0;
        }
    return n;
}

static inline void picco_mine_place(picco_mine_t *g, int sx, int sy)
{
    int placed = 0, guard = 0;
    while (placed < g->mines && guard++ < 100000) {
        int x = (int)(picco_mine_rand(g) % (uint32_t)g->cols);
        int y = (int)(picco_mine_rand(g) % (uint32_t)g->rows);
        if (x >= sx - 1 && x <= sx + 1 && y >= sy - 1 && y <= sy + 1)
            continue;                    /* first-tap clearing */
        int i = y * g->cols + x;
        if (g->mine[i] || g->flag[i]) continue;
        g->mine[i] = 1;
        placed++;
    }
    g->started = 1;
}

static inline int picco_mine_check_win(picco_mine_t *g)
{
    if (!g->over &&
        g->revealed >= g->cols * g->rows - g->mines) {
        g->over = 1;
        g->won = 1;
        return PICCO_MINE_EV_WIN;
    }
    return 0;
}

/* Reveal with flood fill over zero cells. Iterative stack. */
static inline int picco_mine_reveal(picco_mine_t *g, int x, int y)
{
    if (g->over || !picco_mine_inside(g, x, y)) return 0;
    int i0 = y * g->cols + x;
    if (g->open[i0] || g->flag[i0]) return 0;
    if (!g->started) picco_mine_place(g, x, y);
    if (g->mine[i0]) {
        g->over = 1;
        g->won = 0;
        g->boom_x = x; g->boom_y = y;
        return PICCO_MINE_EV_BOOM;
    }
    int stack[PICCO_MINE_MAX_CELLS];
    int sp = 0;
    stack[sp++] = i0;
    while (sp > 0) {
        int i = stack[--sp];
        if (g->open[i] || g->flag[i] || g->mine[i]) continue;
        g->open[i] = 1;
        g->revealed++;
        int cx = i % g->cols, cy = i / g->cols;
        if (picco_mine_count(g, cx, cy) != 0) continue;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                int nx = cx + dx, ny = cy + dy;
                if (!picco_mine_inside(g, nx, ny)) continue;
                int ni = ny * g->cols + nx;
                if (!g->open[ni] && sp < PICCO_MINE_MAX_CELLS)
                    stack[sp++] = ni;
            }
    }
    return PICCO_MINE_EV_OPEN | picco_mine_check_win(g);
}

static inline int picco_mine_flag(picco_mine_t *g, int x, int y)
{
    if (g->over || !picco_mine_inside(g, x, y)) return 0;
    int i = y * g->cols + x;
    if (g->open[i]) return 0;
    g->flag[i] = !g->flag[i];
    g->flags += g->flag[i] ? 1 : -1;
    return PICCO_MINE_EV_FLAG;
}

/* Tap an open number whose flags match: open the rest around it. */
static inline int picco_mine_chord(picco_mine_t *g, int x, int y)
{
    if (g->over || !g->started || !picco_mine_inside(g, x, y)) return 0;
    int i0 = y * g->cols + x;
    if (!g->open[i0]) return 0;
    int need = picco_mine_count(g, x, y);
    if (need <= 0) return 0;
    int have = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (picco_mine_inside(g, x + dx, y + dy))
                have += g->flag[(y + dy) * g->cols + x + dx] ? 1 : 0;
    if (have != need) return 0;
    int ev = 0;
    for (int dy = -1; dy <= 1 && !(ev & PICCO_MINE_EV_BOOM); dy++)
        for (int dx = -1; dx <= 1; dx++) {
            int nx = x + dx, ny = y + dy;
            if (!picco_mine_inside(g, nx, ny)) continue;
            int ni = ny * g->cols + nx;
            if (g->open[ni] || g->flag[ni]) continue;
            ev |= picco_mine_reveal(g, nx, ny);
            if (ev & PICCO_MINE_EV_BOOM) break;
        }
    return ev;
}

#endif
