/* Bubble Trap — pure game logic (Harry's bubble-trap pick,
 * generic name/art: dash hops one-way platforms, blows bubbles
 * that trap wandering critters, pops the bubble to defeat them
 * and grab the fruit that drops). Positions in 1/16-cell units,
 * y grows downward, entity y is its feet. One tick is the UI
 * beat (~300 ms). No allocation, no I/O: host-tested. */
#ifndef PICCO_BUBBLE_H
#define PICCO_BUBBLE_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PICCO_BUBBLE_COLS 16
#define PICCO_BUBBLE_ROWS 12
#define PICCO_BUBBLE_ENEMIES 6
#define PICCO_BUBBLE_BUBBLES 6
#define PICCO_BUBBLE_FRUITS 6
#define PICCO_BUBBLE_PLATFORMS 9

enum {
    PICCO_BUBBLE_EV_MOVE = 1,
    PICCO_BUBBLE_EV_BLOW = 2,
    PICCO_BUBBLE_EV_TRAP = 4,
    PICCO_BUBBLE_EV_POP = 8,
    PICCO_BUBBLE_EV_FRUIT = 16,
    PICCO_BUBBLE_EV_DIED = 32,
    PICCO_BUBBLE_EV_LEVEL = 64,
    PICCO_BUBBLE_EV_OVER = 128,
};

enum { PICCO_BUBBLE_EN_WALK = 0, PICCO_BUBBLE_EN_TRAPPED = 1 };
enum {
    PICCO_BUBBLE_BUB_FLY = 0,      /* travelling sideways */
    PICCO_BUBBLE_BUB_FLOAT = 1,    /* drifting up, empty */
    PICCO_BUBBLE_BUB_TRAPPED = 2,  /* critter inside, floating */
};

typedef struct {
    bool active;
    int x16, y16;       /* centre x, feet y */
    int vy16;
    int dir;            /* -1 / +1 */
    int state;          /* PICCO_BUBBLE_EN_* */
    int kind;           /* 0..2 art/speed flavour */
} picco_bubble_enemy_t;

typedef struct {
    bool active;
    int x16, y16;       /* centre */
    int vx16;
    int state;          /* PICCO_BUBBLE_BUB_* */
    int t;              /* ticks left in state / to escape */
    int enemy;          /* trapped enemy index, -1 none */
} picco_bubble_bub_t;

typedef struct {
    bool active;
    int x16, y16;       /* centre x, bottom y */
    int vy16;
    int kind;           /* 0..3, points grow with kind */
    int t;              /* ticks before it vanishes */
} picco_bubble_fruit_t;

typedef struct {
    int x16, y16;       /* player centre x, feet y */
    int vy16;
    int face;           /* -1 / +1 */
    bool grounded;
    int invuln;         /* ticks of post-respawn safety */
    int cooldown;       /* ticks before next bubble */
    int lives;
    int score;
    int level;
    uint32_t rng;
    uint32_t tick;
    bool over;
    picco_bubble_enemy_t enemies[PICCO_BUBBLE_ENEMIES];
    picco_bubble_bub_t bubbles[PICCO_BUBBLE_BUBBLES];
    picco_bubble_fruit_t fruits[PICCO_BUBBLE_FRUITS];
} picco_bubble_t;

typedef struct { int x0, x1, y; } picco_bubble_plat_t;  /* cells */

/* Four rotating layouts. Ground is always the full-width floor;
 * platforms are one-way (jump up through, land on top). Every
 * platform overlaps the one below so a plain jump reaches it. */
static inline int picco_bubble_platforms(const picco_bubble_t *g,
                                         picco_bubble_plat_t *out)
{
    static const picco_bubble_plat_t layouts[4][PICCO_BUBBLE_PLATFORMS] = {
        { {0,16,12}, {1,6,10}, {10,15,10}, {4,12,8},
          {1,6,6}, {10,15,6}, {5,11,4}, {0,0,0}, {0,0,0} },
        { {0,16,12}, {0,5,10}, {7,12,10}, {13,16,10},
          {3,9,8}, {10,15,6}, {1,6,6}, {5,11,4}, {0,0,0} },
        { {0,16,12}, {5,11,10}, {1,6,8}, {10,15,8},
          {4,12,6}, {2,7,4}, {9,14,4}, {0,0,0}, {0,0,0} },
        { {0,16,12}, {2,7,10}, {9,14,10}, {0,4,8},
          {6,10,8}, {12,16,8}, {3,13,6}, {6,10,4}, {0,0,0} },
    };
    int li = ((g->level - 1) % 4 + 4) % 4;
    int n = 0;
    for (int i = 0; i < PICCO_BUBBLE_PLATFORMS; i++) {
        if (layouts[li][i].x1 <= layouts[li][i].x0) continue;
        out[n++] = layouts[li][i];
    }
    return n;
}

static inline uint32_t picco_bubble_rand(picco_bubble_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline int picco_bubble_clamp_x(int x16)
{
    if (x16 < 8) return 8;
    int hi = (PICCO_BUBBLE_COLS - 1) * 16 + 8;
    return x16 > hi ? hi : x16;
}

/* Is there a platform top at feet-y `y16` under centre x? */
static inline bool picco_bubble_supported(const picco_bubble_t *g,
                                          int x16, int y16)
{
    picco_bubble_plat_t p[PICCO_BUBBLE_PLATFORMS];
    int n = picco_bubble_platforms(g, p);
    for (int i = 0; i < n; i++)
        if (p[i].y * 16 == y16 && x16 >= p[i].x0 * 16 &&
            x16 < p[i].x1 * 16)
            return true;
    return false;
}

/* Gravity + one-way landing for a falling body. Returns grounded. */
static inline bool picco_bubble_fall(picco_bubble_t *g, int x16,
                                     int *y16, int *vy16)
{
    int prev = *y16;
    *vy16 += 4;
    if (*vy16 > 16) *vy16 = 16;
    *y16 += *vy16;
    if (*vy16 >= 0) {
        picco_bubble_plat_t p[PICCO_BUBBLE_PLATFORMS];
        int n = picco_bubble_platforms(g, p);
        int best = -1;
        for (int i = 0; i < n; i++) {
            int top = p[i].y * 16;
            if (prev <= top && *y16 >= top &&
                x16 >= p[i].x0 * 16 && x16 < p[i].x1 * 16 &&
                (best < 0 || top < best))
                best = top;
        }
        if (best >= 0) {
            *y16 = best;
            *vy16 = 0;
            return true;
        }
    }
    if (*y16 > PICCO_BUBBLE_ROWS * 16) {
        *y16 = PICCO_BUBBLE_ROWS * 16;
        *vy16 = 0;
        return true;
    }
    if (*y16 < 16) *y16 = 16;
    return false;
}

static inline void picco_bubble_spawn_level(picco_bubble_t *g)
{
    static const int sx[PICCO_BUBBLE_ENEMIES] = {3, 12, 8, 3, 12, 8};
    static const int sy[PICCO_BUBBLE_ENEMIES] = {10, 10, 8, 6, 6, 4};
    int count = 2 + g->level;
    if (count > PICCO_BUBBLE_ENEMIES) count = PICCO_BUBBLE_ENEMIES;
    for (int i = 0; i < PICCO_BUBBLE_ENEMIES; i++) {
        picco_bubble_enemy_t *e = &g->enemies[i];
        memset(e, 0, sizeof(*e));
        e->active = i < count;
        e->x16 = sx[i] * 16 + 8;
        e->y16 = sy[i] * 16;
        /* Snap onto a real platform of this layout: fall from the
         * spawn row until supported (ground at worst). */
        while (e->y16 < PICCO_BUBBLE_ROWS * 16 &&
               !picco_bubble_supported(g, e->x16, e->y16))
            e->y16 += 16;
        e->dir = (picco_bubble_rand(g) & 1) ? 1 : -1;
        e->kind = i % 3;
        e->state = PICCO_BUBBLE_EN_WALK;
    }
    for (int i = 0; i < PICCO_BUBBLE_BUBBLES; i++)
        g->bubbles[i].active = false;
    for (int i = 0; i < PICCO_BUBBLE_FRUITS; i++)
        g->fruits[i].active = false;
}

static inline void picco_bubble_respawn(picco_bubble_t *g)
{
    g->x16 = 2 * 16;
    g->y16 = PICCO_BUBBLE_ROWS * 16;
    g->vy16 = 0;
    g->face = 1;
    g->grounded = true;
    g->invuln = 12;
    g->cooldown = 0;
}

static inline void picco_bubble_init(picco_bubble_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0xB0B1Eu;
    g->lives = 3;
    g->level = 1;
    picco_bubble_respawn(g);
    g->invuln = 0;
    picco_bubble_spawn_level(g);
}

static inline int picco_bubble_move(picco_bubble_t *g, int dir)
{
    if (g->over || dir == 0) return 0;
    g->face = dir > 0 ? 1 : -1;
    g->x16 = picco_bubble_clamp_x(g->x16 + g->face * 8);
    return PICCO_BUBBLE_EV_MOVE;
}

static inline int picco_bubble_jump(picco_bubble_t *g)
{
    if (g->over || !g->grounded) return 0;
    g->vy16 = -20;   /* rise 40/16 = 2.5 cells: next platform up */
    g->grounded = false;
    return PICCO_BUBBLE_EV_MOVE;
}

static inline int picco_bubble_blow(picco_bubble_t *g)
{
    if (g->over || g->cooldown > 0) return 0;
    for (int i = 0; i < PICCO_BUBBLE_BUBBLES; i++) {
        if (g->bubbles[i].active) continue;
        picco_bubble_bub_t *b = &g->bubbles[i];
        b->active = true;
        b->x16 = picco_bubble_clamp_x(g->x16 + g->face * 14);
        b->y16 = g->y16 - 8;
        if (b->y16 < 12) b->y16 = 12;
        b->vx16 = g->face * 12;
        b->state = PICCO_BUBBLE_BUB_FLY;
        b->t = 5;
        b->enemy = -1;
        g->cooldown = 3;
        return PICCO_BUBBLE_EV_BLOW;
    }
    return 0;
}

static inline int picco_bubble_die(picco_bubble_t *g)
{
    g->lives--;
    if (g->lives <= 0) {
        g->lives = 0;
        g->over = true;
        return PICCO_BUBBLE_EV_DIED | PICCO_BUBBLE_EV_OVER;
    }
    picco_bubble_respawn(g);
    return PICCO_BUBBLE_EV_DIED;
}

static inline int picco_bubble_enemy_speed(const picco_bubble_t *g,
                                           const picco_bubble_enemy_t *e)
{
    int s = 2 + e->kind + (g->level - 1) / 2;
    return s > 6 ? 6 : s;
}

static inline int picco_bubble_tick(picco_bubble_t *g)
{
    if (g->over) return 0;
    int ev = 0;
    g->tick++;
    if (g->invuln > 0) g->invuln--;
    if (g->cooldown > 0) g->cooldown--;

    /* Player gravity / walking off an edge. */
    if (g->grounded &&
        !picco_bubble_supported(g, g->x16, g->y16))
        g->grounded = false;
    if (!g->grounded)
        g->grounded = picco_bubble_fall(g, g->x16, &g->y16, &g->vy16);

    /* Enemies wander their platform, turn at edges, sometimes
     * turn toward dash on the same level. Deterministic rng. */
    for (int i = 0; i < PICCO_BUBBLE_ENEMIES; i++) {
        picco_bubble_enemy_t *e = &g->enemies[i];
        if (!e->active || e->state == PICCO_BUBBLE_EN_TRAPPED)
            continue;
        if (!picco_bubble_supported(g, e->x16, e->y16)) {
            picco_bubble_fall(g, e->x16, &e->y16, &e->vy16);
            continue;
        }
        e->vy16 = 0;
        int speed = picco_bubble_enemy_speed(g, e);
        int nx = e->x16 + e->dir * speed;
        if (nx < 8 || nx > (PICCO_BUBBLE_COLS - 1) * 16 + 8 ||
            !picco_bubble_supported(g, nx + e->dir * 6, e->y16)) {
            e->dir = -e->dir;
            nx = e->x16 + e->dir * speed;
        } else if ((picco_bubble_rand(g) % 48) == 0) {
            e->dir = -e->dir;                    /* wander turn */
            nx = e->x16 + e->dir * speed;
        } else if (e->y16 == g->y16 &&
                   (picco_bubble_rand(g) % 24) == 0) {
            e->dir = g->x16 >= e->x16 ? 1 : -1;  /* drift to dash */
            nx = e->x16 + e->dir * speed;
        }
        e->x16 = picco_bubble_clamp_x(nx);
    }

    /* Bubbles: fly, float, trap, escape, pop. */
    for (int i = 0; i < PICCO_BUBBLE_BUBBLES; i++) {
        picco_bubble_bub_t *b = &g->bubbles[i];
        if (!b->active) continue;
        if (b->state == PICCO_BUBBLE_BUB_FLY) {
            b->x16 = picco_bubble_clamp_x(b->x16 + b->vx16);
            if (b->x16 <= 8 || b->x16 >= (PICCO_BUBBLE_COLS - 1) * 16 + 8 ||
                --b->t <= 0) {
                b->state = PICCO_BUBBLE_BUB_FLOAT;
                b->t = 45;
            }
        } else {
            /* Float up to the ceiling, gentle wobble. */
            if (b->y16 > 20) b->y16 -= 3;
            if (b->y16 < 20) b->y16 = 20;
            b->x16 = picco_bubble_clamp_x(
                b->x16 + ((g->tick + (uint32_t)i) % 4 < 2 ? 1 : -1));
            if (--b->t <= 0) {
                if (b->state == PICCO_BUBBLE_BUB_TRAPPED &&
                    b->enemy >= 0 && b->enemy < PICCO_BUBBLE_ENEMIES &&
                    g->enemies[b->enemy].active) {
                    picco_bubble_enemy_t *e = &g->enemies[b->enemy];
                    e->state = PICCO_BUBBLE_EN_WALK;   /* escapes! */
                    e->x16 = b->x16;
                    e->y16 = b->y16 + 8;
                    e->vy16 = 0;
                    e->dir = g->x16 >= e->x16 ? 1 : -1;
                }
                b->active = false;
                continue;
            }
        }
        if (b->state == PICCO_BUBBLE_BUB_TRAPPED &&
            b->enemy >= 0 && b->enemy < PICCO_BUBBLE_ENEMIES) {
            picco_bubble_enemy_t *e = &g->enemies[b->enemy];
            e->x16 = b->x16;
            e->y16 = b->y16 + 8;
        }
        /* Trap a walking critter the bubble touches. */
        if (b->state != PICCO_BUBBLE_BUB_TRAPPED) {
            for (int e = 0; e < PICCO_BUBBLE_ENEMIES; e++) {
                picco_bubble_enemy_t *en = &g->enemies[e];
                if (!en->active || en->state != PICCO_BUBBLE_EN_WALK)
                    continue;
                int dx = en->x16 - b->x16; if (dx < 0) dx = -dx;
                int dy = (en->y16 - 8) - b->y16; if (dy < 0) dy = -dy;
                if (dx <= 14 && dy <= 16) {
                    en->state = PICCO_BUBBLE_EN_TRAPPED;
                    en->x16 = b->x16;
                    en->y16 = b->y16 + 8;
                    b->state = PICCO_BUBBLE_BUB_TRAPPED;
                    b->enemy = e;
                    b->t = 55;             /* pop it before escape */
                    g->score += 100;
                    ev |= PICCO_BUBBLE_EV_TRAP;
                    break;
                }
            }
        }
        /* Dash pops a bubble by touching it. */
        {
            int dx = g->x16 - b->x16; if (dx < 0) dx = -dx;
            int dy = (g->y16 - 8) - b->y16; if (dy < 0) dy = -dy;
            if (dx <= 13 && dy <= 18) {
                if (b->state == PICCO_BUBBLE_BUB_TRAPPED &&
                    b->enemy >= 0 && b->enemy < PICCO_BUBBLE_ENEMIES &&
                    g->enemies[b->enemy].active) {
                    g->enemies[b->enemy].active = false;
                    g->score += 500;
                    /* Fruit drops where the critter was. */
                    for (int f = 0; f < PICCO_BUBBLE_FRUITS; f++) {
                        if (g->fruits[f].active) continue;
                        g->fruits[f].active = true;
                        g->fruits[f].x16 = b->x16;
                        g->fruits[f].y16 = b->y16 + 8;
                        g->fruits[f].vy16 = 0;
                        g->fruits[f].kind =
                            (int)(picco_bubble_rand(g) % 4);
                        g->fruits[f].t = 70;
                        break;
                    }
                } else {
                    g->score += 10;
                }
                b->active = false;
                ev |= PICCO_BUBBLE_EV_POP;
            }
        }
    }

    /* Fruit falls, rests, expires, collects. */
    for (int i = 0; i < PICCO_BUBBLE_FRUITS; i++) {
        picco_bubble_fruit_t *f = &g->fruits[i];
        if (!f->active) continue;
        if (!picco_bubble_supported(g, f->x16, f->y16))
            picco_bubble_fall(g, f->x16, &f->y16, &f->vy16);
        else
            f->vy16 = 0;
        int dx = g->x16 - f->x16; if (dx < 0) dx = -dx;
        int dy = g->y16 - f->y16; if (dy < 0) dy = -dy;
        if (dx <= 13 && dy <= 18 && f->t <= 66) {
            /* t>66: just dropped, let it fall before collecting */
            static const int pts[4] = {200, 300, 500, 1000};
            g->score += pts[f->kind & 3];
            f->active = false;
            ev |= PICCO_BUBBLE_EV_FRUIT;
        } else if (--f->t <= 0) {
            f->active = false;
        }
    }

    /* Level clear: every critter defeated. */
    {
        bool any = false;
        for (int i = 0; i < PICCO_BUBBLE_ENEMIES; i++)
            if (g->enemies[i].active) any = true;
        if (!any) {
            g->score += 1000;
            g->level++;
            if (g->level % 3 == 0 && g->lives < 5) g->lives++;
            picco_bubble_respawn(g);
            picco_bubble_spawn_level(g);
            return ev | PICCO_BUBBLE_EV_LEVEL;
        }
    }

    /* Touching a free critter hurts. */
    if (g->invuln <= 0) {
        for (int i = 0; i < PICCO_BUBBLE_ENEMIES; i++) {
            picco_bubble_enemy_t *e = &g->enemies[i];
            if (!e->active || e->state != PICCO_BUBBLE_EN_WALK)
                continue;
            int dx = e->x16 - g->x16; if (dx < 0) dx = -dx;
            int dy = e->y16 - g->y16; if (dy < 0) dy = -dy;
            if (dx <= 12 && dy <= 16)
                return ev | picco_bubble_die(g);
        }
    }
    return ev;
}

/* ─── Save pack/unpack (versioned, checksummed, range-checked) ── */
#define PICCO_BUBBLE_SAVE_VER 1
static inline uint32_t picco_bubble_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}
static inline void picco_bubble_put32(uint8_t *p, int32_t v)
{
    uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)u; p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16); p[3] = (uint8_t)(u >> 24);
}
static inline int32_t picco_bubble_get32(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                 ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return (int32_t)u;
}
/* Layout: ver, 13 player i32 (rng/tick as i32), enemies 6x7,
 * bubbles 6x7, fruits 6x6, fnv. */
#define PICCO_BUBBLE_SAVE_LEN \
    (1 + 13 * 4 + PICCO_BUBBLE_ENEMIES * 7 * 4 + \
     PICCO_BUBBLE_BUBBLES * 7 * 4 + PICCO_BUBBLE_FRUITS * 6 * 4 + 4)
static inline int picco_bubble_pack(const picco_bubble_t *g,
                                    uint8_t *buf, int cap)
{
    if (cap < PICCO_BUBBLE_SAVE_LEN) return -1;
    buf[0] = PICCO_BUBBLE_SAVE_VER;
    int32_t f[13] = { g->x16, g->y16, g->vy16, g->face,
        g->grounded ? 1 : 0, g->invuln, g->cooldown, g->lives,
        g->score, g->level, (int32_t)g->rng, (int32_t)g->tick,
        g->over ? 1 : 0 };
    for (int i = 0; i < 13; i++) picco_bubble_put32(buf + 1 + i * 4, f[i]);
    int o = 1 + 13 * 4;
    for (int i = 0; i < PICCO_BUBBLE_ENEMIES; i++) {
        const picco_bubble_enemy_t *e = &g->enemies[i];
        int32_t ef[7] = { e->active ? 1 : 0, e->x16, e->y16, e->vy16,
                          e->dir, e->state, e->kind };
        for (int j = 0; j < 7; j++)
            picco_bubble_put32(buf + o + (i * 7 + j) * 4, ef[j]);
    }
    o += PICCO_BUBBLE_ENEMIES * 7 * 4;
    for (int i = 0; i < PICCO_BUBBLE_BUBBLES; i++) {
        const picco_bubble_bub_t *b = &g->bubbles[i];
        int32_t bf[7] = { b->active ? 1 : 0, b->x16, b->y16, b->vx16,
                          b->state, b->t, b->enemy };
        for (int j = 0; j < 7; j++)
            picco_bubble_put32(buf + o + (i * 7 + j) * 4, bf[j]);
    }
    o += PICCO_BUBBLE_BUBBLES * 7 * 4;
    for (int i = 0; i < PICCO_BUBBLE_FRUITS; i++) {
        const picco_bubble_fruit_t *fr = &g->fruits[i];
        int32_t ff[6] = { fr->active ? 1 : 0, fr->x16, fr->y16,
                          fr->vy16, fr->kind, fr->t };
        for (int j = 0; j < 6; j++)
            picco_bubble_put32(buf + o + (i * 6 + j) * 4, ff[j]);
    }
    o += PICCO_BUBBLE_FRUITS * 6 * 4;
    picco_bubble_put32(buf + o, (int32_t)picco_bubble_fnv(buf, o));
    return PICCO_BUBBLE_SAVE_LEN;
}
static inline bool picco_bubble_xy_ok(int x16, int y16)
{
    return x16 >= 0 && x16 <= PICCO_BUBBLE_COLS * 16 &&
           y16 >= 0 && y16 <= PICCO_BUBBLE_ROWS * 16;
}
static inline bool picco_bubble_unpack(picco_bubble_t *g,
                                       const uint8_t *buf, int len)
{
    if (len != PICCO_BUBBLE_SAVE_LEN || buf[0] != PICCO_BUBBLE_SAVE_VER)
        return false;
    int o = PICCO_BUBBLE_SAVE_LEN - 4;
    if ((uint32_t)picco_bubble_get32(buf + o) != picco_bubble_fnv(buf, o))
        return false;
    picco_bubble_t t;
    memset(&t, 0, sizeof(t));
    int32_t f[13];
    for (int i = 0; i < 13; i++) f[i] = picco_bubble_get32(buf + 1 + i * 4);
    t.x16 = f[0]; t.y16 = f[1]; t.vy16 = f[2]; t.face = f[3];
    t.grounded = f[4] != 0; t.invuln = f[5]; t.cooldown = f[6];
    t.lives = f[7]; t.score = f[8]; t.level = f[9];
    t.rng = (uint32_t)f[10]; t.tick = (uint32_t)f[11];
    t.over = f[12] != 0;
    if (!picco_bubble_xy_ok(t.x16, t.y16)) return false;
    if (t.vy16 < -32 || t.vy16 > 32) return false;
    if (t.face != -1 && t.face != 1) return false;
    if (t.invuln < 0 || t.invuln > 100000) return false;
    if (t.cooldown < 0 || t.cooldown > 100) return false;
    if (t.lives < 0 || t.lives > 9) return false;
    if (t.score < 0 || t.score > 100000000) return false;
    if (t.level < 1 || t.level > 999) return false;
    int eo = 1 + 13 * 4;
    for (int i = 0; i < PICCO_BUBBLE_ENEMIES; i++) {
        picco_bubble_enemy_t *e = &t.enemies[i];
        int32_t ef[7];
        for (int j = 0; j < 7; j++)
            ef[j] = picco_bubble_get32(buf + eo + (i * 7 + j) * 4);
        e->active = ef[0] != 0; e->x16 = ef[1]; e->y16 = ef[2];
        e->vy16 = ef[3]; e->dir = ef[4]; e->state = ef[5];
        e->kind = ef[6];
        if (!picco_bubble_xy_ok(e->x16, e->y16)) return false;
        if (e->vy16 < -32 || e->vy16 > 32) return false;
        if (e->dir < -1 || e->dir > 1) return false;
        if (e->active && e->dir == 0) return false;
        if (e->state < 0 || e->state > 1) return false;
        if (e->kind < 0 || e->kind > 2) return false;
    }
    int bo = eo + PICCO_BUBBLE_ENEMIES * 7 * 4;
    for (int i = 0; i < PICCO_BUBBLE_BUBBLES; i++) {
        picco_bubble_bub_t *b = &t.bubbles[i];
        int32_t bf[7];
        for (int j = 0; j < 7; j++)
            bf[j] = picco_bubble_get32(buf + bo + (i * 7 + j) * 4);
        b->active = bf[0] != 0; b->x16 = bf[1]; b->y16 = bf[2];
        b->vx16 = bf[3]; b->state = bf[4]; b->t = bf[5];
        b->enemy = bf[6];
        if (!picco_bubble_xy_ok(b->x16, b->y16)) return false;
        if (b->vx16 < -32 || b->vx16 > 32) return false;
        if (b->state < 0 || b->state > 2) return false;
        if (b->t < 0 || b->t > 10000) return false;
        if (b->enemy < -1 || b->enemy >= PICCO_BUBBLE_ENEMIES)
            return false;
        /* Trapped bubble must hold a trapped active critter. */
        if (b->active && b->state == PICCO_BUBBLE_BUB_TRAPPED &&
            (b->enemy < 0 || !t.enemies[b->enemy].active ||
             t.enemies[b->enemy].state != PICCO_BUBBLE_EN_TRAPPED))
            return false;
    }
    int fo = bo + PICCO_BUBBLE_BUBBLES * 7 * 4;
    for (int i = 0; i < PICCO_BUBBLE_FRUITS; i++) {
        picco_bubble_fruit_t *fr = &t.fruits[i];
        int32_t ff[6];
        for (int j = 0; j < 6; j++)
            ff[j] = picco_bubble_get32(buf + fo + (i * 6 + j) * 4);
        fr->active = ff[0] != 0; fr->x16 = ff[1]; fr->y16 = ff[2];
        fr->vy16 = ff[3]; fr->kind = ff[4]; fr->t = ff[5];
        if (!picco_bubble_xy_ok(fr->x16, fr->y16)) return false;
        if (fr->vy16 < -32 || fr->vy16 > 32) return false;
        if (fr->kind < 0 || fr->kind > 3) return false;
        if (fr->t < 0 || fr->t > 10000) return false;
    }
    *g = t;
    return true;
}

#endif
