/* Klondike solitaire logic (Harry's pick, generic).
 * Pure header, host-tested in tests/test_picco_sol.c.
 * Cards 0..51: suit = card/13 (0 spades, 1 hearts, 2 diamonds,
 * 3 clubs), rank = card%13 + 1 (Ace..King). Hearts/diamonds red.
 * Piles: 0 stock, 1 waste, 2..5 foundations, 6..12 tableau.
 * Pile top is pile[p][n[p]-1]. Tableau face-up count is up[t];
 * the face-up cards are the top up[t] of the column.
 * Draw-1 or draw-3, unlimited stock recycles, multi-step undo
 * (32 snapshots; AUTO sweeps as one undo step). */
#ifndef PICCO_SOL_H
#define PICCO_SOL_H

#include <stdint.h>
#include <string.h>

#define PICCO_SOL_STOCK 0
#define PICCO_SOL_WASTE 1
#define PICCO_SOL_FOUND(i) (2 + (i))
#define PICCO_SOL_TAB(i) (6 + (i))
#define PICCO_SOL_PILES 13
#define PICCO_SOL_PILE_MAX 24   /* stock/waste 24, tableau 6+13=19 */
#define PICCO_SOL_HIST 32

#define PICCO_SOL_EV_MOVED 1
#define PICCO_SOL_EV_FLIP  2
#define PICCO_SOL_EV_WIN   4

typedef struct {
    uint8_t pile[PICCO_SOL_PILES][PICCO_SOL_PILE_MAX];
    uint8_t n[PICCO_SOL_PILES];
    uint8_t up[7];
    int moves;
    int won;
} picco_sol_snap_t;

typedef struct {
    uint8_t pile[PICCO_SOL_PILES][PICCO_SOL_PILE_MAX];
    uint8_t n[PICCO_SOL_PILES];
    uint8_t up[7];
    int moves;
    int won;
    int draw;                   /* 1 or 3 */
    uint32_t rng;
    picco_sol_snap_t hist[PICCO_SOL_HIST];
    int hist_n;
} picco_sol_t;

typedef struct { int src, index, dst; } picco_sol_hint_t;

static inline int picco_sol_rank(int card) { return card % 13 + 1; }
static inline int picco_sol_suit(int card) { return card / 13; }
static inline int picco_sol_red(int card)
{
    int s = picco_sol_suit(card);
    return s == 1 || s == 2;
}

static inline uint32_t picco_sol_rand(picco_sol_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline int picco_sol_foundation_count(const picco_sol_t *g)
{
    int c = 0;
    for (int i = 0; i < 4; i++) c += g->n[PICCO_SOL_FOUND(i)];
    return c;
}

static inline void picco_sol_init(picco_sol_t *g, uint32_t seed, int draw)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x50117u;
    g->draw = draw == 3 ? 3 : 1;
    uint8_t deck[52];
    for (int i = 0; i < 52; i++) deck[i] = (uint8_t)i;
    for (int i = 51; i > 0; i--) {          /* Fisher-Yates */
        int j = (int)(picco_sol_rand(g) % (uint32_t)(i + 1));
        uint8_t t = deck[i]; deck[i] = deck[j]; deck[j] = t;
    }
    int at = 0;
    for (int t = 0; t < 7; t++) {
        for (int k = 0; k <= t; k++)
            g->pile[PICCO_SOL_TAB(t)][g->n[PICCO_SOL_TAB(t)]++] = deck[at++];
        g->up[t] = 1;
    }
    while (at < 52)
        g->pile[PICCO_SOL_STOCK][g->n[PICCO_SOL_STOCK]++] = deck[at++];
}

static inline void picco_sol_push_undo(picco_sol_t *g)
{
    if (g->hist_n == PICCO_SOL_HIST) {      /* drop the oldest */
        memmove(&g->hist[0], &g->hist[1],
                sizeof(g->hist[0]) * (PICCO_SOL_HIST - 1));
        g->hist_n--;
    }
    picco_sol_snap_t *s = &g->hist[g->hist_n++];
    memcpy(s->pile, g->pile, sizeof(s->pile));
    memcpy(s->n, g->n, sizeof(s->n));
    memcpy(s->up, g->up, sizeof(s->up));
    s->moves = g->moves;
    s->won = g->won;
}

static inline int picco_sol_undo(picco_sol_t *g)
{
    if (!g->hist_n) return 0;
    picco_sol_snap_t *s = &g->hist[--g->hist_n];
    memcpy(g->pile, s->pile, sizeof(g->pile));
    memcpy(g->n, s->n, sizeof(g->n));
    memcpy(g->up, s->up, sizeof(g->up));
    g->moves = s->moves;
    g->won = s->won;
    return 1;
}

/* Can `card` (bottom of the moving stack) land on pile dst? */
static inline int picco_sol_can_land(const picco_sol_t *g, int card,
                                     int count, int dst)
{
    if (dst >= PICCO_SOL_FOUND(0) && dst <= PICCO_SOL_FOUND(3)) {
        if (count != 1) return 0;
        if (!g->n[dst]) return picco_sol_rank(card) == 1;
        int top = g->pile[dst][g->n[dst] - 1];
        return picco_sol_suit(top) == picco_sol_suit(card) &&
               picco_sol_rank(card) == picco_sol_rank(top) + 1;
    }
    if (dst >= PICCO_SOL_TAB(0) && dst <= PICCO_SOL_TAB(6)) {
        if (!g->n[dst]) return picco_sol_rank(card) == 13;
        int top = g->pile[dst][g->n[dst] - 1];
        return picco_sol_red(top) != picco_sol_red(card) &&
               picco_sol_rank(card) == picco_sol_rank(top) - 1;
    }
    return 0;
}

/* Is pile[src][index..] a movable stack? Waste/foundation: top
 * card only. Tableau: face-up run (already alternating by rule,
 * verified anyway so a corrupt state can't move garbage). */
static inline int picco_sol_movable(const picco_sol_t *g, int src,
                                    int index)
{
    if (src < 0 || src >= PICCO_SOL_PILES) return 0;
    if (index < 0 || index >= g->n[src]) return 0;
    if (src == PICCO_SOL_STOCK) return 0;
    if (src == PICCO_SOL_WASTE ||
        (src >= PICCO_SOL_FOUND(0) && src <= PICCO_SOL_FOUND(3)))
        return index == g->n[src] - 1;
    int t = src - PICCO_SOL_TAB(0);
    if (index < g->n[src] - g->up[t]) return 0;   /* face down */
    for (int i = index; i + 1 < g->n[src]; i++) {
        int a = g->pile[src][i], b = g->pile[src][i + 1];
        if (picco_sol_red(a) == picco_sol_red(b) ||
            picco_sol_rank(b) != picco_sol_rank(a) - 1)
            return 0;
    }
    return 1;
}

/* Move without undo bookkeeping (auto sweep shares one snapshot).
 * Returns event flags, 0 = illegal. */
static inline int picco_sol_move_raw(picco_sol_t *g, int src, int index,
                                     int dst)
{
    if (src == dst || !picco_sol_movable(g, src, index)) return 0;
    int count = g->n[src] - index;
    if (!picco_sol_can_land(g, g->pile[src][index], count, dst)) return 0;
    if (g->n[dst] + count > PICCO_SOL_PILE_MAX) return 0;
    for (int i = 0; i < count; i++)
        g->pile[dst][g->n[dst]++] = g->pile[src][index + i];
    g->n[src] = (uint8_t)index;
    int ev = PICCO_SOL_EV_MOVED;
    if (src >= PICCO_SOL_TAB(0) && src <= PICCO_SOL_TAB(6)) {
        int t = src - PICCO_SOL_TAB(0);
        g->up[t] = (uint8_t)(g->up[t] - count);
        if (g->n[src] && !g->up[t]) { g->up[t] = 1; ev |= PICCO_SOL_EV_FLIP; }
    }
    if (dst >= PICCO_SOL_TAB(0) && dst <= PICCO_SOL_TAB(6))
        g->up[dst - PICCO_SOL_TAB(0)] =
            (uint8_t)(g->up[dst - PICCO_SOL_TAB(0)] + count);
    g->moves++;
    if (!g->won && picco_sol_foundation_count(g) == 52) {
        g->won = 1;
        ev |= PICCO_SOL_EV_WIN;
    }
    return ev;
}

static inline int picco_sol_move(picco_sol_t *g, int src, int index,
                                 int dst)
{
    /* Validate before pushing undo: illegal taps cost nothing. */
    if (src == dst || !picco_sol_movable(g, src, index)) return 0;
    int count = g->n[src] - index;
    if (!picco_sol_can_land(g, g->pile[src][index], count, dst)) return 0;
    picco_sol_push_undo(g);
    return picco_sol_move_raw(g, src, index, dst);
}

/* Tap the stock: flip draw cards to waste, or recycle the waste
 * back (same order) when the stock is empty. */
static inline int picco_sol_draw(picco_sol_t *g)
{
    if (!g->n[PICCO_SOL_STOCK] && !g->n[PICCO_SOL_WASTE]) return 0;
    picco_sol_push_undo(g);
    if (g->n[PICCO_SOL_STOCK]) {
        int k = g->draw < g->n[PICCO_SOL_STOCK] ? g->draw
                                                : g->n[PICCO_SOL_STOCK];
        for (int i = 0; i < k; i++)
            g->pile[PICCO_SOL_WASTE][g->n[PICCO_SOL_WASTE]++] =
                g->pile[PICCO_SOL_STOCK][--g->n[PICCO_SOL_STOCK]];
    } else {
        while (g->n[PICCO_SOL_WASTE])
            g->pile[PICCO_SOL_STOCK][g->n[PICCO_SOL_STOCK]++] =
                g->pile[PICCO_SOL_WASTE][--g->n[PICCO_SOL_WASTE]];
    }
    g->moves++;
    return PICCO_SOL_EV_MOVED;
}

/* Sweep every waste/tableau top card that can go home, repeatedly.
 * One undo step for the whole sweep. Returns cards moved. */
static inline int picco_sol_auto(picco_sol_t *g)
{
    int moved = 0, again = 1;
    int pushed = 0;
    while (again) {
        again = 0;
        for (int src = PICCO_SOL_WASTE; src < PICCO_SOL_PILES; src++) {
            if (src >= PICCO_SOL_FOUND(0) && src <= PICCO_SOL_FOUND(3))
                continue;
            if (!g->n[src]) continue;
            int index = g->n[src] - 1;
            if (!picco_sol_movable(g, src, index)) continue;
            for (int f = 0; f < 4; f++) {
                int dst = PICCO_SOL_FOUND(f);
                if (!picco_sol_can_land(g, g->pile[src][index], 1, dst))
                    continue;
                if (!pushed) { picco_sol_push_undo(g); pushed = 1; }
                if (picco_sol_move_raw(g, src, index, dst)) {
                    moved++;
                    again = 1;
                }
                break;
            }
        }
    }
    return moved;
}

/* Best next move: home first, then a tableau move that flips a
 * card, waste to tableau, tableau shuffle, King to empty (only
 * when it flips or comes from waste), then draw/recycle. */
static inline int picco_sol_hint(const picco_sol_t *g,
                                 picco_sol_hint_t *h)
{
    /* 1. Anything home. */
    for (int src = PICCO_SOL_WASTE; src < PICCO_SOL_PILES; src++) {
        if (src >= PICCO_SOL_FOUND(0) && src <= PICCO_SOL_FOUND(3))
            continue;
        if (!g->n[src]) continue;
        int index = g->n[src] - 1;
        if (!picco_sol_movable(g, src, index)) continue;
        for (int f = 0; f < 4; f++)
            if (picco_sol_can_land(g, g->pile[src][index], 1,
                                   PICCO_SOL_FOUND(f))) {
                h->src = src; h->index = index;
                h->dst = PICCO_SOL_FOUND(f);
                return 1;
            }
    }
    /* 2..4. Tableau-bound moves, best class first. */
    for (int pass = 0; pass < 3; pass++) {
        for (int src = PICCO_SOL_WASTE; src < PICCO_SOL_PILES; src++) {
            if (src >= PICCO_SOL_FOUND(0) && src <= PICCO_SOL_FOUND(3))
                continue;
            if (!g->n[src]) continue;
            int first = src == PICCO_SOL_WASTE ? g->n[src] - 1
                        : g->n[src] - g->up[src - PICCO_SOL_TAB(0)];
            for (int index = first; index < g->n[src]; index++) {
                if (!picco_sol_movable(g, src, index)) continue;
                int flips = src >= PICCO_SOL_TAB(0) && index > 0 &&
                    index == g->n[src] - g->up[src - PICCO_SOL_TAB(0)];
                for (int t = 0; t < 7; t++) {
                    int dst = PICCO_SOL_TAB(t);
                    if (dst == src) continue;
                    if (!picco_sol_can_land(g, g->pile[src][index],
                                            g->n[src] - index, dst))
                        continue;
                    int empty = !g->n[dst];
                    int cls = flips ? 0
                            : src == PICCO_SOL_WASTE ? 1
                            : empty ? 2 : 1;
                    /* Pointless: whole column to an empty column. */
                    if (empty && src >= PICCO_SOL_TAB(0) && index == 0)
                        continue;
                    if (cls != pass) continue;
                    h->src = src; h->index = index; h->dst = dst;
                    return 1;
                }
            }
        }
    }
    /* 5. Draw or recycle. */
    if (g->n[PICCO_SOL_STOCK] || g->n[PICCO_SOL_WASTE]) {
        h->src = PICCO_SOL_STOCK; h->index = 0; h->dst = PICCO_SOL_WASTE;
        return 1;
    }
    return 0;
}

/* Save blob for NVS: magic, draw, moves, pile counts, face-up
 * counts, all 52 cards in pile order, checksum. Unpack validates
 * uniqueness and pile rules; corrupt/torn blobs are refused. */
#define PICCO_SOL_SAVE_SIZE 84
static inline void picco_sol_fix_checksum(uint8_t *buf)
{
    uint8_t sum = 0;
    for (int i = 0; i < PICCO_SOL_SAVE_SIZE - 1; i++)
        sum = (uint8_t)(sum + buf[i] * 31 + i);
    buf[PICCO_SOL_SAVE_SIZE - 1] = sum;
}

static inline int picco_sol_pack(const picco_sol_t *g, uint8_t *buf,
                                 int cap)
{
    if (cap < PICCO_SOL_SAVE_SIZE) return 0;
    memset(buf, 0, PICCO_SOL_SAVE_SIZE);
    memcpy(buf, "SOL1", 4);
    buf[4] = (uint8_t)g->draw;
    uint32_t moves = (uint32_t)g->moves;
    memcpy(buf + 5, &moves, 4);
    memcpy(buf + 9, g->n, PICCO_SOL_PILES);          /* 9..21 */
    memcpy(buf + 22, g->up, 7);                      /* 22..28 */
    int at = 29;
    for (int p = 0; p < PICCO_SOL_PILES; p++)
        for (int i = 0; i < g->n[p]; i++)
            buf[at++] = g->pile[p][i];
    if (at != 29 + 52) return 0;    /* not a full deck: don't save */
    picco_sol_fix_checksum(buf);
    return PICCO_SOL_SAVE_SIZE;
}

static inline int picco_sol_unpack(picco_sol_t *g, const uint8_t *buf,
                                   int len, uint32_t seed)
{
    if (!buf || len < PICCO_SOL_SAVE_SIZE) return 0;
    if (memcmp(buf, "SOL1", 4) != 0) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < PICCO_SOL_SAVE_SIZE - 1; i++)
        sum = (uint8_t)(sum + buf[i] * 31 + i);
    if (sum != buf[PICCO_SOL_SAVE_SIZE - 1]) return 0;
    if (buf[4] != 1 && buf[4] != 3) return 0;
    uint32_t moves;
    memcpy(&moves, buf + 5, 4);
    if (moves > 1000000u) return 0;
    int total = 0;
    for (int p = 0; p < PICCO_SOL_PILES; p++) {
        if (buf[9 + p] > PICCO_SOL_PILE_MAX) return 0;
        total += buf[9 + p];
    }
    if (total != 52) return 0;
    for (int t = 0; t < 7; t++)
        if (buf[22 + t] > buf[9 + PICCO_SOL_TAB(t)] ||
            (buf[9 + PICCO_SOL_TAB(t)] && !buf[22 + t]))
            return 0;
    memset(g, 0, sizeof(*g));
    g->draw = buf[4];
    g->moves = (int)moves;
    g->rng = seed ? seed : 0x50117u;
    memcpy(g->n, buf + 9, PICCO_SOL_PILES);
    memcpy(g->up, buf + 22, 7);
    int seen[52] = {0};
    int at = 29;
    for (int p = 0; p < PICCO_SOL_PILES; p++)
        for (int i = 0; i < g->n[p]; i++) {
            int c = buf[at++];
            if (c >= 52 || seen[c]) return 0;
            seen[c] = 1;
            g->pile[p][i] = (uint8_t)c;
        }
    /* Foundations must be one suit ascending from Ace; tableau
     * face-up runs must alternate descending. */
    for (int f = 0; f < 4; f++) {
        int p = PICCO_SOL_FOUND(f);
        for (int i = 0; i < g->n[p]; i++)
            if (picco_sol_rank(g->pile[p][i]) != i + 1 ||
                (i && picco_sol_suit(g->pile[p][i]) !=
                          picco_sol_suit(g->pile[p][0])))
                return 0;
    }
    for (int t = 0; t < 7; t++) {
        int p = PICCO_SOL_TAB(t);
        int first = g->n[p] - g->up[t];
        for (int i = first; i + 1 < g->n[p]; i++) {
            int a = g->pile[p][i], b = g->pile[p][i + 1];
            if (picco_sol_red(a) == picco_sol_red(b) ||
                picco_sol_rank(b) != picco_sol_rank(a) - 1)
                return 0;
        }
    }
    g->won = picco_sol_foundation_count(g) == 52;
    return 1;
}

#endif
