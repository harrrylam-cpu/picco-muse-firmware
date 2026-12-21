/* Pipe (Pipe Dream-style) pure logic: 10x8 grid, queue of pipe
 * pieces, tap to place (replace unflooded at a penalty), rotate
 * the next piece, countdown then water flows cell by cell from
 * the source. Water prefers straight, then right, then left.
 * Reach the level target length before it leaks to advance;
 * levels count down faster, flow faster, target longer.
 * Header-only, host-tested. */
#ifndef PICCO_PIPE_LOGIC_H
#define PICCO_PIPE_LOGIC_H

#include <stdint.h>
#include <string.h>

#define PICCO_PIPE_W 10
#define PICCO_PIPE_H 8
#define PICCO_PIPE_QUEUE 5
#define PICCO_PIPE_REPLACE_COST 25
#define PICCO_PIPE_SAVE_MAX 320

enum {
    PICCO_PIPE_EMPTY = 0,
    PICCO_PIPE_STRAIGHT,
    PICCO_PIPE_ELBOW,
    PICCO_PIPE_TEE,
    PICCO_PIPE_CROSS,
    PICCO_PIPE_SOURCE,
    PICCO_PIPE_ROCK,
};

/* Connection bits, clockwise from north. */
enum {
    PICCO_PIPE_N = 1,
    PICCO_PIPE_E = 2,
    PICCO_PIPE_S = 4,
    PICCO_PIPE_WD = 8,
};
/* Short alias used by tests/UI; WD avoids clashing with width. */
#define PICCO_PIPE_WEST PICCO_PIPE_WD

enum {
    PICCO_PIPE_BUILD = 0,   /* countdown, placing pieces */
    PICCO_PIPE_FLOW,        /* water moving, still placing */
    PICCO_PIPE_PAUSED,
    PICCO_PIPE_CLEAR,       /* target reached, next level waits */
    PICCO_PIPE_OVER,        /* leaked short of the target */
};

enum {
    PICCO_PIPE_EV_NONE = 0,
    PICCO_PIPE_EV_FILL,
    PICCO_PIPE_EV_LEAK,
    PICCO_PIPE_EV_CLEAR,
};

typedef struct {
    uint8_t cell[PICCO_PIPE_W * PICCO_PIPE_H];
    uint8_t rot[PICCO_PIPE_W * PICCO_PIPE_H];
    uint8_t wet[PICCO_PIPE_W * PICCO_PIPE_H];
    uint8_t queue[PICCO_PIPE_QUEUE];
    uint8_t qrot[PICCO_PIPE_QUEUE];
    uint8_t phase;
    uint8_t paused_from;    /* phase to restore on resume */
    uint8_t src_r, src_c;
    int8_t flow_r, flow_c;  /* last flooded cell, -1 pre-flow */
    uint8_t flow_dir;       /* direction water travels (0=N..3=W) */
    uint8_t level;
    uint8_t best_level;
    uint16_t countdown;     /* seconds until flow (BUILD) */
    uint16_t length;        /* pipes flooded this level */
    uint16_t target;        /* length needed to clear */
    uint32_t score;
    uint32_t best;
    uint16_t played;
    uint32_t rng;
} picco_pipe_t;

static uint32_t picco_pipe_rand(picco_pipe_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

/* Connection mask for a piece type at a rotation (0..3 CW). */
static int picco_pipe_mask(int type, int rot)
{
    int base;
    switch (type) {
    case PICCO_PIPE_STRAIGHT: base = PICCO_PIPE_N | PICCO_PIPE_S; break;
    case PICCO_PIPE_ELBOW:    base = PICCO_PIPE_N | PICCO_PIPE_E; break;
    case PICCO_PIPE_TEE:
        base = PICCO_PIPE_N | PICCO_PIPE_E | PICCO_PIPE_S;
        break;
    case PICCO_PIPE_CROSS:
        base = PICCO_PIPE_N | PICCO_PIPE_E | PICCO_PIPE_S | PICCO_PIPE_WD;
        break;
    case PICCO_PIPE_SOURCE:   return PICCO_PIPE_E;
    default:                  return 0;
    }
    rot &= 3;
    return ((base << rot) | (base >> (4 - rot))) & 15;
}

static int picco_pipe_countdown_for(int level)
{
    int s = 34 - 3 * (level - 1);
    return s < 12 ? 12 : s;
}

static int picco_pipe_flow_ms_for(int level)
{
    int ms = 1000 - 70 * (level - 1);
    return ms < 450 ? 450 : ms;
}

static int picco_pipe_target_for(int level)
{
    return 8 + 4 * level;
}

static uint8_t picco_pipe_deal(picco_pipe_t *g)
{
    uint32_t r = picco_pipe_rand(g) % 100;
    if (r < 35) return PICCO_PIPE_STRAIGHT;
    if (r < 70) return PICCO_PIPE_ELBOW;
    if (r < 90) return PICCO_PIPE_TEE;
    return PICCO_PIPE_CROSS;
}

static void picco_pipe_setup_level(picco_pipe_t *g)
{
    memset(g->cell, 0, sizeof(g->cell));
    memset(g->rot, 0, sizeof(g->rot));
    memset(g->wet, 0, sizeof(g->wet));
    g->src_c = 0;
    g->src_r = (uint8_t)(1 + picco_pipe_rand(g) % (PICCO_PIPE_H - 2));
    g->cell[g->src_r * PICCO_PIPE_W] = PICCO_PIPE_SOURCE;
    /* Rocks: a few more each level, never on the source row's
     * first cells so the opening is always playable. */
    int rocks = 1 + g->level;
    if (rocks > 9) rocks = 9;
    for (int i = 0; i < rocks * 8 && rocks > 0; i++) {
        int r = (int)(picco_pipe_rand(g) % PICCO_PIPE_H);
        int c = 2 + (int)(picco_pipe_rand(g) % (PICCO_PIPE_W - 2));
        if (g->cell[r * PICCO_PIPE_W + c] == PICCO_PIPE_EMPTY) {
            g->cell[r * PICCO_PIPE_W + c] = PICCO_PIPE_ROCK;
            rocks--;
        }
    }
    for (int i = 0; i < PICCO_PIPE_QUEUE; i++) {
        g->queue[i] = picco_pipe_deal(g);
        g->qrot[i] = (uint8_t)(picco_pipe_rand(g) & 3);
    }
    g->phase = PICCO_PIPE_BUILD;
    g->paused_from = PICCO_PIPE_BUILD;
    g->flow_r = g->flow_c = -1;
    g->flow_dir = 1;                    /* east out of the source */
    g->countdown = (uint16_t)picco_pipe_countdown_for(g->level);
    g->length = 0;
    g->target = (uint16_t)picco_pipe_target_for(g->level);
}

static void picco_pipe_new(picco_pipe_t *g, uint32_t seed)
{
    uint32_t best = g->best;
    uint8_t best_level = g->best_level;
    uint16_t played = g->played;
    memset(g, 0, sizeof(*g));
    g->best = best;
    g->best_level = best_level;
    g->played = (uint16_t)(played + 1);
    g->rng = seed ? seed : 0x9E3779B9u;
    g->level = 1;
    g->score = 0;
    picco_pipe_setup_level(g);
}

static void picco_pipe_init(picco_pipe_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    picco_pipe_new(g, seed);
}

static void picco_pipe_rotate(picco_pipe_t *g)
{
    if (g->phase == PICCO_PIPE_BUILD || g->phase == PICCO_PIPE_FLOW)
        g->qrot[0] = (uint8_t)((g->qrot[0] + 1) & 3);
}

/* Place the queue head at (r,c). 1 = placed on empty, 2 =
 * replaced an unflooded pipe (penalty), 0 = refused. */
static int picco_pipe_place(picco_pipe_t *g, int r, int c)
{
    if (g->phase != PICCO_PIPE_BUILD && g->phase != PICCO_PIPE_FLOW)
        return 0;
    if (r < 0 || r >= PICCO_PIPE_H || c < 0 || c >= PICCO_PIPE_W)
        return 0;
    int i = r * PICCO_PIPE_W + c;
    if (g->cell[i] == PICCO_PIPE_SOURCE ||
        g->cell[i] == PICCO_PIPE_ROCK || g->wet[i])
        return 0;
    int replaced = g->cell[i] != PICCO_PIPE_EMPTY;
    if (replaced)
        g->score = g->score > PICCO_PIPE_REPLACE_COST
                       ? g->score - PICCO_PIPE_REPLACE_COST : 0;
    g->cell[i] = g->queue[0];
    g->rot[i] = g->qrot[0];
    for (int q = 0; q + 1 < PICCO_PIPE_QUEUE; q++) {
        g->queue[q] = g->queue[q + 1];
        g->qrot[q] = g->qrot[q + 1];
    }
    g->queue[PICCO_PIPE_QUEUE - 1] = picco_pipe_deal(g);
    g->qrot[PICCO_PIPE_QUEUE - 1] =
        (uint8_t)(picco_pipe_rand(g) & 3);
    return replaced ? 2 : 1;
}

static int picco_pipe_start_flow(picco_pipe_t *g)
{
    if (g->phase != PICCO_PIPE_BUILD) return 0;
    g->score += (uint32_t)g->countdown * 2;   /* early bonus */
    g->countdown = 0;
    g->phase = PICCO_PIPE_FLOW;
    g->flow_r = (int8_t)g->src_r;
    g->flow_c = (int8_t)g->src_c;
    g->flow_dir = 1;                          /* heading east */
    return 1;
}

/* 1 when this tick started the flow. */
static int picco_pipe_tick_second(picco_pipe_t *g)
{
    if (g->phase != PICCO_PIPE_BUILD) return 0;
    if (g->countdown > 0) g->countdown--;
    if (g->countdown == 0) {
        g->phase = PICCO_PIPE_FLOW;
        g->flow_r = (int8_t)g->src_r;
        g->flow_c = (int8_t)g->src_c;
        g->flow_dir = 1;
        return 1;
    }
    return 0;
}

static const int8_t PICCO_PIPE_DR[4] = {-1, 0, 1, 0};
static const int8_t PICCO_PIPE_DC[4] = {0, 1, 0, -1};

/* Advance the water one cell. */
static int picco_pipe_flow_step(picco_pipe_t *g)
{
    if (g->phase != PICCO_PIPE_FLOW) return PICCO_PIPE_EV_NONE;
    int nr = g->flow_r + PICCO_PIPE_DR[g->flow_dir];
    int nc = g->flow_c + PICCO_PIPE_DC[g->flow_dir];
    int entry = (g->flow_dir + 2) & 3;        /* side we enter by */
    int ok = 0;
    if (nr >= 0 && nr < PICCO_PIPE_H && nc >= 0 && nc < PICCO_PIPE_W) {
        int i = nr * PICCO_PIPE_W + nc;
        int mask = picco_pipe_mask(g->cell[i], g->rot[i]);
        ok = (mask & (1 << entry)) && !g->wet[i];
        if (ok) {
            /* Exit preference: straight, right, left. */
            int prefs[3] = {g->flow_dir, (g->flow_dir + 1) & 3,
                            (g->flow_dir + 3) & 3};
            int exit_dir = -1;
            for (int k = 0; k < 3; k++)
                if (mask & (1 << prefs[k])) { exit_dir = prefs[k]; break; }
            if (exit_dir < 0) {
                ok = 0;                       /* dead end */
            } else {
                g->wet[i] = 1;
                g->flow_r = (int8_t)nr;
                g->flow_c = (int8_t)nc;
                g->flow_dir = (uint8_t)exit_dir;
                g->length++;
                g->score += 10;
                if (g->score > g->best) g->best = g->score;
                return PICCO_PIPE_EV_FILL;
            }
        }
    }
    if (g->length >= g->target) {
        g->phase = PICCO_PIPE_CLEAR;
        g->score += 100 + 25u * g->level;
        if (g->level > g->best_level) g->best_level = g->level;
        if (g->score > g->best) g->best = g->score;
        return PICCO_PIPE_EV_CLEAR;
    }
    g->phase = PICCO_PIPE_OVER;
    if (g->score > g->best) g->best = g->score;
    return PICCO_PIPE_EV_LEAK;
}

static int picco_pipe_next_level(picco_pipe_t *g)
{
    if (g->phase != PICCO_PIPE_CLEAR) return 0;
    if (g->level < 99) g->level++;
    picco_pipe_setup_level(g);
    return 1;
}

static int picco_pipe_pause(picco_pipe_t *g)
{
    if (g->phase != PICCO_PIPE_BUILD && g->phase != PICCO_PIPE_FLOW)
        return 0;
    g->paused_from = g->phase;
    g->phase = PICCO_PIPE_PAUSED;
    return 1;
}

static int picco_pipe_resume(picco_pipe_t *g)
{
    if (g->phase != PICCO_PIPE_PAUSED) return 0;
    g->phase = g->paused_from == PICCO_PIPE_FLOW ? PICCO_PIPE_FLOW
                                                 : PICCO_PIPE_BUILD;
    return 1;
}

/* ── Save pack/unpack: versioned, FNV-checksummed, validated.
 * A live (BUILD/FLOW) game unpacks PAUSED so nothing runs
 * while the player is not looking. ── */
#define PICCO_PIPE_SAVE_VER 1

static uint32_t picco_pipe_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static int picco_pipe_pack(const picco_pipe_t *g, uint8_t *buf, int cap)
{
    int n = 4 + (int)sizeof(g->cell) + (int)sizeof(g->rot) +
            (int)sizeof(g->wet) + PICCO_PIPE_QUEUE * 2 + 33;
    if (cap < n) return 0;
    uint8_t *p = buf;
    *p++ = 'P'; *p++ = 'I'; *p++ = 'P'; *p++ = PICCO_PIPE_SAVE_VER;
    memcpy(p, g->cell, sizeof(g->cell)); p += sizeof(g->cell);
    memcpy(p, g->rot, sizeof(g->rot));   p += sizeof(g->rot);
    memcpy(p, g->wet, sizeof(g->wet));   p += sizeof(g->wet);
    memcpy(p, g->queue, PICCO_PIPE_QUEUE); p += PICCO_PIPE_QUEUE;
    memcpy(p, g->qrot, PICCO_PIPE_QUEUE);  p += PICCO_PIPE_QUEUE;
    *p++ = g->phase;
    *p++ = g->paused_from;
    *p++ = g->src_r;
    *p++ = g->src_c;
    *p++ = (uint8_t)g->flow_r;
    *p++ = (uint8_t)g->flow_c;
    *p++ = g->flow_dir;
    *p++ = g->level;
    *p++ = g->best_level;
    *p++ = (uint8_t)(g->countdown & 0xFF);
    *p++ = (uint8_t)(g->countdown >> 8);
    *p++ = (uint8_t)(g->length & 0xFF);
    *p++ = (uint8_t)(g->length >> 8);
    *p++ = (uint8_t)(g->target & 0xFF);
    *p++ = (uint8_t)(g->target >> 8);
    for (int i = 0; i < 4; i++) *p++ = (uint8_t)(g->score >> (8 * i));
    for (int i = 0; i < 4; i++) *p++ = (uint8_t)(g->best >> (8 * i));
    *p++ = (uint8_t)(g->played & 0xFF);
    *p++ = (uint8_t)(g->played >> 8);
    for (int i = 0; i < 4; i++) *p++ = (uint8_t)(g->rng >> (8 * i));
    /* p - buf == n - 4 here; checksum fills the last 4. */
    uint32_t h = picco_pipe_fnv(buf, (int)(p - buf));
    for (int i = 0; i < 4; i++) *p++ = (uint8_t)(h >> (8 * i));
    return (int)(p - buf);
}

static int picco_pipe_unpack(picco_pipe_t *g, const uint8_t *buf, int len)
{
    int n = 4 + (int)sizeof(g->cell) + (int)sizeof(g->rot) +
            (int)sizeof(g->wet) + PICCO_PIPE_QUEUE * 2 + 33;
    if (len != n || buf[0] != 'P' || buf[1] != 'I' || buf[2] != 'P' ||
        buf[3] != PICCO_PIPE_SAVE_VER)
        return 0;
    uint32_t want = 0;
    for (int i = 0; i < 4; i++)
        want |= (uint32_t)buf[len - 4 + i] << (8 * i);
    if (picco_pipe_fnv(buf, len - 4) != want) return 0;

    picco_pipe_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = buf + 4;
    memcpy(t.cell, p, sizeof(t.cell)); p += sizeof(t.cell);
    memcpy(t.rot, p, sizeof(t.rot));   p += sizeof(t.rot);
    memcpy(t.wet, p, sizeof(t.wet));   p += sizeof(t.wet);
    memcpy(t.queue, p, PICCO_PIPE_QUEUE); p += PICCO_PIPE_QUEUE;
    memcpy(t.qrot, p, PICCO_PIPE_QUEUE);  p += PICCO_PIPE_QUEUE;
    t.phase = *p++;
    t.paused_from = *p++;
    t.src_r = *p++;
    t.src_c = *p++;
    t.flow_r = (int8_t)*p++;
    t.flow_c = (int8_t)*p++;
    t.flow_dir = *p++;
    t.level = *p++;
    t.best_level = *p++;
    t.countdown = (uint16_t)(p[0] | (p[1] << 8)); p += 2;
    t.length = (uint16_t)(p[0] | (p[1] << 8));    p += 2;
    t.target = (uint16_t)(p[0] | (p[1] << 8));    p += 2;
    for (int i = 0; i < 4; i++) t.score |= (uint32_t)p[i] << (8 * i);
    p += 4;
    for (int i = 0; i < 4; i++) t.best |= (uint32_t)p[i] << (8 * i);
    p += 4;
    t.played = (uint16_t)(p[0] | (p[1] << 8)); p += 2;
    for (int i = 0; i < 4; i++) t.rng |= (uint32_t)p[i] << (8 * i);
    p += 4;

    if (t.phase > PICCO_PIPE_OVER || t.level < 1 || t.level > 99 ||
        t.src_c != 0 || t.src_r >= PICCO_PIPE_H || t.flow_dir > 3 ||
        t.flow_r < -1 || t.flow_r >= PICCO_PIPE_H ||
        t.flow_c < -1 || t.flow_c >= PICCO_PIPE_W ||
        t.countdown > 600 || t.target < 1 || t.target > 200)
        return 0;
    if (t.cell[t.src_r * PICCO_PIPE_W] != PICCO_PIPE_SOURCE)
        return 0;
    int sources = 0, wet = 0;
    for (int i = 0; i < PICCO_PIPE_W * PICCO_PIPE_H; i++) {
        if (t.cell[i] > PICCO_PIPE_ROCK || t.rot[i] > 3 || t.wet[i] > 1)
            return 0;
        if (t.cell[i] == PICCO_PIPE_SOURCE) sources++;
        if (t.wet[i]) {
            wet++;
            if (t.cell[i] < PICCO_PIPE_STRAIGHT ||
                t.cell[i] > PICCO_PIPE_CROSS)
                return 0;
        }
    }
    if (sources != 1 || wet != t.length) return 0;
    for (int i = 0; i < PICCO_PIPE_QUEUE; i++)
        if (t.queue[i] < PICCO_PIPE_STRAIGHT ||
            t.queue[i] > PICCO_PIPE_CROSS || t.qrot[i] > 3)
            return 0;
    if (t.phase == PICCO_PIPE_BUILD || t.phase == PICCO_PIPE_FLOW) {
        t.paused_from = t.phase;
        t.phase = PICCO_PIPE_PAUSED;
    }
    *g = t;
    return 1;
}

#endif /* PICCO_PIPE_LOGIC_H */
