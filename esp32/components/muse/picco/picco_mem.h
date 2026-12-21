/* Memory Match: flip pairs of dash/manga symbol cards, pure
 * logic, no platform deps. Easy 4x3 / Med 4x4 / Hard 6x4.
 * A mismatch stays face up as "pending" until the UI resolves
 * it after a pause; taps are ignored while pending. Match
 * streaks earn combo score. Best moves/time per size and
 * played/won survive new games. Host-tested in
 * tests/test_picco_mem.c. */
#ifndef PICCO_MEM_H
#define PICCO_MEM_H

#include <stdint.h>
#include <string.h>

#define PICCO_MEM_EASY 0
#define PICCO_MEM_MED  1
#define PICCO_MEM_HARD 2
#define PICCO_MEM_SIZES 3

#define PICCO_MEM_PLAYING 0
#define PICCO_MEM_WON     1

#define PICCO_MEM_DOWN    0
#define PICCO_MEM_UP      1
#define PICCO_MEM_MATCHED 2

/* picco_mem_flip results */
#define PICCO_MEM_FIRST    0
#define PICCO_MEM_MATCH    1
#define PICCO_MEM_MISMATCH 2
#define PICCO_MEM_WIN      3
#define PICCO_MEM_IGNORED  4

#define PICCO_MEM_MAX_CARDS 24
#define PICCO_MEM_SYMBOLS   12
#define PICCO_MEM_SAVE_MAX  160

static const char *const PICCO_MEM_SYMBOL_NAMES[PICCO_MEM_SYMBOLS] = {
    "DASH", "MOON", "STAR", "HEART", "BOOK", "FISH",
    "FLOWER", "CROWN", "ROCKET", "CAT", "BUBBLE", "KEY",
};
static inline const char *picco_mem_symbol_name(int s)
{
    return (s >= 0 && s < PICCO_MEM_SYMBOLS)
               ? PICCO_MEM_SYMBOL_NAMES[s] : "?";
}

static inline int picco_mem_cols(int size)
{
    return size == PICCO_MEM_EASY || size == PICCO_MEM_MED ? 4
           : size == PICCO_MEM_HARD ? 6 : 0;
}
static inline int picco_mem_rows(int size)
{
    return size == PICCO_MEM_EASY ? 3
           : size == PICCO_MEM_MED || size == PICCO_MEM_HARD ? 4 : 0;
}
static inline int picco_mem_cards(int size)
{
    return picco_mem_cols(size) * picco_mem_rows(size);
}
static inline int picco_mem_pairs(int size)
{
    return picco_mem_cards(size) / 2;
}

typedef struct {
    int8_t  size;                 /* EASY / MED / HARD */
    int8_t  status;               /* PLAYING / WON */
    int8_t  first;                /* face-up first card, -1 none */
    int8_t  pend_a, pend_b;       /* mismatch pair awaiting flip-down */
    int32_t moves;                /* pair attempts */
    int32_t matches;
    int32_t streak;               /* consecutive matches */
    int32_t best_streak;
    int32_t score;
    int32_t elapsed_s;            /* banked by the UI timer */
    uint8_t deck[PICCO_MEM_MAX_CARDS];   /* symbol id per card */
    uint8_t state[PICCO_MEM_MAX_CARDS];  /* DOWN / UP / MATCHED */
    /* Lifetime per size, preserved across new games. */
    int32_t best_moves[PICCO_MEM_SIZES]; /* 0 = none yet */
    int32_t best_time[PICCO_MEM_SIZES];
    int32_t played[PICCO_MEM_SIZES];
    int32_t won[PICCO_MEM_SIZES];
} picco_mem_t;

static inline uint32_t picco_mem_rand(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

static inline void picco_mem_new(picco_mem_t *g, int size,
                                 uint32_t seed)
{
    int32_t best_moves[PICCO_MEM_SIZES], best_time[PICCO_MEM_SIZES];
    int32_t played[PICCO_MEM_SIZES], won[PICCO_MEM_SIZES];
    memcpy(best_moves, g->best_moves, sizeof(best_moves));
    memcpy(best_time, g->best_time, sizeof(best_time));
    memcpy(played, g->played, sizeof(played));
    memcpy(won, g->won, sizeof(won));
    memset(g, 0, sizeof(*g));
    memcpy(g->best_moves, best_moves, sizeof(best_moves));
    memcpy(g->best_time, best_time, sizeof(best_time));
    memcpy(g->played, played, sizeof(played));
    memcpy(g->won, won, sizeof(won));
    if (size < 0 || size >= PICCO_MEM_SIZES) size = PICCO_MEM_EASY;
    g->size = (int8_t)size;
    g->first = -1;
    g->pend_a = -1;
    g->pend_b = -1;
    int cards = picco_mem_cards(size);
    for (int i = 0; i < cards; i++) g->deck[i] = (uint8_t)(i / 2);
    uint32_t s = seed ? seed : 0x9E3779B9u;
    s ^= (uint32_t)(size + 1) * 2654435761u;
    if (!s) s = 0x1234567u;
    for (int i = cards - 1; i > 0; i--) {          /* Fisher-Yates */
        int j = (int)(picco_mem_rand(&s) % (uint32_t)(i + 1));
        uint8_t t = g->deck[i]; g->deck[i] = g->deck[j]; g->deck[j] = t;
    }
    g->played[size]++;
}

static inline int picco_mem_flip(picco_mem_t *g, int idx)
{
    int cards = picco_mem_cards(g->size);
    if (g->status != PICCO_MEM_PLAYING) return PICCO_MEM_IGNORED;
    if (idx < 0 || idx >= cards) return PICCO_MEM_IGNORED;
    if (g->pend_a >= 0) return PICCO_MEM_IGNORED;  /* pause first */
    if (g->state[idx] != PICCO_MEM_DOWN) return PICCO_MEM_IGNORED;
    g->state[idx] = PICCO_MEM_UP;
    if (g->first < 0) {
        g->first = (int8_t)idx;
        return PICCO_MEM_FIRST;
    }
    int a = g->first;
    g->first = -1;
    g->moves++;
    if (g->deck[a] == g->deck[idx]) {
        g->state[a] = PICCO_MEM_MATCHED;
        g->state[idx] = PICCO_MEM_MATCHED;
        g->matches++;
        g->streak++;
        if (g->streak > g->best_streak) g->best_streak = g->streak;
        g->score += 100 + (g->streak - 1) * 25;    /* combo bonus */
        if (g->matches >= picco_mem_pairs(g->size)) {
            g->status = PICCO_MEM_WON;
            g->won[g->size]++;
            if (!g->best_moves[g->size] ||
                g->moves < g->best_moves[g->size])
                g->best_moves[g->size] = g->moves;
            if (g->elapsed_s > 0 &&
                (!g->best_time[g->size] ||
                 g->elapsed_s < g->best_time[g->size]))
                g->best_time[g->size] = g->elapsed_s;
            return PICCO_MEM_WIN;
        }
        return PICCO_MEM_MATCH;
    }
    g->streak = 0;
    g->pend_a = (int8_t)a;
    g->pend_b = (int8_t)idx;
    return PICCO_MEM_MISMATCH;
}

/* Flip a pending mismatch back down. 1 if there was one. */
static inline int picco_mem_resolve(picco_mem_t *g)
{
    if (g->pend_a < 0) return 0;
    g->state[g->pend_a] = PICCO_MEM_DOWN;
    g->state[g->pend_b] = PICCO_MEM_DOWN;
    g->pend_a = -1;
    g->pend_b = -1;
    return 1;
}

/* ── Save blob: magic + fields + FNV checksum ─────────────────────── */
static inline int picco_mem_pack(const picco_mem_t *g, uint8_t *out,
                                 int cap)
{
    int len = 4 + 5 + 6 * 4 + 2 * PICCO_MEM_MAX_CARDS +
              4 * PICCO_MEM_SIZES * 4 + 4;
    if (cap < len) return -1;
    uint8_t *p = out;
    memcpy(p, "MM01", 4); p += 4;
    *p++ = (uint8_t)g->size; *p++ = (uint8_t)g->status;
    *p++ = (uint8_t)g->first; *p++ = (uint8_t)g->pend_a;
    *p++ = (uint8_t)g->pend_b;
    const int32_t fields[6] = {g->moves, g->matches, g->streak,
                               g->best_streak, g->score, g->elapsed_s};
    memcpy(p, fields, sizeof(fields)); p += sizeof(fields);
    memcpy(p, g->deck, PICCO_MEM_MAX_CARDS); p += PICCO_MEM_MAX_CARDS;
    memcpy(p, g->state, PICCO_MEM_MAX_CARDS); p += PICCO_MEM_MAX_CARDS;
    memcpy(p, g->best_moves, sizeof(g->best_moves));
    p += sizeof(g->best_moves);
    memcpy(p, g->best_time, sizeof(g->best_time));
    p += sizeof(g->best_time);
    memcpy(p, g->played, sizeof(g->played)); p += sizeof(g->played);
    memcpy(p, g->won, sizeof(g->won)); p += sizeof(g->won);
    uint32_t h = 2166136261u;
    for (uint8_t *q = out; q < p; q++) { h ^= *q; h *= 16777619u; }
    memcpy(p, &h, 4); p += 4;
    return (int)(p - out);
}

static inline int picco_mem_unpack(picco_mem_t *g, const uint8_t *in,
                                   int len)
{
    int want = 4 + 5 + 6 * 4 + 2 * PICCO_MEM_MAX_CARDS +
               4 * PICCO_MEM_SIZES * 4 + 4;
    if (len != want || memcmp(in, "MM01", 4) != 0) return 0;
    uint32_t h = 2166136261u, stored;
    for (int i = 0; i < len - 4; i++) { h ^= in[i]; h *= 16777619u; }
    memcpy(&stored, in + len - 4, 4);
    if (h != stored) return 0;
    picco_mem_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = in + 4;
    t.size = (int8_t)*p++; t.status = (int8_t)*p++;
    t.first = (int8_t)*p++; t.pend_a = (int8_t)*p++;
    t.pend_b = (int8_t)*p++;
    int32_t fields[6];
    memcpy(fields, p, sizeof(fields)); p += sizeof(fields);
    t.moves = fields[0]; t.matches = fields[1]; t.streak = fields[2];
    t.best_streak = fields[3]; t.score = fields[4];
    t.elapsed_s = fields[5];
    memcpy(t.deck, p, PICCO_MEM_MAX_CARDS); p += PICCO_MEM_MAX_CARDS;
    memcpy(t.state, p, PICCO_MEM_MAX_CARDS); p += PICCO_MEM_MAX_CARDS;
    memcpy(t.best_moves, p, sizeof(t.best_moves));
    p += sizeof(t.best_moves);
    memcpy(t.best_time, p, sizeof(t.best_time));
    p += sizeof(t.best_time);
    memcpy(t.played, p, sizeof(t.played)); p += sizeof(t.played);
    memcpy(t.won, p, sizeof(t.won));
    int cards = picco_mem_cards(t.size);
    if (!cards || (t.status != PICCO_MEM_PLAYING &&
                   t.status != PICCO_MEM_WON))
        return 0;
    if (t.moves < 0 || t.matches < 0 ||
        t.matches > picco_mem_pairs(t.size) || t.moves < t.matches ||
        t.streak < 0 || t.best_streak < t.streak || t.score < 0 ||
        t.elapsed_s < 0)
        return 0;
    for (int i = 0; i < PICCO_MEM_SIZES; i++)
        if (t.best_moves[i] < 0 || t.best_time[i] < 0 ||
            t.played[i] < 0 || t.won[i] < 0 || t.won[i] > t.played[i])
            return 0;
    /* Deck: each in-range symbol exactly twice, rest untouched. */
    int count[PICCO_MEM_SYMBOLS] = {0};
    int matched = 0, up = 0;
    for (int i = 0; i < PICCO_MEM_MAX_CARDS; i++) {
        if (i >= cards) {
            if (t.deck[i] != 0 || t.state[i] != PICCO_MEM_DOWN)
                return 0;
            continue;
        }
        if (t.deck[i] >= picco_mem_pairs(t.size)) return 0;
        count[t.deck[i]]++;
        if (t.state[i] > PICCO_MEM_MATCHED) return 0;
        if (t.state[i] == PICCO_MEM_MATCHED) matched++;
        if (t.state[i] == PICCO_MEM_UP) up++;
    }
    for (int s = 0; s < picco_mem_pairs(t.size); s++)
        if (count[s] != 2) return 0;
    /* Matched cards come in same-symbol pairs, count = matches. */
    if (matched != t.matches * 2) return 0;
    for (int i = 0; i < cards; i++)
        if (t.state[i] == PICCO_MEM_MATCHED) {
            int mate = 0;
            for (int j = 0; j < cards; j++)
                if (j != i && t.deck[j] == t.deck[i] &&
                    t.state[j] == PICCO_MEM_MATCHED)
                    mate = 1;
            if (!mate) return 0;
        }
    /* Face-up shape: none, one first, or a pending mismatch. */
    if (t.pend_a >= 0) {
        if (t.pend_b < 0 || t.pend_a >= cards || t.pend_b >= cards ||
            t.pend_a == t.pend_b || t.first != -1 || up != 2 ||
            t.state[t.pend_a] != PICCO_MEM_UP ||
            t.state[t.pend_b] != PICCO_MEM_UP ||
            t.deck[t.pend_a] == t.deck[t.pend_b])
            return 0;
    } else if (t.pend_b != -1) {
        return 0;
    } else if (t.first >= 0) {
        if (t.first >= cards || up != 1 ||
            t.state[t.first] != PICCO_MEM_UP)
            return 0;
    } else if (up != 0) {
        return 0;
    }
    if ((t.status == PICCO_MEM_WON) !=
        (t.matches == picco_mem_pairs(t.size)))
        return 0;
    *g = t;
    return 1;
}

#endif
