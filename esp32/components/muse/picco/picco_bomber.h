/* Bomber — pure game logic (Harry's bomber-grid pick, generic
 * name/art: dash drops bombs in a pillar maze, blasts breakable
 * blocks to find powerups and the exit door, clears wandering
 * critters, then steps through the door). Positions in 1/16-cell
 * units, entity pos is its centre. One tick is the UI beat
 * (~280 ms); a tapped direction keeps walking until a wall or a
 * second tap of the same direction (e-ink friendly, no holding).
 * No allocation, no I/O: host-tested. */
#ifndef PICCO_BOMBER_H
#define PICCO_BOMBER_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PICCO_BOMBER_COLS 13
#define PICCO_BOMBER_ROWS 11
#define PICCO_BOMBER_CELLS (PICCO_BOMBER_COLS * PICCO_BOMBER_ROWS)
#define PICCO_BOMBER_ENEMIES 8
#define PICCO_BOMBER_BOMBS 6
#define PICCO_BOMBER_FUSE 9        /* ticks, ~2.5 s, telegraphed */
#define PICCO_BOMBER_FLAME_T 3     /* ticks flames stay lethal */

enum {
    PICCO_BOMBER_EV_MOVE = 1,
    PICCO_BOMBER_EV_BOMB = 2,
    PICCO_BOMBER_EV_BLAST = 4,
    PICCO_BOMBER_EV_BLOCK = 8,
    PICCO_BOMBER_EV_POWER = 16,
    PICCO_BOMBER_EV_KILL = 32,
    PICCO_BOMBER_EV_DIED = 64,
    PICCO_BOMBER_EV_LEVEL = 128,
    PICCO_BOMBER_EV_OVER = 256,
    PICCO_BOMBER_EV_DOOR = 512,    /* door revealed / unlocked */
};
enum { PICCO_BOMBER_UP = 0, PICCO_BOMBER_DOWN = 1,
       PICCO_BOMBER_LEFT = 2, PICCO_BOMBER_RIGHT = 3 };
enum { PICCO_BOMBER_EMPTY = 0, PICCO_BOMBER_PILLAR = 1,
       PICCO_BOMBER_BLOCK = 2 };
enum { PICCO_BOMBER_POW_NONE = 0, PICCO_BOMBER_POW_BOMB = 1,
       PICCO_BOMBER_POW_FIRE = 2, PICCO_BOMBER_POW_SPEED = 3,
       PICCO_BOMBER_POW_LIFE = 4 };

typedef struct {
    bool active;
    int x16, y16;       /* centre */
    int dir;            /* PICCO_BOMBER_* */
    int kind;           /* 0 slow, 1 faster, 2 fastest */
} picco_bomber_enemy_t;

typedef struct {
    bool active;
    int x, y;           /* cell */
    int fuse;           /* ticks to detonation */
    int fire;           /* blast reach when dropped */
} picco_bomber_bomb_t;

typedef struct {
    uint8_t cells[PICCO_BOMBER_CELLS];
    uint8_t power[PICCO_BOMBER_CELLS];   /* hidden under blocks */
    uint8_t flame[PICCO_BOMBER_CELLS];   /* ticks of flame left */
    int x16, y16;       /* player centre */
    int dir;            /* facing / walking direction */
    bool moving;
    int invuln;         /* ticks of post-respawn safety */
    int max_bombs;      /* 1..PICCO_BOMBER_BOMBS */
    int fire;           /* blast reach 2..6 */
    int speed;          /* 0..2, step 8/11/14 per tick */
    int lives;
    int score;
    int level;
    int door_x, door_y;
    bool door_open;     /* block over the door blasted away */
    uint32_t rng;
    uint32_t tick;
    bool over;
    picco_bomber_enemy_t enemies[PICCO_BOMBER_ENEMIES];
    picco_bomber_bomb_t bombs[PICCO_BOMBER_BOMBS];
} picco_bomber_t;

static inline uint32_t picco_bomber_rand(picco_bomber_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}
static inline int picco_bomber_idx(int x, int y)
{
    return y * PICCO_BOMBER_COLS + x;
}
static inline bool picco_bomber_in(int x, int y)
{
    return x >= 0 && x < PICCO_BOMBER_COLS &&
           y >= 0 && y < PICCO_BOMBER_ROWS;
}
static inline int picco_bomber_enemies_left(const picco_bomber_t *g)
{
    int n = 0;
    for (int i = 0; i < PICCO_BOMBER_ENEMIES; i++)
        if (g->enemies[i].active) n++;
    return n;
}
static inline int picco_bomber_bombs_out(const picco_bomber_t *g)
{
    int n = 0;
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++)
        if (g->bombs[i].active) n++;
    return n;
}
/* A cell dash/critters may stand in. Bombs are solid once you
 * have left their cell (pass-through while overlapping). */
static inline bool picco_bomber_walkable(const picco_bomber_t *g,
                                         int x, int y, int from_x16,
                                         int from_y16)
{
    if (!picco_bomber_in(x, y)) return false;
    if (g->cells[picco_bomber_idx(x, y)] != PICCO_BOMBER_EMPTY)
        return false;
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++) {
        const picco_bomber_bomb_t *b = &g->bombs[i];
        if (b->active && b->x == x && b->y == y &&
            !(from_x16 / 16 == x && from_y16 / 16 == y))
            return false;
    }
    return true;
}

static inline void picco_bomber_gen_level(picco_bomber_t *g)
{
    memset(g->cells, 0, sizeof(g->cells));
    memset(g->power, 0, sizeof(g->power));
    memset(g->flame, 0, sizeof(g->flame));
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++)
        g->bombs[i].active = false;
    for (int i = 0; i < PICCO_BOMBER_ENEMIES; i++)
        g->enemies[i].active = false;
    for (int y = 0; y < PICCO_BOMBER_ROWS; y++)
        for (int x = 0; x < PICCO_BOMBER_COLS; x++)
            if (x == 0 || y == 0 || x == PICCO_BOMBER_COLS - 1 ||
                y == PICCO_BOMBER_ROWS - 1 ||
                (x % 2 == 0 && y % 2 == 0))
                g->cells[picco_bomber_idx(x, y)] = PICCO_BOMBER_PILLAR;
    /* Enemy spawn corners (far from dash at 1,1), cleared below. */
    static const int8_t spawns[PICCO_BOMBER_ENEMIES][2] = {
        {11, 1}, {1, 9}, {11, 9}, {11, 5},
        {5, 9}, {7, 1}, {1, 5}, {7, 9},
    };
    int n_en = 3 + g->level;
    if (n_en > PICCO_BOMBER_ENEMIES) n_en = PICCO_BOMBER_ENEMIES;
    /* Breakable blocks ~55% of free cells, never on spawn lanes. */
    for (int y = 1; y < PICCO_BOMBER_ROWS - 1; y++)
        for (int x = 1; x < PICCO_BOMBER_COLS - 1; x++) {
            int i = picco_bomber_idx(x, y);
            if (g->cells[i] != PICCO_BOMBER_EMPTY) continue;
            if ((x <= 2 && y == 1) || (x == 1 && y <= 2)) continue;
            bool spawn = false;
            for (int e = 0; e < n_en; e++)
                if (spawns[e][0] == x && spawns[e][1] == y)
                    spawn = true;
            if (spawn) continue;
            if (picco_bomber_rand(g) % 100 < 55)
                g->cells[i] = PICCO_BOMBER_BLOCK;
        }
    /* Door + powerups under random blocks (door far half). */
    int blocks[PICCO_BOMBER_CELLS], nb = 0;
    for (int y = 1; y < PICCO_BOMBER_ROWS - 1; y++)
        for (int x = 1; x < PICCO_BOMBER_COLS - 1; x++) {
            int i = picco_bomber_idx(x, y);
            if (g->cells[i] == PICCO_BOMBER_BLOCK && x + y >= 8)
                blocks[nb++] = i;
        }
    if (nb == 0) {                  /* cannot happen at 55%, be safe */
        g->cells[picco_bomber_idx(11, 9)] = PICCO_BOMBER_BLOCK;
        blocks[nb++] = picco_bomber_idx(11, 9);
    }
    int di = blocks[picco_bomber_rand(g) % (uint32_t)nb];
    g->door_x = di % PICCO_BOMBER_COLS;
    g->door_y = di / PICCO_BOMBER_COLS;
    g->door_open = false;
    static const uint8_t pows[4] = {PICCO_BOMBER_POW_BOMB,
        PICCO_BOMBER_POW_FIRE, PICCO_BOMBER_POW_SPEED,
        PICCO_BOMBER_POW_LIFE};
    int n_pow = g->level >= 3 ? 4 : 3;
    for (int p = 0; p < n_pow; p++) {
        for (int tries = 0; tries < 40; tries++) {
            int i = blocks[picco_bomber_rand(g) % (uint32_t)nb];
            if (i != di && g->power[i] == PICCO_BOMBER_POW_NONE) {
                g->power[i] = pows[p];
                break;
            }
        }
    }
    for (int e = 0; e < n_en; e++) {
        picco_bomber_enemy_t *en = &g->enemies[e];
        en->active = true;
        en->x16 = spawns[e][0] * 16 + 8;
        en->y16 = spawns[e][1] * 16 + 8;
        en->dir = (int)(picco_bomber_rand(g) % 4);
        int kind = (g->level - 1) / 2 + (e % 2);
        en->kind = kind > 2 ? 2 : kind;
    }
    g->x16 = 1 * 16 + 8;
    g->y16 = 1 * 16 + 8;
    g->dir = PICCO_BOMBER_RIGHT;
    g->moving = false;
    g->invuln = 8;
}

static inline void picco_bomber_init(picco_bomber_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0xB04B3u;
    g->lives = 3;
    g->level = 1;
    g->max_bombs = 1;
    g->fire = 2;
    g->speed = 0;
    picco_bomber_gen_level(g);
    g->invuln = 0;
}

/* One step of `step` 1/16-cells in dir, axis-aligned, snapping
 * the cross axis toward the lane centre so corners turn cleanly.
 * Returns true if the centre moved. */
static inline bool picco_bomber_step(const picco_bomber_t *g,
                                     int *x16, int *y16, int dir,
                                     int step)
{
    static const int8_t dx[4] = {0, 0, -1, 1};
    static const int8_t dy[4] = {-1, 1, 0, 0};
    int nx = *x16 + dx[dir] * step;
    int ny = *y16 + dy[dir] * step;
    /* Snap cross axis to lane centre when close. */
    if (dx[dir] != 0) {
        int centre = (*y16 / 16) * 16 + 8;
        if (ny < centre) ny = ny + step > centre ? centre : ny + step;
        else if (ny > centre)
            ny = ny - step < centre ? centre : ny - step;
    } else {
        int centre = (*x16 / 16) * 16 + 8;
        if (nx < centre) nx = nx + step > centre ? centre : nx + step;
        else if (nx > centre)
            nx = nx - step < centre ? centre : nx - step;
    }
    /* The leading edge cell must be walkable; centre may enter it
     * only while the whole body (radius 6) fits the lane. */
    int lead_x = (nx + dx[dir] * 6) / 16;
    int lead_y = (ny + dy[dir] * 6) / 16;
    if (!picco_bomber_walkable(g, lead_x, lead_y, *x16, *y16)) {
        /* Slide up to the wall: centre stops 6 short of the cell. */
        if (dx[dir] > 0) nx = lead_x * 16 - 7;
        if (dx[dir] < 0) nx = (lead_x + 1) * 16 + 6;
        if (dy[dir] > 0) ny = lead_y * 16 - 7;
        if (dy[dir] < 0) ny = (lead_y + 1) * 16 + 6;
        if (nx == *x16 && ny == *y16) return false;
        /* Only accept the slide if it still moves forward. */
        if (dx[dir] > 0 && nx < *x16) return false;
        if (dx[dir] < 0 && nx > *x16) return false;
        if (dy[dir] > 0 && ny < *y16) return false;
        if (dy[dir] < 0 && ny > *y16) return false;
    }
    if (nx == *x16 && ny == *y16) return false;
    *x16 = nx; *y16 = ny;
    return true;
}

static inline int picco_bomber_player_step(const picco_bomber_t *g)
{
    return 8 + g->speed * 3;        /* 8 / 11 / 14 */
}

/* Tap a direction: face + step now, keep walking on ticks.
 * Tapping the current walking direction stops. */
static inline int picco_bomber_dir(picco_bomber_t *g, int dir)
{
    if (g->over || dir < 0 || dir > 3) return 0;
    if (g->moving && g->dir == dir) {
        g->moving = false;
        return PICCO_BOMBER_EV_MOVE;
    }
    g->dir = dir;
    g->moving = true;
    picco_bomber_step(g, &g->x16, &g->y16, dir,
                      picco_bomber_player_step(g));
    return PICCO_BOMBER_EV_MOVE;
}

static inline int picco_bomber_bomb(picco_bomber_t *g)
{
    if (g->over) return 0;
    int cx = g->x16 / 16, cy = g->y16 / 16;
    if (picco_bomber_bombs_out(g) >= g->max_bombs) return 0;
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++) {
        picco_bomber_bomb_t *b = &g->bombs[i];
        if (b->active && b->x == cx && b->y == cy) return 0;
    }
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++) {
        picco_bomber_bomb_t *b = &g->bombs[i];
        if (!b->active) {
            b->active = true;
            b->x = cx; b->y = cy;
            b->fuse = PICCO_BOMBER_FUSE;
            b->fire = g->fire;
            return PICCO_BOMBER_EV_BOMB;
        }
    }
    return 0;
}

/* Detonate bomb i, chaining any bomb caught in the blast. */
static inline int picco_bomber_detonate(picco_bomber_t *g, int i)
{
    static const int8_t dx[4] = {0, 0, -1, 1};
    static const int8_t dy[4] = {-1, 1, 0, 0};
    picco_bomber_bomb_t *b = &g->bombs[i];
    if (!b->active) return 0;
    b->active = false;
    int ev = PICCO_BOMBER_EV_BLAST;
    g->flame[picco_bomber_idx(b->x, b->y)] = PICCO_BOMBER_FLAME_T;
    for (int d = 0; d < 4; d++) {
        for (int r = 1; r <= b->fire; r++) {
            int x = b->x + dx[d] * r, y = b->y + dy[d] * r;
            if (!picco_bomber_in(x, y)) break;
            int ci = picco_bomber_idx(x, y);
            if (g->cells[ci] == PICCO_BOMBER_PILLAR) break;
            g->flame[ci] = PICCO_BOMBER_FLAME_T;
            if (g->cells[ci] == PICCO_BOMBER_BLOCK) {
                g->cells[ci] = PICCO_BOMBER_EMPTY;
                g->score += 10;
                ev |= PICCO_BOMBER_EV_BLOCK;
                if (x == g->door_x && y == g->door_y && !g->door_open) {
                    g->door_open = true;
                    ev |= PICCO_BOMBER_EV_DOOR;
                }
                break;              /* block absorbs the blast */
            }
            /* Revealed powerup in flame burns up (door is safe). */
            if (g->power[ci] != PICCO_BOMBER_POW_NONE &&
                !(x == g->door_x && y == g->door_y))
                g->power[ci] = PICCO_BOMBER_POW_NONE;
        }
    }
    /* Chain: any live bomb standing in flame goes off now. */
    for (int j = 0; j < PICCO_BOMBER_BOMBS; j++) {
        picco_bomber_bomb_t *o = &g->bombs[j];
        if (o->active &&
            g->flame[picco_bomber_idx(o->x, o->y)] > 0)
            ev |= picco_bomber_detonate(g, j);
    }
    return ev;
}

static inline int picco_bomber_die(picco_bomber_t *g)
{
    g->lives--;
    if (g->lives <= 0) {
        g->lives = 0;
        g->over = true;
        g->moving = false;
        return PICCO_BOMBER_EV_DIED | PICCO_BOMBER_EV_OVER;
    }
    g->x16 = 1 * 16 + 8;
    g->y16 = 1 * 16 + 8;
    g->moving = false;
    g->invuln = 12;
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++)
        g->bombs[i].active = false;
    memset(g->flame, 0, sizeof(g->flame));
    return PICCO_BOMBER_EV_DIED;
}

static inline int picco_bomber_tick(picco_bomber_t *g)
{
    if (g->over) return 0;
    int ev = 0;
    g->tick++;
    if (g->invuln > 0) g->invuln--;
    for (int i = 0; i < PICCO_BOMBER_CELLS; i++)
        if (g->flame[i] > 0) g->flame[i]--;

    /* Player keeps walking the tapped direction. */
    if (g->moving) {
        if (picco_bomber_step(g, &g->x16, &g->y16, g->dir,
                              picco_bomber_player_step(g)))
            ev |= PICCO_BOMBER_EV_MOVE;
    }
    /* Critters wander: at a lane centre, sometimes pick a new
     * walkable direction; blocked means turn around / re-pick. */
    for (int i = 0; i < PICCO_BOMBER_ENEMIES; i++) {
        picco_bomber_enemy_t *e = &g->enemies[i];
        if (!e->active) continue;
        int step = 4 + e->kind * 2;         /* 4 / 6 / 8 */
        bool centred = (e->x16 % 16 == 8) && (e->y16 % 16 == 8);
        if (centred && picco_bomber_rand(g) % 3 == 0) {
            int start = (int)(picco_bomber_rand(g) % 4);
            for (int k = 0; k < 4; k++) {
                int d = (start + k) % 4;
                static const int8_t dx[4] = {0, 0, -1, 1};
                static const int8_t dy[4] = {-1, 1, 0, 0};
                if (picco_bomber_walkable(g, e->x16 / 16 + dx[d],
                                          e->y16 / 16 + dy[d],
                                          e->x16, e->y16)) {
                    e->dir = d;
                    break;
                }
            }
        }
        if (!picco_bomber_step(g, &e->x16, &e->y16, e->dir, step)) {
            /* Blocked: re-pick any walkable direction. */
            int start = (int)(picco_bomber_rand(g) % 4);
            for (int k = 0; k < 4; k++) {
                int d = (start + k) % 4;
                static const int8_t dx[4] = {0, 0, -1, 1};
                static const int8_t dy[4] = {-1, 1, 0, 0};
                if (picco_bomber_walkable(g, e->x16 / 16 + dx[d],
                                          e->y16 / 16 + dy[d],
                                          e->x16, e->y16)) {
                    e->dir = d;
                    break;
                }
            }
        }
    }
    /* Bomb fuses. */
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++) {
        picco_bomber_bomb_t *b = &g->bombs[i];
        if (!b->active) continue;
        if (--b->fuse <= 0) ev |= picco_bomber_detonate(g, i);
    }
    /* Flames kill critters. */
    for (int i = 0; i < PICCO_BOMBER_ENEMIES; i++) {
        picco_bomber_enemy_t *e = &g->enemies[i];
        if (!e->active) continue;
        if (g->flame[picco_bomber_idx(e->x16 / 16, e->y16 / 16)] > 0) {
            e->active = false;
            g->score += 200;
            ev |= PICCO_BOMBER_EV_KILL;
            if (picco_bomber_enemies_left(g) == 0 && g->door_open)
                ev |= PICCO_BOMBER_EV_DOOR;
        }
    }
    /* Powerup pickup (revealed = cell no longer a block). */
    {
        int ci = picco_bomber_idx(g->x16 / 16, g->y16 / 16);
        if (g->cells[ci] == PICCO_BOMBER_EMPTY &&
            g->power[ci] != PICCO_BOMBER_POW_NONE) {
            int p = g->power[ci];
            g->power[ci] = PICCO_BOMBER_POW_NONE;
            if (p == PICCO_BOMBER_POW_BOMB &&
                g->max_bombs < PICCO_BOMBER_BOMBS) g->max_bombs++;
            else if (p == PICCO_BOMBER_POW_FIRE && g->fire < 6)
                g->fire++;
            else if (p == PICCO_BOMBER_POW_SPEED && g->speed < 2)
                g->speed++;
            else if (p == PICCO_BOMBER_POW_LIFE && g->lives < 9)
                g->lives++;
            g->score += 100;
            ev |= PICCO_BOMBER_EV_POWER;
        }
    }
    /* Door: open + critters cleared + dash steps in. */
    if (g->door_open && picco_bomber_enemies_left(g) == 0 &&
        g->x16 / 16 == g->door_x && g->y16 / 16 == g->door_y) {
        g->score += 1000;
        g->level++;
        if (g->level % 3 == 0 && g->lives < 9) g->lives++;
        picco_bomber_gen_level(g);
        return ev | PICCO_BOMBER_EV_LEVEL;
    }
    /* Player death: flame or critter touch. */
    if (g->invuln == 0) {
        bool dead =
            g->flame[picco_bomber_idx(g->x16 / 16, g->y16 / 16)] > 0;
        if (!dead)
            for (int i = 0; i < PICCO_BOMBER_ENEMIES; i++) {
                const picco_bomber_enemy_t *e = &g->enemies[i];
                if (!e->active) continue;
                int ddx = e->x16 - g->x16, ddy = e->y16 - g->y16;
                if (ddx * ddx + ddy * ddy < 12 * 12) { dead = true; break; }
            }
        if (dead) ev |= picco_bomber_die(g);
    }
    return ev;
}

/* ─── Save pack/unpack (versioned, FNV-checksummed) ───────────── */
#define PICCO_BOMBER_SAVE_LEN 768
static inline void picco_bomber_put32(uint8_t *buf, int *o, uint32_t v)
{
    buf[(*o)++] = (uint8_t)v;
    buf[(*o)++] = (uint8_t)(v >> 8);
    buf[(*o)++] = (uint8_t)(v >> 16);
    buf[(*o)++] = (uint8_t)(v >> 24);
}
static inline uint32_t picco_bomber_get32(const uint8_t *buf, int *o)
{
    uint32_t v = (uint32_t)buf[*o] | ((uint32_t)buf[*o + 1] << 8) |
                 ((uint32_t)buf[*o + 2] << 16) |
                 ((uint32_t)buf[*o + 3] << 24);
    *o += 4;
    return v;
}
static inline int picco_bomber_pack(const picco_bomber_t *g,
                                    uint8_t *buf, int cap)
{
    int o = 0;
    if (cap < PICCO_BOMBER_SAVE_LEN) return 0;
    buf[o++] = 'B'; buf[o++] = 'M'; buf[o++] = 1; buf[o++] = 0;
    picco_bomber_put32(buf, &o, (uint32_t)g->x16);
    picco_bomber_put32(buf, &o, (uint32_t)g->y16);
    picco_bomber_put32(buf, &o, (uint32_t)g->score);
    picco_bomber_put32(buf, &o, g->rng);
    picco_bomber_put32(buf, &o, g->tick);
    buf[o++] = (uint8_t)g->dir;
    buf[o++] = g->moving ? 1 : 0;
    buf[o++] = (uint8_t)g->invuln;
    buf[o++] = (uint8_t)g->max_bombs;
    buf[o++] = (uint8_t)g->fire;
    buf[o++] = (uint8_t)g->speed;
    buf[o++] = (uint8_t)g->lives;
    buf[o++] = (uint8_t)g->level;
    buf[o++] = (uint8_t)g->door_x;
    buf[o++] = (uint8_t)g->door_y;
    buf[o++] = g->door_open ? 1 : 0;
    buf[o++] = g->over ? 1 : 0;
    memcpy(buf + o, g->cells, PICCO_BOMBER_CELLS);
    o += PICCO_BOMBER_CELLS;
    memcpy(buf + o, g->power, PICCO_BOMBER_CELLS);
    o += PICCO_BOMBER_CELLS;
    memcpy(buf + o, g->flame, PICCO_BOMBER_CELLS);
    o += PICCO_BOMBER_CELLS;
    for (int i = 0; i < PICCO_BOMBER_ENEMIES; i++) {
        const picco_bomber_enemy_t *e = &g->enemies[i];
        buf[o++] = e->active ? 1 : 0;
        buf[o++] = (uint8_t)e->dir;
        buf[o++] = (uint8_t)e->kind;
        buf[o++] = 0;
        picco_bomber_put32(buf, &o, (uint32_t)e->x16);
        picco_bomber_put32(buf, &o, (uint32_t)e->y16);
    }
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++) {
        const picco_bomber_bomb_t *b = &g->bombs[i];
        buf[o++] = b->active ? 1 : 0;
        buf[o++] = (uint8_t)b->x;
        buf[o++] = (uint8_t)b->y;
        buf[o++] = (uint8_t)b->fuse;
        buf[o++] = (uint8_t)b->fire;
    }
    uint32_t h = 2166136261u;
    for (int i = 0; i < o; i++) { h ^= buf[i]; h *= 16777619u; }
    picco_bomber_put32(buf, &o, h);
    return o;
}
static inline bool picco_bomber_unpack(picco_bomber_t *g,
                                       const uint8_t *buf, int len)
{
    if (len < 8 || buf[0] != 'B' || buf[1] != 'M' || buf[2] != 1)
        return false;
    uint32_t h = 2166136261u;
    for (int i = 0; i < len - 4; i++) { h ^= buf[i]; h *= 16777619u; }
    int co = len - 4;
    if (picco_bomber_get32(buf, &co) != h) return false;
    picco_bomber_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.x16 = (int)picco_bomber_get32(buf, &o);
    t.y16 = (int)picco_bomber_get32(buf, &o);
    t.score = (int)picco_bomber_get32(buf, &o);
    t.rng = picco_bomber_get32(buf, &o);
    t.tick = picco_bomber_get32(buf, &o);
    t.dir = buf[o++]; t.moving = buf[o++] != 0;
    t.invuln = buf[o++]; t.max_bombs = buf[o++];
    t.fire = buf[o++]; t.speed = buf[o++];
    t.lives = buf[o++]; t.level = buf[o++];
    t.door_x = buf[o++]; t.door_y = buf[o++];
    t.door_open = buf[o++] != 0; t.over = buf[o++] != 0;
    if (len != o + PICCO_BOMBER_CELLS * 3 +
               PICCO_BOMBER_ENEMIES * 12 + PICCO_BOMBER_BOMBS * 5 + 4)
        return false;
    memcpy(t.cells, buf + o, PICCO_BOMBER_CELLS);
    o += PICCO_BOMBER_CELLS;
    memcpy(t.power, buf + o, PICCO_BOMBER_CELLS);
    o += PICCO_BOMBER_CELLS;
    memcpy(t.flame, buf + o, PICCO_BOMBER_CELLS);
    o += PICCO_BOMBER_CELLS;
    for (int i = 0; i < PICCO_BOMBER_ENEMIES; i++) {
        picco_bomber_enemy_t *e = &t.enemies[i];
        e->active = buf[o++] != 0;
        e->dir = buf[o++]; e->kind = buf[o++]; o++;
        e->x16 = (int)picco_bomber_get32(buf, &o);
        e->y16 = (int)picco_bomber_get32(buf, &o);
        if (e->dir > 3 || e->kind > 2) return false;
        if (e->active &&
            (e->x16 < 0 || e->x16 >= PICCO_BOMBER_COLS * 16 ||
             e->y16 < 0 || e->y16 >= PICCO_BOMBER_ROWS * 16))
            return false;
    }
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++) {
        picco_bomber_bomb_t *b = &t.bombs[i];
        b->active = buf[o++] != 0;
        b->x = buf[o++]; b->y = buf[o++];
        b->fuse = buf[o++]; b->fire = buf[o++];
        if (b->active &&
            (!picco_bomber_in(b->x, b->y) || b->fuse > 99 ||
             b->fire < 1 || b->fire > 6))
            return false;
    }
    if (t.dir > 3 || t.invuln > 99 || t.max_bombs < 1 ||
        t.max_bombs > PICCO_BOMBER_BOMBS || t.fire < 1 || t.fire > 6 ||
        t.speed > 2 || t.lives > 9 || t.level < 1 || t.level > 99 ||
        t.score < 0 || t.score > 100000000 ||
        t.x16 < 0 || t.x16 >= PICCO_BOMBER_COLS * 16 ||
        t.y16 < 0 || t.y16 >= PICCO_BOMBER_ROWS * 16 ||
        !picco_bomber_in(t.door_x, t.door_y))
        return false;
    for (int i = 0; i < PICCO_BOMBER_CELLS; i++) {
        if (t.cells[i] > PICCO_BOMBER_BLOCK ||
            t.power[i] > PICCO_BOMBER_POW_LIFE ||
            t.flame[i] > PICCO_BOMBER_FLAME_T)
            return false;
    }
    if (t.cells[picco_bomber_idx(t.x16 / 16, t.y16 / 16)] ==
        PICCO_BOMBER_PILLAR)
        return false;
    *g = t;
    return true;
}

#endif /* PICCO_BOMBER_H */
