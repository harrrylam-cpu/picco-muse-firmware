/* Barrel Climb — pure game logic (Harry's ladder-climb pick,
 * generic name/art: dash climbs girders and ladders, dodging
 * rolling barrels to rescue his friend at the top). Six girder
 * floors, barrels roll with the slope, drop to the next girder
 * at the end (sometimes down a ladder), jump them for points.
 * Positions in 1/16-cell units; one tick is the UI beat
 * (~320 ms). No allocation, no I/O: host-tested. */
#ifndef PICCO_CLIMB_H
#define PICCO_CLIMB_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PICCO_CLIMB_COLS 16
#define PICCO_CLIMB_FLOORS 6
#define PICCO_CLIMB_BARRELS 10
#define PICCO_CLIMB_LADDERS 2      /* per floor gap */
#define PICCO_CLIMB_BONUS_TICKS 560 /* ~3 min at 320 ms */

enum {
    PICCO_CLIMB_EV_MOVE = 1,
    PICCO_CLIMB_EV_DIED = 2,
    PICCO_CLIMB_EV_JUMP_SCORE = 4,
    PICCO_CLIMB_EV_LEVEL = 8,
    PICCO_CLIMB_EV_OVER = 16,
};

typedef struct {
    bool active;
    int x16;
    int floor;
    int dir;        /* +1 right, -1 left */
    int state;      /* 0 rolling, 1 falling, 2 ladder-down */
    int state_t;    /* ticks left in state */
    bool scored;    /* jump-over points already paid */
} picco_climb_barrel_t;

typedef struct {
    int x16;            /* player x, 1/16 cells */
    int floor;          /* 0 top .. 5 bottom */
    int face;           /* -1 / +1 */
    int climbing;       /* 0 none, -1 up, +1 down */
    int climb_t;        /* ticks left climbing */
    int climb_from;     /* floor climbing away from */
    int jump;           /* ticks left airborne, 0 grounded */
    int lives;
    int score;
    int level;
    int bonus;          /* ticks left this life */
    int spawn_in;       /* ticks to next barrel */
    uint32_t rng;
    uint32_t tick;
    bool over;
    picco_climb_barrel_t barrels[PICCO_CLIMB_BARRELS];
} picco_climb_t;

/* Girders slope alternately: even floors roll right, odd left.
 * Top floor rolls away from the friend. */
static inline int picco_climb_floor_dir(int floor)
{
    return (floor % 2 == 0) ? 1 : -1;
}
static inline int picco_climb_goal_x(const picco_climb_t *g)
{
    (void)g;
    return 1;   /* friend waits top-left */
}
/* Ladder columns for the gap above `floor` (between floor and
 * floor+1), 0 <= floor < FLOORS-1. Fixed layout, offset by level
 * so each level feels different but always climbable. */
static inline int picco_climb_ladder_x(const picco_climb_t *g,
                                       int floor, int i)
{
    static const int base[PICCO_CLIMB_FLOORS - 1][PICCO_CLIMB_LADDERS] = {
        {4, 12}, {7, 13}, {3, 10}, {6, 14}, {5, 11},
    };
    if (floor < 0 || floor >= PICCO_CLIMB_FLOORS - 1) return -1;
    if (i < 0 || i >= PICCO_CLIMB_LADDERS) return -1;
    int x = base[floor][i] + ((g->level - 1) % 3) - 1;
    if (x < 1) x = 1;
    if (x > PICCO_CLIMB_COLS - 2) x = PICCO_CLIMB_COLS - 2;
    return x;
}

static inline uint32_t picco_climb_rand(picco_climb_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline int picco_climb_barrel_speed(const picco_climb_t *g)
{
    int s = 4 + (g->level - 1);          /* 16ths per tick */
    return s > 9 ? 9 : s;
}
static inline int picco_climb_spawn_gap(const picco_climb_t *g)
{
    int gap = 26 - (g->level - 1) * 3;   /* ticks between barrels */
    return gap < 10 ? 10 : gap;
}

static inline void picco_climb_respawn(picco_climb_t *g)
{
    g->x16 = 2 * 16;
    g->floor = PICCO_CLIMB_FLOORS - 1;
    g->face = 1;
    g->climbing = 0;
    g->jump = 0;
    g->bonus = PICCO_CLIMB_BONUS_TICKS;
    g->spawn_in = 8;
    for (int i = 0; i < PICCO_CLIMB_BARRELS; i++)
        g->barrels[i].active = false;
}

static inline void picco_climb_init(picco_climb_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0xC11BBu;
    g->lives = 3;
    g->level = 1;
    picco_climb_respawn(g);
}

static inline int picco_climb_move(picco_climb_t *g, int dir)
{
    if (g->over || g->climbing || dir == 0) return 0;
    g->face = dir > 0 ? 1 : -1;
    g->x16 += g->face * 8;
    if (g->x16 < 0) g->x16 = 0;
    if (g->x16 > (PICCO_CLIMB_COLS - 1) * 16)
        g->x16 = (PICCO_CLIMB_COLS - 1) * 16;
    return PICCO_CLIMB_EV_MOVE;
}

static inline int picco_climb_jump(picco_climb_t *g)
{
    if (g->over || g->climbing || g->jump) return 0;
    g->jump = 3;
    return PICCO_CLIMB_EV_MOVE;
}

/* Start climbing: dir -1 up (ladder in gap floor-1), +1 down
 * (gap floor). Must be within half a cell of a ladder. */
static inline int picco_climb_climb(picco_climb_t *g, int dir)
{
    if (g->over || g->climbing || g->jump) return 0;
    int gap = dir < 0 ? g->floor - 1 : g->floor;
    if (gap < 0 || gap >= PICCO_CLIMB_FLOORS - 1) return 0;
    for (int i = 0; i < PICCO_CLIMB_LADDERS; i++) {
        int lx = picco_climb_ladder_x(g, gap, i) * 16;
        int d = g->x16 - lx;
        if (d < 0) d = -d;
        if (d <= 8) {
            g->x16 = lx;
            g->climbing = dir < 0 ? -1 : 1;
            g->climb_from = g->floor;
            g->climb_t = 3;
            return PICCO_CLIMB_EV_MOVE;
        }
    }
    return 0;
}

static inline void picco_climb_spawn(picco_climb_t *g)
{
    for (int i = 0; i < PICCO_CLIMB_BARRELS; i++) {
        if (g->barrels[i].active) continue;
        picco_climb_barrel_t *b = &g->barrels[i];
        b->active = true;
        b->floor = 0;
        b->dir = picco_climb_floor_dir(0);
        b->x16 = b->dir > 0 ? 3 * 16 : (PICCO_CLIMB_COLS - 4) * 16;
        b->state = 0;
        b->state_t = 0;
        b->scored = false;
        return;
    }
}

static inline int picco_climb_die(picco_climb_t *g)
{
    g->lives--;
    if (g->lives <= 0) {
        g->lives = 0;
        g->over = true;
        return PICCO_CLIMB_EV_DIED | PICCO_CLIMB_EV_OVER;
    }
    picco_climb_respawn(g);
    return PICCO_CLIMB_EV_DIED;
}

static inline int picco_climb_tick(picco_climb_t *g)
{
    if (g->over) return 0;
    int ev = 0;
    g->tick++;

    /* Climbing progress. */
    if (g->climbing) {
        if (--g->climb_t <= 0) {
            g->floor = g->climb_from + g->climbing;
            g->climbing = 0;
            ev |= PICCO_CLIMB_EV_MOVE;
        }
    }
    /* Jump arc: drift in facing direction, land after 3 ticks.
     * Airborne through the landing tick for barrel checks. */
    bool airborne = g->jump > 0;
    if (g->jump) {
        g->x16 += g->face * 4;
        if (g->x16 < 0) g->x16 = 0;
        if (g->x16 > (PICCO_CLIMB_COLS - 1) * 16)
            g->x16 = (PICCO_CLIMB_COLS - 1) * 16;
        g->jump--;
    }

    /* Rescue: reach the friend on the top girder. */
    if (!g->climbing && g->floor == 0 &&
        g->x16 <= picco_climb_goal_x(g) * 16 + 8) {
        g->score += 500 + g->bonus / 4;
        g->level++;
        if (g->level % 3 == 0 && g->lives < 5) g->lives++;
        picco_climb_respawn(g);
        return ev | PICCO_CLIMB_EV_LEVEL;
    }

    /* Bonus timer. */
    if (--g->bonus <= 0) return ev | picco_climb_die(g);

    /* Spawning. */
    if (--g->spawn_in <= 0) {
        picco_climb_spawn(g);
        g->spawn_in = picco_climb_spawn_gap(g);
    }

    /* Barrels. */
    int speed = picco_climb_barrel_speed(g);
    for (int i = 0; i < PICCO_CLIMB_BARRELS; i++) {
        picco_climb_barrel_t *b = &g->barrels[i];
        if (!b->active) continue;
        if (b->state == 1 || b->state == 2) {   /* falling / ladder */
            if (--b->state_t <= 0) {
                b->floor++;
                b->state = 0;
                b->dir = picco_climb_floor_dir(b->floor);
                b->scored = false;
            }
            continue;
        }
        b->x16 += b->dir * speed;
        /* Ladder drop: sometimes a barrel takes a ladder down. */
        if (b->floor < PICCO_CLIMB_FLOORS - 1) {
            for (int li = 0; li < PICCO_CLIMB_LADDERS; li++) {
                int lx = picco_climb_ladder_x(g, b->floor, li) * 16;
                int d = b->x16 - lx;
                if (d < 0) d = -d;
                if (d < speed && (picco_climb_rand(g) % 4) == 0) {
                    b->x16 = lx;
                    b->state = 2;
                    b->state_t = 3;
                    break;
                }
            }
            if (b->state) continue;
        }
        /* Girder end: fall to next floor, or roll off the bottom. */
        if (b->x16 < 0 || b->x16 > (PICCO_CLIMB_COLS - 1) * 16) {
            if (b->floor >= PICCO_CLIMB_FLOORS - 1) {
                b->active = false;
                continue;
            }
            b->x16 = b->x16 < 0 ? 0 : (PICCO_CLIMB_COLS - 1) * 16;
            b->state = 1;
            b->state_t = 2;
            continue;
        }
        /* Player interaction (same floor, grounded or jumping). */
        if (!g->climbing && b->floor == g->floor) {
            int d = b->x16 - g->x16;
            if (d < 0) d = -d;
            if (airborne) {
                if (d <= 12 && !b->scored) {
                    b->scored = true;
                    g->score += 100;
                    ev |= PICCO_CLIMB_EV_JUMP_SCORE;
                }
            } else if (d <= 9) {
                return ev | picco_climb_die(g);
            }
        }
    }
    return ev;
}

/* ─── Save pack/unpack (versioned, checksummed, range-checked) ── */
#define PICCO_CLIMB_SAVE_VER 1
static inline uint32_t picco_climb_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}
static inline void picco_climb_put32(uint8_t *p, int32_t v)
{
    uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)u; p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16); p[3] = (uint8_t)(u >> 24);
}
static inline int32_t picco_climb_get32(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                 ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return (int32_t)u;
}
/* Layout: ver, then 13 i32 fields, barrels 10 x 6 i32, fnv. */
#define PICCO_CLIMB_SAVE_LEN (1 + 13 * 4 + PICCO_CLIMB_BARRELS * 6 * 4 + 4)
static inline int picco_climb_pack(const picco_climb_t *g,
                                   uint8_t *buf, int cap)
{
    if (cap < PICCO_CLIMB_SAVE_LEN) return -1;
    buf[0] = PICCO_CLIMB_SAVE_VER;
    int32_t f[13] = { g->x16, g->floor, g->face, g->climbing,
        g->climb_t, g->climb_from, g->jump, g->lives, g->score,
        g->level, g->bonus, g->spawn_in, g->over ? 1 : 0 };
    for (int i = 0; i < 13; i++) picco_climb_put32(buf + 1 + i * 4, f[i]);
    int o = 1 + 13 * 4;
    for (int i = 0; i < PICCO_CLIMB_BARRELS; i++) {
        const picco_climb_barrel_t *b = &g->barrels[i];
        int32_t bf[6] = { b->active ? 1 : 0, b->x16, b->floor,
                          b->dir, b->state, b->state_t };
        for (int j = 0; j < 6; j++)
            picco_climb_put32(buf + o + (i * 6 + j) * 4, bf[j]);
    }
    o += PICCO_CLIMB_BARRELS * 6 * 4;
    picco_climb_put32(buf + o, (int32_t)picco_climb_fnv(buf, o));
    return PICCO_CLIMB_SAVE_LEN;
}
static inline bool picco_climb_unpack(picco_climb_t *g,
                                      const uint8_t *buf, int len)
{
    if (len != PICCO_CLIMB_SAVE_LEN || buf[0] != PICCO_CLIMB_SAVE_VER)
        return false;
    int o = PICCO_CLIMB_SAVE_LEN - 4;
    if ((uint32_t)picco_climb_get32(buf + o) != picco_climb_fnv(buf, o))
        return false;
    picco_climb_t t;
    memset(&t, 0, sizeof(t));
    int32_t f[13];
    for (int i = 0; i < 13; i++) f[i] = picco_climb_get32(buf + 1 + i * 4);
    t.x16 = f[0]; t.floor = f[1]; t.face = f[2]; t.climbing = f[3];
    t.climb_t = f[4]; t.climb_from = f[5]; t.jump = f[6];
    t.lives = f[7]; t.score = f[8]; t.level = f[9]; t.bonus = f[10];
    t.spawn_in = f[11]; t.over = f[12] != 0;
    if (t.x16 < 0 || t.x16 >= PICCO_CLIMB_COLS * 16) return false;
    if (t.floor < 0 || t.floor >= PICCO_CLIMB_FLOORS) return false;
    if (t.face != -1 && t.face != 1) return false;
    if (t.climbing < -1 || t.climbing > 1) return false;
    if (t.climb_t < 0 || t.climb_t > 10) return false;
    if (t.climb_from < 0 || t.climb_from >= PICCO_CLIMB_FLOORS)
        return false;
    if (t.jump < 0 || t.jump > 10) return false;
    if (t.lives < 0 || t.lives > 9) return false;
    if (t.score < 0 || t.score > 100000000) return false;
    if (t.level < 1 || t.level > 999) return false;
    if (t.bonus < 0 || t.bonus > PICCO_CLIMB_BONUS_TICKS) return false;
    if (t.spawn_in < 0 || t.spawn_in > 100000) return false;
    int bo = 1 + 13 * 4;
    for (int i = 0; i < PICCO_CLIMB_BARRELS; i++) {
        picco_climb_barrel_t *b = &t.barrels[i];
        int32_t bf[6];
        for (int j = 0; j < 6; j++)
            bf[j] = picco_climb_get32(buf + bo + (i * 6 + j) * 4);
        b->active = bf[0] != 0; b->x16 = bf[1]; b->floor = bf[2];
        b->dir = bf[3]; b->state = bf[4]; b->state_t = bf[5];
        if (b->x16 < 0 || b->x16 >= PICCO_CLIMB_COLS * 16) return false;
        if (b->floor < 0 || b->floor >= PICCO_CLIMB_FLOORS) return false;
        if (b->dir < -1 || b->dir > 1) return false;
        if (b->active && b->dir == 0) return false;
        if (b->state < 0 || b->state > 2) return false;
        if (b->state_t < 0 || b->state_t > 10) return false;
    }
    t.rng = 0xC11BBu ^ (uint32_t)t.score ^ ((uint32_t)t.level << 16);
    *g = t;
    return true;
}

#endif
