/* Big 2, Vietnamese Tien Len style — pure logic, host-testable.
 *
 * Rules (standard VN, documented in-game): rank 3 low, 2 high;
 * suits spade < club < diamond < heart. Holder of the 3 of spades
 * leads the first trick and must include it. Combos: single, pair,
 * triple, sequence of 3+ (no 2s), four of a kind, and 3+ consecutive
 * pairs. Bombs (four of a kind / consecutive pairs) chop a single 2;
 * 4+ consecutive pairs also chop a pair of 2s. Bomb hierarchy:
 * 3 pairs < four of a kind < 4 pairs < 5 pairs. Passing locks you
 * out until the trick closes. Instant wins on the deal: four 2s,
 * six pairs, dragon (3..A all present).
 *
 * Round scoring: losers pay cards left (doubled at 10+ cards) plus
 * 2 per 2 still held; the winner collects the total. First to
 * PICCO_BIG2_TARGET match points wins the match.
 *
 * Card ids match picco_sol.h so sol_card() can draw them:
 * rank = id % 13 + 1 (1=A .. 13=K), suit = id / 13
 * (0 spade, 1 heart, 2 diamond, 3 club).
 */
#ifndef PICCO_BIG2_H
#define PICCO_BIG2_H

#include <stdint.h>
#include <string.h>

#define PICCO_BIG2_TARGET 100
#define PICCO_BIG2_SAVE_LEN 220

enum {
    PICCO_BIG2_OK = 0,
    PICCO_BIG2_ERR_TURN = -1,
    PICCO_BIG2_ERR_COMBO = -2,
    PICCO_BIG2_ERR_BEAT = -3,
    PICCO_BIG2_ERR_FIRST = -4,   /* first play must include 3 of spades */
    PICCO_BIG2_ERR_PASS = -5,    /* cannot pass on your own lead */
    PICCO_BIG2_ERR_OVER = -6
};

enum {
    PICCO_BIG2_SINGLE = 1,
    PICCO_BIG2_PAIR,
    PICCO_BIG2_TRIPLE,
    PICCO_BIG2_SEQ,
    PICCO_BIG2_BOMB4,
    PICCO_BIG2_PAIRS
};

typedef struct {
    int type;
    int n;        /* card count */
    int top;      /* strength of the deciding card */
    int bomb;     /* 0 none; 1 = 3 pairs, 2 = four, 3 = 4 pairs, 4 = 5 */
} picco_big2_combo_t;

typedef struct {
    int hand[4][13];
    int n[4];
    int turn;
    int trick[13];
    int trick_n;
    int trick_owner;     /* -1 when leading fresh */
    int passed[4];
    int first;           /* first play of the round still owed */
    int over;            /* round over */
    int match_over;
    int winner;          /* -1 until round over */
    int instant_win;
    int score[4];
    int last_penalty[4];
    int round_no;
    int rounds_won[4];
    uint32_t rng;
} picco_big2_t;

static inline int picco_big2_rankval(int card)
{
    int r = card % 13 + 1;              /* 1=A 2=2 3..13 */
    if (r == 2) return 12;              /* 2 highest */
    if (r == 1) return 11;              /* then A */
    return r - 3;                       /* 3 -> 0 .. K -> 10 */
}
static inline int picco_big2_suitord(int card)
{
    static const int ord[4] = {0, 3, 2, 1};  /* S H D C -> S<C<D<H */
    return ord[card / 13];
}
static inline int picco_big2_strength(int card)
{
    return picco_big2_rankval(card) * 4 + picco_big2_suitord(card);
}
#define PICCO_BIG2_THREE_SPADES 2       /* rank 3, suit 0 */

static inline uint32_t picco_big2_rand(picco_big2_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void picco_big2_sort_hand(picco_big2_t *g, int p)
{
    for (int i = 1; i < g->n[p]; i++) {
        int c = g->hand[p][i], j = i - 1;
        while (j >= 0 &&
               picco_big2_strength(g->hand[p][j]) >
                   picco_big2_strength(c)) {
            g->hand[p][j + 1] = g->hand[p][j];
            j--;
        }
        g->hand[p][j + 1] = c;
    }
}

/* Classify a set of cards. Returns 1 and fills *out when legal. */
static inline int picco_big2_classify(const int *cards, int n,
                                      picco_big2_combo_t *out)
{
    if (n < 1 || n > 13) return 0;
    int cnt[13] = {0};
    int top = -1;
    for (int i = 0; i < n; i++) {
        int c = cards[i];
        if (c < 0 || c > 51) return 0;
        for (int j = 0; j < i; j++)
            if (cards[j] == c) return 0;        /* duplicate */
        cnt[picco_big2_rankval(c)]++;
        int s = picco_big2_strength(c);
        if (s > top) top = s;
    }
    out->n = n;
    out->top = top;
    out->bomb = 0;
    if (n == 1) { out->type = PICCO_BIG2_SINGLE; return 1; }
    /* Same-rank groups. */
    int groups = 0, grank = -1;
    for (int r = 0; r < 13; r++)
        if (cnt[r]) { groups++; grank = r; }
    if (groups == 1) {
        if (n == 2) { out->type = PICCO_BIG2_PAIR; return 1; }
        if (n == 3) { out->type = PICCO_BIG2_TRIPLE; return 1; }
        if (n == 4) {
            out->type = PICCO_BIG2_BOMB4;
            out->bomb = 2;
            return 1;
        }
        return 0;
    }
    /* Sequence: one per rank, consecutive, no 2s (rankval 12). */
    if (n >= 3) {
        int lo = 13, hi = -1, ok = 1;
        for (int r = 0; r < 13; r++) {
            if (cnt[r] > 1) ok = 0;
            if (cnt[r]) { if (r < lo) lo = r; if (r > hi) hi = r; }
        }
        if (ok && hi <= 11 && hi - lo == n - 1) {
            out->type = PICCO_BIG2_SEQ;
            return 1;
        }
    }
    /* Consecutive pairs: 3+ ranks, two each, no 2s. */
    if (n >= 6 && (n % 2) == 0) {
        int lo = 13, hi = -1, ok = 1;
        for (int r = 0; r < 13; r++) {
            if (cnt[r] && cnt[r] != 2) ok = 0;
            if (cnt[r]) { if (r < lo) lo = r; if (r > hi) hi = r; }
        }
        if (ok && hi <= 11 && hi - lo == n / 2 - 1) {
            out->type = PICCO_BIG2_PAIRS;
            out->bomb = n / 2 - 2;      /* 3 pairs=1, 4=2... lift below */
            if (out->bomb >= 2) out->bomb++;  /* four-of-kind sits at 2 */
            return 1;
        }
    }
    (void)grank;
    return 0;
}

/* Can combo a be played over combo b? */
static inline int picco_big2_beats(const picco_big2_combo_t *a,
                                   const picco_big2_combo_t *b)
{
    if (a->bomb && b->bomb) {
        if (a->bomb != b->bomb) return a->bomb > b->bomb;
        return a->top > b->top;
    }
    if (a->bomb) {
        /* Chop: any bomb over a single 2; 4+ pairs over a pair of 2s. */
        if (b->type == PICCO_BIG2_SINGLE && b->top >= 48) return 1;
        if (b->type == PICCO_BIG2_PAIR && b->top >= 48 && a->bomb >= 3)
            return 1;
        return 0;
    }
    if (b->bomb) return 0;
    if (a->type != b->type || a->n != b->n) return 0;
    return a->top > b->top;
}

static inline int picco_big2_instant(const int *cards, int n)
{
    if (n != 13) return 0;
    int cnt[13] = {0};
    for (int i = 0; i < n; i++) cnt[picco_big2_rankval(cards[i])]++;
    if (cnt[12] == 4) return 1;                 /* four 2s */
    int pairs = 0, dragon = 1;
    for (int r = 0; r < 13; r++) if (cnt[r] >= 2) pairs++;
    if (pairs >= 6) return 1;                   /* six pairs */
    for (int r = 0; r <= 11; r++) if (!cnt[r]) dragon = 0;
    return dragon;                              /* 3..A all present */
}

static inline int picco_big2_penalty(const picco_big2_t *g, int p)
{
    int pen = g->n[p];
    if (pen >= 10) pen *= 2;
    for (int i = 0; i < g->n[p]; i++)
        if (picco_big2_rankval(g->hand[p][i]) == 12) pen += 2;
    return pen;
}

static inline void picco_big2_finish_round(picco_big2_t *g, int winner)
{
    g->over = 1;
    g->winner = winner;
    g->rounds_won[winner]++;
    int total = 0;
    for (int p = 0; p < 4; p++) {
        g->last_penalty[p] = p == winner ? 0 : picco_big2_penalty(g, p);
        total += g->last_penalty[p];
        g->score[p] -= g->last_penalty[p];
    }
    g->score[winner] += total;
    if (g->score[winner] >= PICCO_BIG2_TARGET) g->match_over = 1;
}

static inline void picco_big2_deal(picco_big2_t *g)
{
    int deck[52];
    for (int i = 0; i < 52; i++) deck[i] = i;
    for (int i = 51; i > 0; i--) {
        int j = (int)(picco_big2_rand(g) % (uint32_t)(i + 1));
        int t = deck[i]; deck[i] = deck[j]; deck[j] = t;
    }
    for (int p = 0; p < 4; p++) {
        g->n[p] = 13;
        for (int i = 0; i < 13; i++) g->hand[p][i] = deck[p * 13 + i];
        picco_big2_sort_hand(g, p);
        g->passed[p] = 0;
        g->last_penalty[p] = 0;
    }
    g->trick_n = 0;
    g->trick_owner = -1;
    g->first = 1;
    g->over = 0;
    g->winner = -1;
    g->instant_win = 0;
    g->turn = 0;
    for (int p = 0; p < 4; p++)
        for (int i = 0; i < 13; i++)
            if (g->hand[p][i] == PICCO_BIG2_THREE_SPADES) g->turn = p;
    for (int p = 0; p < 4; p++) {
        if (picco_big2_instant(g->hand[p], 13)) {
            g->instant_win = 1;
            picco_big2_finish_round(g, p);
            return;
        }
    }
}

static inline void picco_big2_new_match(picco_big2_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0xB162u;
    g->round_no = 1;
    picco_big2_deal(g);
}

static inline void picco_big2_next_round(picco_big2_t *g)
{
    if (g->match_over) {          /* fresh match, keep the rng stream */
        uint32_t rng = g->rng;
        memset(g, 0, sizeof(*g));
        g->rng = rng;
        g->round_no = 1;
    } else {
        g->round_no++;
    }
    picco_big2_deal(g);
}

/* Advance turn; close the trick when it comes back to its owner. */
static inline void picco_big2_advance(picco_big2_t *g)
{
    for (int step = 0; step < 4; step++) {
        g->turn = (g->turn + 1) % 4;
        if (g->trick_n > 0 && g->turn == g->trick_owner) {
            g->trick_n = 0;
            g->trick_owner = -1;
            for (int p = 0; p < 4; p++) g->passed[p] = 0;
            return;               /* owner leads fresh */
        }
        if (!g->passed[g->turn] && g->n[g->turn] > 0) return;
    }
}

/* mask selects cards from hand[p] by index. */
static inline int picco_big2_play(picco_big2_t *g, int p, unsigned mask)
{
    if (g->over) return PICCO_BIG2_ERR_OVER;
    if (p != g->turn) return PICCO_BIG2_ERR_TURN;
    int cards[13] = {0}, cn = 0;
    for (int i = 0; i < g->n[p]; i++)
        if (mask & (1u << i)) cards[cn++] = g->hand[p][i];
    picco_big2_combo_t combo;
    if (!picco_big2_classify(cards, cn, &combo))
        return PICCO_BIG2_ERR_COMBO;
    if (g->first) {
        int has = 0;
        for (int i = 0; i < cn; i++)
            if (cards[i] == PICCO_BIG2_THREE_SPADES) has = 1;
        if (!has) return PICCO_BIG2_ERR_FIRST;
    }
    if (g->trick_n > 0) {
        picco_big2_combo_t cur;
        if (!picco_big2_classify(g->trick, g->trick_n, &cur) ||
            !picco_big2_beats(&combo, &cur))
            return PICCO_BIG2_ERR_BEAT;
    }
    /* Remove from hand, set the trick. */
    int w = 0;
    for (int i = 0; i < g->n[p]; i++)
        if (!(mask & (1u << i))) g->hand[p][w++] = g->hand[p][i];
    g->n[p] = w;
    for (int i = 0; i < cn; i++) g->trick[i] = cards[i];
    g->trick_n = cn;
    g->trick_owner = p;
    g->first = 0;
    if (g->n[p] == 0) {
        picco_big2_finish_round(g, p);
        return PICCO_BIG2_OK;
    }
    picco_big2_advance(g);
    return PICCO_BIG2_OK;
}

static inline int picco_big2_pass(picco_big2_t *g, int p)
{
    if (g->over) return PICCO_BIG2_ERR_OVER;
    if (p != g->turn) return PICCO_BIG2_ERR_TURN;
    if (g->trick_n == 0 || g->trick_owner == p)
        return PICCO_BIG2_ERR_PASS;
    g->passed[p] = 1;
    picco_big2_advance(g);
    return PICCO_BIG2_OK;
}

/* AI / hint: enumerate every subset, keep the cheapest legal play.
 * Returns 1 to play *mask_out, 0 to pass. Deterministic. */
static inline int picco_big2_ai_choose(const picco_big2_t *g, int p,
                                       unsigned *mask_out)
{
    *mask_out = 0;
    if (g->over || p != g->turn || g->n[p] == 0) return 0;
    picco_big2_combo_t cur;
    int have_cur = g->trick_n > 0 &&
                   picco_big2_classify(g->trick, g->trick_n, &cur);
    int next_n = g->n[(p + 1) % 4];
    int best_score = 1 << 30;
    unsigned best_mask = 0;
    unsigned total = 1u << g->n[p];
    for (unsigned mask = 1; mask < total; mask++) {
        int cards[13] = {0}, cn = 0;
        for (int i = 0; i < g->n[p]; i++)
            if (mask & (1u << i)) cards[cn++] = g->hand[p][i];
        picco_big2_combo_t combo;
        if (!picco_big2_classify(cards, cn, &combo)) continue;
        if (g->first) {
            int has = 0;
            for (int i = 0; i < cn; i++)
                if (cards[i] == PICCO_BIG2_THREE_SPADES) has = 1;
            if (!has) continue;
        }
        if (have_cur && !picco_big2_beats(&combo, &cur)) continue;
        int score = combo.top;
        score -= cn * 9;                    /* shed cards */
        if (combo.type == PICCO_BIG2_SEQ ||
            combo.type == PICCO_BIG2_PAIRS)
            score -= 6;
        int uses_two = 0;
        for (int i = 0; i < cn; i++)
            if (picco_big2_rankval(cards[i]) == 12) uses_two = 1;
        if (uses_two && cn < g->n[p]) score += 55;   /* hoard 2s */
        if (combo.bomb && cn < g->n[p]) score += 70; /* hoard bombs */
        if (cn == g->n[p]) score -= 1000;            /* go out */
        if (next_n <= 2 && combo.type == PICCO_BIG2_SINGLE &&
            combo.top < 40)
            score += 45;          /* don't feed a short next player */
        if (score < best_score) {
            best_score = score;
            best_mask = mask;
        }
    }
    if (!best_mask) return 0;
    if (have_cur) {
        /* Pass rather than burn a 2/bomb early for a cheap trick. */
        int cn = 0, burns = 0;
        for (int i = 0; i < g->n[p]; i++)
            if (best_mask & (1u << i)) {
                cn++;
                if (picco_big2_rankval(g->hand[p][i]) == 12) burns = 1;
            }
        picco_big2_combo_t combo;
        int cards[13] = {0}, k = 0;
        for (int i = 0; i < g->n[p]; i++)
            if (best_mask & (1u << i)) cards[k++] = g->hand[p][i];
        if (picco_big2_classify(cards, k, &combo) && combo.bomb)
            burns = 1;
        int owner_n = g->n[g->trick_owner];
        if (burns && cn < g->n[p] && owner_n > 2 && g->n[p] > 3 &&
            cur.top < 48)
            return 0;
    }
    *mask_out = best_mask;
    return 1;
}

/* ── Save: versioned, checksummed, range-checked ─────────────────── */
static inline int picco_big2_pack(const picco_big2_t *g, uint8_t *buf,
                                  int cap)
{
    if (cap < PICCO_BIG2_SAVE_LEN) return -1;
    memset(buf, 0, PICCO_BIG2_SAVE_LEN);
    int o = 0;
    buf[o++] = 1;                               /* version */
    buf[o++] = (uint8_t)g->turn;
    buf[o++] = (uint8_t)g->trick_n;
    buf[o++] = (uint8_t)(g->trick_owner + 1);
    buf[o++] = (uint8_t)g->first;
    buf[o++] = (uint8_t)g->over;
    buf[o++] = (uint8_t)g->match_over;
    buf[o++] = (uint8_t)(g->winner + 1);
    buf[o++] = (uint8_t)g->instant_win;
    buf[o++] = (uint8_t)g->round_no;
    for (int p = 0; p < 4; p++) {
        buf[o++] = (uint8_t)g->n[p];
        buf[o++] = (uint8_t)g->passed[p];
        buf[o++] = (uint8_t)g->rounds_won[p];
        int16_t sc = (int16_t)g->score[p];
        memcpy(buf + o, &sc, 2); o += 2;
        int16_t pen = (int16_t)g->last_penalty[p];
        memcpy(buf + o, &pen, 2); o += 2;
        for (int i = 0; i < 13; i++)
            buf[o++] = (uint8_t)(i < g->n[p] ? g->hand[p][i] : 0xFF);
    }
    for (int i = 0; i < 13; i++)
        buf[o++] = (uint8_t)(i < g->trick_n ? g->trick[i] : 0xFF);
    memcpy(buf + o, &g->rng, 4); o += 4;
    uint32_t h = 2166136261u;
    for (int i = 0; i < o; i++) { h ^= buf[i]; h *= 16777619u; }
    memcpy(buf + o, &h, 4); o += 4;
    return o;
}

static inline int picco_big2_unpack(picco_big2_t *g, const uint8_t *buf,
                                    int len)
{
    if (len < 20 || buf[0] != 1) return 0;
    /* Recompute length: fixed layout. */
    int need = 10 + 4 * (3 + 2 + 2 + 13) + 13 + 4 + 4;
    if (len != need) return 0;
    uint32_t h = 2166136261u;
    for (int i = 0; i < len - 4; i++) { h ^= buf[i]; h *= 16777619u; }
    uint32_t stored;
    memcpy(&stored, buf + len - 4, 4);
    if (h != stored) return 0;
    picco_big2_t t;
    memset(&t, 0, sizeof(t));
    int o = 1;
    t.turn = buf[o++]; t.trick_n = buf[o++];
    t.trick_owner = (int)buf[o++] - 1;
    t.first = buf[o++]; t.over = buf[o++];
    t.match_over = buf[o++]; t.winner = (int)buf[o++] - 1;
    t.instant_win = buf[o++]; t.round_no = buf[o++];
    if (t.turn > 3 || t.trick_n > 13 || t.trick_owner < -1 ||
        t.trick_owner > 3 || t.winner < -1 || t.winner > 3 ||
        t.round_no < 1)
        return 0;
    int seen[52] = {0};
    for (int p = 0; p < 4; p++) {
        t.n[p] = buf[o++];
        t.passed[p] = buf[o++];
        t.rounds_won[p] = buf[o++];
        int16_t sc, pen;
        memcpy(&sc, buf + o, 2); o += 2;
        memcpy(&pen, buf + o, 2); o += 2;
        t.score[p] = sc;
        t.last_penalty[p] = pen;
        if (t.n[p] > 13 || t.passed[p] > 1) return 0;
        for (int i = 0; i < 13; i++) {
            int c = buf[o++];
            if (i < t.n[p]) {
                if (c > 51 || seen[c]) return 0;
                seen[c] = 1;
                t.hand[p][i] = c;
            }
        }
    }
    for (int i = 0; i < 13; i++) {
        int c = buf[o++];
        if (i < t.trick_n) {
            if (c > 51) return 0;
            t.trick[i] = c;
        }
    }
    memcpy(&t.rng, buf + o, 4); o += 4;
    if (t.over && t.winner < 0) return 0;
    if (!t.over && t.n[t.turn] == 0) return 0;
    *g = t;
    return 1;
}

#endif /* PICCO_BIG2_H */
