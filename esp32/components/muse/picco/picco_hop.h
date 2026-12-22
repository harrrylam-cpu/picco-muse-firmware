/* Hop Frog — pure game logic (Harry's Frogger-style pick, generic
 * name/art). Landscape board: home bays on top, five river lanes
 * (logs + turtles carry dash), a median, five traffic lanes, start
 * bank at the bottom. Positions are in 1/16-cell units so logs can
 * carry the frog smoothly between columns; one tick is the UI's
 * refresh beat (~300 ms), lanes move a few 16ths per tick, so a
 * frame only changes where vehicles/logs/frog moved (partial
 * refresh friendly). No allocation, no I/O: host-tested. */
#ifndef PICCO_HOP_H
#define PICCO_HOP_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PICCO_HOP_COLS 15
#define PICCO_HOP_ROWS 13
#define PICCO_HOP_BAYS 5
#define PICCO_HOP_TIME_TICKS 240   /* ~72 s per life at 300 ms */

enum {
    PICCO_HOP_EV_HOP = 1,
    PICCO_HOP_EV_DIED = 2,
    PICCO_HOP_EV_BAY = 4,
    PICCO_HOP_EV_LEVEL = 8,
    PICCO_HOP_EV_OVER = 16,
};

typedef struct {
    int col16;        /* frog x, 1/16 cells */
    int row;          /* 0 bays .. 12 start bank */
    int lives;
    int score;
    int level;
    int bays;         /* bitmask of filled home bays */
    int time_left;    /* ticks */
    int furthest;     /* highest row reached this life (score) */
    uint32_t tick;
    uint32_t seed;
    bool over;
} picco_hop_t;

/* Lane shape per row: speed (16ths/tick, signed), object length
 * and repeat period in cells. Rows 1-5 river, 7-11 road. */
struct picco_hop_lane { int speed, len, period; };
static const struct picco_hop_lane PICCO_HOP_LANES[PICCO_HOP_ROWS] = {
    {0, 0, 1},                 /* 0 bays */
    {4, 4, 9}, {-5, 3, 8}, {3, 5, 10}, {-4, 3, 8}, {5, 4, 9},
    {0, 0, 1},                 /* 6 median */
    {-6, 2, 7}, {8, 1, 6}, {-5, 3, 9}, {10, 1, 5}, {-7, 2, 7},
    {0, 0, 1},                 /* 12 start */
};

static inline bool picco_hop_is_river(int row) { return row >= 1 && row <= 5; }
static inline bool picco_hop_is_road(int row) { return row >= 7 && row <= 11; }
/* Turtle lanes (shorter, bobbing) vs log lanes, for drawing. */
static inline bool picco_hop_is_turtle(int row) { return row == 2 || row == 4; }
static inline int picco_hop_bay_col(int i) { return 1 + i * 3; }
static inline bool picco_hop_off_board(int col16)
{
    return col16 < 0 || col16 >= PICCO_HOP_COLS * 16;
}

static inline int picco_hop_lane_speed(const picco_hop_t *g, int row)
{
    if (row < 0 || row >= PICCO_HOP_ROWS) return 0;
    int s = PICCO_HOP_LANES[row].speed;
    if (!s) return 0;
    int boost = g->level - 1;
    if (boost > 6) boost = 6;
    if (boost < 0) boost = 0;
    return s > 0 ? s + boost : s - boost;
}
static inline int picco_hop_lane_len(int row)
{
    return (row >= 0 && row < PICCO_HOP_ROWS) ? PICCO_HOP_LANES[row].len : 0;
}
static inline int picco_hop_lane_period(int row)
{
    return (row >= 0 && row < PICCO_HOP_ROWS) ? PICCO_HOP_LANES[row].period : 1;
}

/* Object span start (16ths, may be negative) nearest the board:
 * the UI draws spans at start + k*period for k = -1..2. */
static inline int picco_hop_lane_offset(const picco_hop_t *g, int row)
{
    int period16 = picco_hop_lane_period(row) * 16;
    /* Mask the shift: row 11/12 would shift a 32-bit seed by 33/36
     * (UB; Xtensa masked it to 1/4, so &31 keeps device phases). */
    int phase = (int)((g->seed >> ((row * 3) & 31)) & 0x3F) * 4;
    int64_t pos = (int64_t)phase +
                  (int64_t)picco_hop_lane_speed(g, row) * (int64_t)g->tick;
    int off = (int)(pos % period16);
    if (off < 0) off += period16;
    return off - period16;   /* one span starts left of the board */
}

static inline bool picco_hop_object_at(const picco_hop_t *g, int row, int x16)
{
    int len16 = picco_hop_lane_len(row) * 16;
    if (!len16) return false;
    int period16 = picco_hop_lane_period(row) * 16;
    int rel = x16 - picco_hop_lane_offset(g, row);
    rel %= period16;
    if (rel < 0) rel += period16;
    return rel < len16;
}
static inline bool picco_hop_vehicle_at(const picco_hop_t *g, int row, int x16)
{
    return picco_hop_is_road(row) && picco_hop_object_at(g, row, x16);
}
static inline bool picco_hop_log_at(const picco_hop_t *g, int row, int x16)
{
    return picco_hop_is_river(row) && picco_hop_object_at(g, row, x16);
}

static inline void picco_hop_respawn(picco_hop_t *g)
{
    g->col16 = (PICCO_HOP_COLS / 2) * 16;
    g->row = PICCO_HOP_ROWS - 1;
    g->furthest = g->row;
    g->time_left = PICCO_HOP_TIME_TICKS;
}

static inline void picco_hop_init(picco_hop_t *g, uint32_t seed)
{
    g->lives = 3;
    g->score = 0;
    g->level = 1;
    g->bays = 0;
    g->tick = 0;
    g->seed = seed ? seed : 1;
    g->over = false;
    picco_hop_respawn(g);
}

static inline int picco_hop_die(picco_hop_t *g)
{
    g->lives--;
    if (g->lives <= 0) {
        g->lives = 0;
        g->over = true;
        return PICCO_HOP_EV_DIED | PICCO_HOP_EV_OVER;
    }
    picco_hop_respawn(g);
    return PICCO_HOP_EV_DIED;
}

/* Hazard check for the frog's current cell (centre). */
static inline int picco_hop_hazard(picco_hop_t *g)
{
    int centre = g->col16 + 8;
    if (picco_hop_vehicle_at(g, g->row, centre))
        return picco_hop_die(g);
    if (picco_hop_is_river(g->row) &&
        !picco_hop_log_at(g, g->row, centre))
        return picco_hop_die(g);
    return 0;
}

static inline int picco_hop_move(picco_hop_t *g, int dx, int dy)
{
    if (g->over) return 0;
    int col = g->col16 + dx * 16;
    if (col < 0) col = 0;
    if (col > (PICCO_HOP_COLS - 1) * 16) col = (PICCO_HOP_COLS - 1) * 16;
    int row = g->row + dy;
    if (row < 0) row = 0;
    if (row > PICCO_HOP_ROWS - 1) row = PICCO_HOP_ROWS - 1;
    if (col == g->col16 && row == g->row) return 0;
    g->col16 = col;
    g->row = row;
    int ev = PICCO_HOP_EV_HOP;
    if (row < g->furthest) {
        g->score += 10 * (g->furthest - row);
        g->furthest = row;
    }
    if (row == 0) {
        int frog_col = (g->col16 + 8) / 16;
        for (int i = 0; i < PICCO_HOP_BAYS; i++) {
            if (frog_col == picco_hop_bay_col(i)) {
                if (g->bays & (1 << i)) return ev | picco_hop_die(g);
                g->bays |= 1 << i;
                g->score += 100 + g->time_left / 4;
                ev |= PICCO_HOP_EV_BAY;
                if (g->bays == (1 << PICCO_HOP_BAYS) - 1) {
                    g->score += 500;
                    g->level++;
                    g->bays = 0;
                    ev |= PICCO_HOP_EV_LEVEL;
                }
                picco_hop_respawn(g);
                return ev;
            }
        }
        return ev | picco_hop_die(g);   /* hedge */
    }
    return ev | picco_hop_hazard(g);
}

static inline int picco_hop_tick(picco_hop_t *g)
{
    if (g->over) return 0;
    g->tick++;
    if (--g->time_left <= 0) return picco_hop_die(g);
    if (picco_hop_is_river(g->row)) {
        /* Logs moved with this tick; if one is still under the
         * frog, it carries him by the same step. */
        if (!picco_hop_log_at(g, g->row, g->col16 + 8))
            return picco_hop_die(g);
        g->col16 += picco_hop_lane_speed(g, g->row);
        if (picco_hop_off_board(g->col16 + 8) ||
            g->col16 < -8 || g->col16 > (PICCO_HOP_COLS - 1) * 16 + 8)
            return picco_hop_die(g);
        return 0;
    }
    if (picco_hop_vehicle_at(g, g->row, g->col16 + 8))
        return picco_hop_die(g);
    return 0;
}

/* ─── Save pack/unpack (versioned, checksummed, range-checked) ──
 * Same pattern as Barrel Climb / Bubble Trap: the hub page owns
 * the NVS blob, this stays pure and host-tested. tick+seed ride
 * along so lane phases resume exactly where they left off.
 * Unpack leaves *g untouched on any corruption (caller fresh). */
#define PICCO_HOP_SAVE_VER 1
static inline uint32_t picco_hop_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}
static inline void picco_hop_put32(uint8_t *p, int32_t v)
{
    uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)u; p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16); p[3] = (uint8_t)(u >> 24);
}
static inline int32_t picco_hop_get32(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                 ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return (int32_t)u;
}
/* Layout: ver, 11 i32 fields (tick/seed as i32), fnv. */
#define PICCO_HOP_SAVE_LEN (1 + 11 * 4 + 4)
static inline int picco_hop_pack(const picco_hop_t *g,
                                 uint8_t *buf, int cap)
{
    if (!g || !buf || cap < PICCO_HOP_SAVE_LEN) return -1;
    buf[0] = PICCO_HOP_SAVE_VER;
    int32_t f[11] = { g->col16, g->row, g->lives, g->score,
        g->level, g->bays, g->time_left, g->furthest,
        (int32_t)g->tick, (int32_t)g->seed, g->over ? 1 : 0 };
    for (int i = 0; i < 11; i++) picco_hop_put32(buf + 1 + i * 4, f[i]);
    picco_hop_put32(buf + 1 + 11 * 4,
                    (int32_t)picco_hop_fnv(buf, 1 + 11 * 4));
    return PICCO_HOP_SAVE_LEN;
}
static inline bool picco_hop_unpack(picco_hop_t *g,
                                    const uint8_t *buf, int len)
{
    if (!g || !buf || len != PICCO_HOP_SAVE_LEN ||
        buf[0] != PICCO_HOP_SAVE_VER)
        return false;
    int o = PICCO_HOP_SAVE_LEN - 4;
    if ((uint32_t)picco_hop_get32(buf + o) != picco_hop_fnv(buf, o))
        return false;
    picco_hop_t t;
    memset(&t, 0, sizeof(t));
    int32_t f[11];
    for (int i = 0; i < 11; i++) f[i] = picco_hop_get32(buf + 1 + i * 4);
    t.col16 = f[0]; t.row = f[1]; t.lives = f[2]; t.score = f[3];
    t.level = f[4]; t.bays = f[5]; t.time_left = f[6];
    t.furthest = f[7]; t.tick = (uint32_t)f[8];
    t.seed = (uint32_t)f[9]; t.over = f[10] != 0;
    if (f[10] != 0 && f[10] != 1) return false;
    /* A log can carry the frog half a cell past either bank edge
     * before the off-board death check fires. */
    if (t.col16 < -8 || t.col16 > (PICCO_HOP_COLS - 1) * 16 + 8)
        return false;
    if (t.row < 0 || t.row >= PICCO_HOP_ROWS) return false;
    if (t.lives < 0 || t.lives > 9) return false;
    if (t.over != (t.lives == 0)) return false;
    if (t.score < 0 || t.score > 100000000) return false;
    if (t.level < 1 || t.level > 999) return false;
    if (t.bays < 0 || t.bays >= (1 << PICCO_HOP_BAYS)) return false;
    if (t.time_left < 1 || t.time_left > PICCO_HOP_TIME_TICKS)
        return false;
    if (t.furthest < 0 || t.furthest >= PICCO_HOP_ROWS) return false;
    if (t.furthest > t.row) return false;
    if (!t.seed) t.seed = 1;
    *g = t;
    return true;
}

#endif
