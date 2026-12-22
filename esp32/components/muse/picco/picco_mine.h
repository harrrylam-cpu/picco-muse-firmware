/* Minesweeper logic (Harry's pick, generic, dash flags).
 * Pure header, host-tested in tests/test_picco_mine.c.
 * Mines are placed on the first reveal, excluding the tapped cell
 * and its neighbours, so the first tap always opens a clearing. */
#ifndef PICCO_MINE_H
#define PICCO_MINE_H

#include <stdbool.h>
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

/* ─── Save pack/unpack (versioned, checksummed, range-checked) ──
 * Same pattern as Barrel Climb / Bubble Trap: the hub page owns
 * the NVS blob, this stays pure and host-tested. The board rides
 * along with the hub's banked elapsed seconds and flag mode, so
 * a resumed board keeps its clock and tap meaning. Unpack leaves
 * *g (and the out params) untouched on any corruption. */
#define PICCO_MINE_SAVE_VER 1
static inline uint32_t picco_mine_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}
static inline void picco_mine_put32(uint8_t *p, int32_t v)
{
    uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)u; p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16); p[3] = (uint8_t)(u >> 24);
}
static inline int32_t picco_mine_get32(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                 ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return (int32_t)u;
}
/* Layout: ver, 14 i32 fields, mine/open/flag bitsets (saved on
 * every tap, so keep the blob small), fnv. */
#define PICCO_MINE_SAVE_BITS ((PICCO_MINE_MAX_CELLS + 7) / 8)
#define PICCO_MINE_SAVE_LEN \
    (1 + 14 * 4 + 3 * PICCO_MINE_SAVE_BITS + 4)
static inline void picco_mine_pack_bits(uint8_t *dst,
                                        const uint8_t *src)
{
    memset(dst, 0, PICCO_MINE_SAVE_BITS);
    for (int i = 0; i < PICCO_MINE_MAX_CELLS; i++)
        if (src[i]) dst[i / 8] |= (uint8_t)(1u << (i % 8));
}
static inline void picco_mine_unpack_bits(uint8_t *dst,
                                          const uint8_t *src)
{
    for (int i = 0; i < PICCO_MINE_MAX_CELLS; i++)
        dst[i] = (src[i / 8] >> (i % 8)) & 1u;
}
static inline int picco_mine_pack(const picco_mine_t *g,
                                  int elapsed_s, int flag_mode,
                                  uint8_t *buf, int cap)
{
    if (!g || !buf || cap < PICCO_MINE_SAVE_LEN) return -1;
    buf[0] = PICCO_MINE_SAVE_VER;
    int32_t f[14] = { g->cols, g->rows, g->mines, g->diff,
        (int32_t)g->rng, g->started, g->over, g->won,
        g->revealed, g->flags, g->boom_x, g->boom_y,
        elapsed_s, flag_mode ? 1 : 0 };
    for (int i = 0; i < 14; i++) picco_mine_put32(buf + 1 + i * 4, f[i]);
    int o = 1 + 14 * 4;
    picco_mine_pack_bits(buf + o, g->mine);
    picco_mine_pack_bits(buf + o + PICCO_MINE_SAVE_BITS, g->open);
    picco_mine_pack_bits(buf + o + 2 * PICCO_MINE_SAVE_BITS, g->flag);
    o += 3 * PICCO_MINE_SAVE_BITS;
    picco_mine_put32(buf + o, (int32_t)picco_mine_fnv(buf, o));
    return PICCO_MINE_SAVE_LEN;
}
static inline bool picco_mine_unpack(picco_mine_t *g,
                                     int *elapsed_s, int *flag_mode,
                                     const uint8_t *buf, int len)
{
    if (!g || !elapsed_s || !flag_mode || !buf ||
        len != PICCO_MINE_SAVE_LEN || buf[0] != PICCO_MINE_SAVE_VER)
        return false;
    int o = PICCO_MINE_SAVE_LEN - 4;
    if ((uint32_t)picco_mine_get32(buf + o) != picco_mine_fnv(buf, o))
        return false;
    picco_mine_t t;
    memset(&t, 0, sizeof(t));
    int32_t f[14];
    for (int i = 0; i < 14; i++) f[i] = picco_mine_get32(buf + 1 + i * 4);
    t.cols = f[0]; t.rows = f[1]; t.mines = f[2]; t.diff = f[3];
    t.rng = (uint32_t)f[4]; t.started = f[5]; t.over = f[6];
    t.won = f[7]; t.revealed = f[8]; t.flags = f[9];
    t.boom_x = f[10]; t.boom_y = f[11];
    int elapsed = f[12], flagm = f[13];
    if (t.diff < 0 || t.diff > 2) return false;
    const picco_mine_diff_t *d = picco_mine_diff(t.diff);
    if (t.cols != d->cols || t.rows != d->rows || t.mines != d->mines)
        return false;
    if ((t.started != 0 && t.started != 1) ||
        (t.over != 0 && t.over != 1) ||
        (t.won != 0 && t.won != 1) ||
        (flagm != 0 && flagm != 1))
        return false;
    if (t.won && !t.over) return false;
    if (elapsed < 0 || elapsed > 9999) return false;
    int ao = 1 + 14 * 4;
    picco_mine_unpack_bits(t.mine, buf + ao);
    picco_mine_unpack_bits(t.open, buf + ao + PICCO_MINE_SAVE_BITS);
    picco_mine_unpack_bits(t.flag,
                           buf + ao + 2 * PICCO_MINE_SAVE_BITS);
    int cells = t.cols * t.rows;
    int n_mine = 0, n_open = 0, n_flag = 0;
    for (int i = 0; i < PICCO_MINE_MAX_CELLS; i++) {
        if (t.mine[i] > 1 || t.open[i] > 1 || t.flag[i] > 1)
            return false;
        if (i >= cells) {
            if (t.mine[i] || t.open[i] || t.flag[i]) return false;
            continue;
        }
        n_mine += t.mine[i];
        n_open += t.open[i];
        n_flag += t.flag[i];
        if (t.open[i] && t.flag[i]) return false;
        if (t.open[i] && t.mine[i]) return false;  /* boom never opens */
    }
    /* Mines exist only once placed by the first reveal. */
    if (n_mine != (t.started ? t.mines : 0)) return false;
    if (n_open != t.revealed || n_flag != t.flags) return false;
    if (!t.started && (t.revealed || t.over || t.won)) return false;
    bool cleared = t.started && t.revealed >= cells - t.mines;
    if (cleared != (t.won != 0)) return false;
    if (t.over && !t.won) {
        if (!picco_mine_inside(&t, t.boom_x, t.boom_y)) return false;
        if (!t.mine[t.boom_y * t.cols + t.boom_x]) return false;
    } else if (t.boom_x != -1 || t.boom_y != -1) {
        return false;
    }
    if (!t.rng) t.rng = 0x4D494E45u;
    *g = t;
    *elapsed_s = elapsed;
    *flag_mode = flagm;
    return true;
}

#endif
