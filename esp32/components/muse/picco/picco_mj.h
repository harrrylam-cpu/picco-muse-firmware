/* Cantonese (Hong Kong style) mahjong — pure logic, host-testable.
 *
 * Simplified clean HK rules, documented in-game:
 *  - 144 tiles: dots/bamboo/characters 1-9, winds, dragons (4 each)
 *    plus 4 flowers + 4 seasons as bonus tiles (set aside, draw a
 *    replacement). 13 tiles, dealer draws first.
 *  - Claims on a discard, priority WIN > PONG/KONG > CHOW; chow
 *    only from the player before you. Concealed/added kong on your
 *    turn draws a replacement. No robbing the kong.
 *  - Minimum 1 fan to win. Fan: self-draw 1, concealed hand 1,
 *    ping hu (all chows) 1, dragon pong 1 each (small three
 *    dragons 5, big three dragons 8), seat/round wind pong 1,
 *    all pongs 3, half flush 3, full flush 7, seven pairs 4,
 *    thirteen orphans 13, all honors/terminals 10, kong-replacement
 *    win 1, flower/season of your seat 1 each. Cap 13 fan.
 *  - Payment table by fan; self-draw all three pay, discard win
 *    the discarder pays double; dealer wins/pays double.
 *  - Dealer rotates each round; round wind turns every 4 rounds.
 *    Scores start at 500, zero-sum, endless rounds.
 *
 * Tile kinds: 0-8 dots 1-9, 9-17 bamboo, 18-26 characters,
 * 27-30 winds E S W N, 31-33 dragons R G W, 34-37 flowers 1-4,
 * 38-41 seasons 1-4.
 */
#ifndef PICCO_MJ_H
#define PICCO_MJ_H

#include <stdint.h>
#include <string.h>

#define PICCO_MJ_SAVE_LEN 512
#define PICCO_MJ_MIN_FAN 1
#define PICCO_MJ_TILE(suit, rank) ((suit) * 9 + ((rank) - 1))

enum {
    PICCO_MJ_OK = 0,
    PICCO_MJ_ERR_TURN = -1,
    PICCO_MJ_ERR_PHASE = -2,
    PICCO_MJ_ERR_TILE = -3,
    PICCO_MJ_ERR_CLAIM = -4,
    PICCO_MJ_ERR_FAN = -5,
    PICCO_MJ_ERR_OVER = -6
};

enum {
    PICCO_MJ_PH_DRAW = 0,     /* turn player must draw */
    PICCO_MJ_PH_DISCARD,      /* turn player must discard/win/kong */
    PICCO_MJ_PH_CLAIM,        /* last discard awaiting claims */
    PICCO_MJ_PH_OVER          /* round over (win or wall empty) */
};

enum {
    PICCO_MJ_MELD_CHOW = 1,
    PICCO_MJ_MELD_PONG,
    PICCO_MJ_MELD_KONG,            /* claimed kong */
    PICCO_MJ_MELD_KONG_CONCEALED
};

enum {
    PICCO_MJ_CLAIM_WIN = 1,
    PICCO_MJ_CLAIM_PONG = 2,
    PICCO_MJ_CLAIM_KONG = 4,
    PICCO_MJ_CLAIM_CHOW = 8
};

enum {
    PICCO_MJ_CLAIM_DONE = 0,  /* resolved; state advanced */
    PICCO_MJ_CLAIM_WAIT = 1   /* waiting on the human's decision */
};

typedef struct {
    int hand[4][14];
    int n[4];                       /* concealed tile count */
    int meld_type[4][4];
    int meld_tile[4][4];            /* chow: lowest tile; else kind */
    int meld_n[4];
    int bonus[4][8];
    int bonus_n[4];
    int disc[4][32];
    int disc_n[4];
    int wall[144];
    int wall_lo, wall_hi;           /* remaining wall[lo..hi] */
    int turn;
    int phase;
    int dealer;
    int round_wind;                 /* 0 E 1 S 2 W 3 N */
    int round_no;
    int score[4];
    int rounds_won[4];
    int last_tile;                  /* pending discard, -1 none */
    int last_from;
    int waiting_human;
    int human_declined;
    int draw_from_back;             /* kong/bonus replacement draw */
    int kong_repl;                  /* current draw was kong repl. */
    int last_drawn;                 /* tile kind just drawn, -1 */
    int winner;                     /* -1 none / drawn round */
    int win_fan;
    int win_self;
    int win_tile;
    int last_payment[4];            /* score delta this round */
    uint32_t rng;
} picco_mj_t;

static inline int picco_mj_is_bonus(int t) { return t >= 34 && t <= 41; }
static inline int picco_mj_is_honor(int t) { return t >= 27 && t <= 33; }
static inline int picco_mj_suit(int t) { return t < 27 ? t / 9 : -1; }
static inline int picco_mj_rank(int t) { return t < 27 ? t % 9 + 1 : 0; }
static inline int picco_mj_is_terminal(int t)
{
    return t < 27 && (t % 9 == 0 || t % 9 == 8);
}
static inline int picco_mj_is_orphan(int t)
{
    return picco_mj_is_terminal(t) || picco_mj_is_honor(t);
}

static inline uint32_t picco_mj_rand(picco_mj_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void picco_mj_sort_hand(picco_mj_t *g, int p)
{
    for (int i = 1; i < g->n[p]; i++) {
        int c = g->hand[p][i], j = i - 1;
        while (j >= 0 && g->hand[p][j] > c) {
            g->hand[p][j + 1] = g->hand[p][j];
            j--;
        }
        g->hand[p][j + 1] = c;
    }
}

static inline void picco_mj_counts(const picco_mj_t *g, int p,
                                   int counts[34])
{
    memset(counts, 0, 34 * sizeof(int));
    for (int i = 0; i < g->n[p]; i++)
        if (g->hand[p][i] < 34) counts[g->hand[p][i]]++;
}

static inline int picco_mj_wall_left(const picco_mj_t *g)
{
    return g->wall_hi >= g->wall_lo ? g->wall_hi - g->wall_lo + 1 : 0;
}

/* ── Winning shape ─────────────────────────────────────────────── */
static inline int picco_mj_sets_ok(int counts[34], int sets_left)
{
    if (sets_left == 0) {
        for (int i = 0; i < 34; i++) if (counts[i]) return 0;
        return 1;
    }
    int i = 0;
    while (i < 34 && counts[i] == 0) i++;
    if (i >= 34) return 0;
    if (counts[i] >= 3) {
        counts[i] -= 3;
        if (picco_mj_sets_ok(counts, sets_left - 1)) {
            counts[i] += 3;
            return 1;
        }
        counts[i] += 3;
    }
    if (i < 27 && i % 9 <= 6 && counts[i + 1] && counts[i + 2]) {
        counts[i]--; counts[i + 1]--; counts[i + 2]--;
        if (picco_mj_sets_ok(counts, sets_left - 1)) {
            counts[i]++; counts[i + 1]++; counts[i + 2]++;
            return 1;
        }
        counts[i]++; counts[i + 1]++; counts[i + 2]++;
    }
    return 0;
}

/* counts = concealed tiles; meld_n sets already melded. */
static inline int picco_mj_is_winning(const int counts_in[34], int meld_n)
{
    int total = 0;
    for (int i = 0; i < 34; i++) total += counts_in[i];
    if (total != 14 - 3 * meld_n) return 0;
    if (meld_n == 0) {
        int pairs = 0;
        for (int i = 0; i < 34; i++) if (counts_in[i] == 2) pairs++;
        if (pairs == 7) return 1;                    /* seven pairs */
        int kinds = 0, pair = 0, ok = 1;
        for (int i = 0; i < 34; i++) {
            if (!counts_in[i]) continue;
            if (!picco_mj_is_orphan(i)) { ok = 0; break; }
            kinds++;
            if (counts_in[i] == 2) pair = 1;
            if (counts_in[i] > 2) ok = 0;
        }
        if (ok && kinds == 13 && pair) return 1;     /* orphans */
    }
    for (int pair = 0; pair < 34; pair++) {
        if (counts_in[pair] < 2) continue;
        int counts[34];
        memcpy(counts, counts_in, sizeof(counts));
        counts[pair] -= 2;
        if (picco_mj_sets_ok(counts, 4 - meld_n)) return 1;
    }
    return 0;
}

/* ── Shanten via per-suit DP over (sets, taatsu, pair) ─────────── */
#define PICCO_MJ_MASK_BIT(s, t, p) (1ull << (((s) * 5 + (t)) * 2 + (p)))

static inline void picco_mj_suit_dp(int counts[9], int pos, int sets,
                                    int taatsu, int pair, uint64_t *mask)
{
    if (sets > 4 || taatsu > 4) return;
    if (pos == 9) {
        *mask |= PICCO_MJ_MASK_BIT(sets, taatsu, pair);
        return;
    }
    if (counts[pos] == 0) {
        picco_mj_suit_dp(counts, pos + 1, sets, taatsu, pair, mask);
        return;
    }
    /* Leave one tile unused. */
    counts[pos]--;
    picco_mj_suit_dp(counts, pos, sets, taatsu, pair, mask);
    counts[pos]++;
    if (counts[pos] >= 3) {
        counts[pos] -= 3;
        picco_mj_suit_dp(counts, pos, sets + 1, taatsu, pair, mask);
        counts[pos] += 3;
    }
    if (pos <= 6 && counts[pos + 1] && counts[pos + 2]) {
        counts[pos]--; counts[pos + 1]--; counts[pos + 2]--;
        picco_mj_suit_dp(counts, pos, sets + 1, taatsu, pair, mask);
        counts[pos]++; counts[pos + 1]++; counts[pos + 2]++;
    }
    if (counts[pos] >= 2 && !pair) {
        counts[pos] -= 2;
        picco_mj_suit_dp(counts, pos, sets, taatsu, 1, mask);
        counts[pos] += 2;
    }
    if (sets + taatsu < 4) {
        if (counts[pos] >= 2) {
            counts[pos] -= 2;
            picco_mj_suit_dp(counts, pos, sets, taatsu + 1, pair, mask);
            counts[pos] += 2;
        }
        if (pos <= 7 && counts[pos + 1]) {
            counts[pos]--; counts[pos + 1]--;
            picco_mj_suit_dp(counts, pos, sets, taatsu + 1, pair, mask);
            counts[pos]++; counts[pos + 1]++;
        }
        if (pos <= 6 && counts[pos + 2]) {
            counts[pos]--; counts[pos + 2]--;
            picco_mj_suit_dp(counts, pos, sets, taatsu + 1, pair, mask);
            counts[pos]++; counts[pos + 2]++;
        }
    }
}

static inline void picco_mj_honor_dp(const int counts[34], int kind,
                                     int sets, int taatsu, int pair,
                                     uint64_t *mask)
{
    if (sets > 4 || taatsu > 4) return;
    if (kind == 34) {
        *mask |= PICCO_MJ_MASK_BIT(sets, taatsu, pair);
        return;
    }
    int c = counts[kind];
    picco_mj_honor_dp(counts, kind + 1, sets, taatsu, pair, mask);
    if (c >= 3)
        picco_mj_honor_dp(counts, kind + 1, sets + 1, taatsu, pair, mask);
    if (c >= 2 && !pair)
        picco_mj_honor_dp(counts, kind + 1, sets, taatsu, 1, mask);
    if (c >= 2 && sets + taatsu < 4)
        picco_mj_honor_dp(counts, kind + 1, sets, taatsu + 1, pair, mask);
}

static inline uint64_t picco_mj_combine_masks(uint64_t a, uint64_t b)
{
    uint64_t out = 0;
    for (int s1 = 0; s1 <= 4; s1++)
    for (int t1 = 0; t1 <= 4; t1++)
    for (int p1 = 0; p1 <= 1; p1++) {
        if (!(a & PICCO_MJ_MASK_BIT(s1, t1, p1))) continue;
        for (int s2 = 0; s2 + s1 <= 4; s2++)
        for (int t2 = 0; t2 + t1 <= 4; t2++)
        for (int p2 = 0; p2 + p1 <= 1; p2++) {
            if (b & PICCO_MJ_MASK_BIT(s2, t2, p2))
                out |= PICCO_MJ_MASK_BIT(s1 + s2, t1 + t2, p1 + p2);
        }
    }
    return out;
}

/* -1 winning, 0 tenpai, else tiles away. */
static inline int picco_mj_shanten(const int counts[34], int meld_n)
{
    uint64_t mask = PICCO_MJ_MASK_BIT(0, 0, 0);
    for (int suit = 0; suit < 3; suit++) {
        int sc[9];
        for (int r = 0; r < 9; r++) sc[r] = counts[suit * 9 + r];
        uint64_t m = 0;
        picco_mj_suit_dp(sc, 0, 0, 0, 0, &m);
        mask = picco_mj_combine_masks(mask, m);
    }
    {
        uint64_t m = 0;
        picco_mj_honor_dp(counts, 27, 0, 0, 0, &m);
        mask = picco_mj_combine_masks(mask, m);
    }
    int best = 8;
    for (int s = 0; s <= 4; s++)
    for (int t = 0; t <= 4; t++)
    for (int p = 0; p <= 1; p++) {
        if (!(mask & PICCO_MJ_MASK_BIT(s, t, p))) continue;
        int sets = s + meld_n;
        if (sets > 4) continue;
        int taatsu = t;
        if (taatsu > 4 - sets) taatsu = 4 - sets;
        int sh = 8 - 2 * sets - taatsu - p;
        if (sh < best) best = sh;
    }
    if (meld_n == 0) {
        int pairs = 0, unique = 0;
        for (int i = 0; i < 34; i++) {
            if (counts[i] >= 2) pairs++;
            if (counts[i]) unique++;
        }
        int sh = 6 - pairs + (unique < 7 ? 7 - unique : 0);
        if (sh < best) best = sh;
        int okinds = 0, opair = 0;
        for (int i = 0; i < 34; i++) {
            if (!picco_mj_is_orphan(i) || !counts[i]) continue;
            okinds++;
            if (counts[i] >= 2) opair = 1;
        }
        sh = 13 - okinds - opair;
        if (sh < best) best = sh;
    }
    return best;
}

/* ── Fan ───────────────────────────────────────────────────────── */
typedef struct {
    int set_type[4];      /* 1 chow, 2 pong (concealed sets only) */
    int set_tile[4];
    int nsets;
    int pair;
} picco_mj_decomp_t;

static inline void picco_mj_decomp_rec(int counts[34], int sets_left,
                                       picco_mj_decomp_t *cur,
                                       picco_mj_decomp_t *out, int *nout,
                                       int cap)
{
    if (*nout >= cap) return;
    if (sets_left == 0) {
        for (int i = 0; i < 34; i++) if (counts[i]) return;
        out[(*nout)++] = *cur;
        return;
    }
    int i = 0;
    while (i < 34 && counts[i] == 0) i++;
    if (i >= 34) return;
    if (counts[i] >= 3) {
        counts[i] -= 3;
        cur->set_type[cur->nsets] = PICCO_MJ_MELD_PONG;
        cur->set_tile[cur->nsets] = i;
        cur->nsets++;
        picco_mj_decomp_rec(counts, sets_left - 1, cur, out, nout, cap);
        cur->nsets--;
        counts[i] += 3;
    }
    if (i < 27 && i % 9 <= 6 && counts[i + 1] && counts[i + 2]) {
        counts[i]--; counts[i + 1]--; counts[i + 2]--;
        cur->set_type[cur->nsets] = PICCO_MJ_MELD_CHOW;
        cur->set_tile[cur->nsets] = i;
        cur->nsets++;
        picco_mj_decomp_rec(counts, sets_left - 1, cur, out, nout, cap);
        cur->nsets--;
        counts[i]++; counts[i + 1]++; counts[i + 2]++;
    }
}

/* Fan for player p winning with win_tile. Self-draw: hand already
 * holds 14-3*meld tiles including win_tile. Discard win: hand
 * holds 13-3*meld and win_tile is added. Returns -1 not winning,
 * 0 chicken hand, else fan (capped 13). */
static inline int picco_mj_fan(const picco_mj_t *g, int p, int win_tile,
                               int self_draw, int kong_repl)
{
    int counts[34];
    picco_mj_counts(g, p, counts);
    if (!self_draw) {
        if (win_tile < 0 || win_tile > 33) return -1;
        counts[win_tile]++;
    }
    if (!picco_mj_is_winning(counts, g->meld_n[p])) return -1;

    int bonus_fan = 0;
    if (self_draw) bonus_fan += 1;
    if (kong_repl) bonus_fan += 1;
    int concealed = 1;
    for (int m = 0; m < g->meld_n[p]; m++)
        if (g->meld_type[p][m] != PICCO_MJ_MELD_KONG_CONCEALED)
            concealed = 0;
    if (concealed) bonus_fan += 1;
    int seat = (p - g->dealer + 4) % 4;   /* dealer is East */
    for (int i = 0; i < g->bonus_n[p]; i++) {
        int b = g->bonus[p][i];
        int num = b < 38 ? b - 34 : b - 38;   /* 0..3 */
        if (num == seat) bonus_fan += 1;
    }

    /* Special shapes. */
    if (g->meld_n[p] == 0) {
        int pairs = 0;
        for (int i = 0; i < 34; i++) if (counts[i] == 2) pairs++;
        if (pairs == 7) {
            int fan = 4 + bonus_fan;
            return fan > 13 ? 13 : fan;
        }
        int kinds = 0, ok = 1;
        for (int i = 0; i < 34; i++) {
            if (!counts[i]) continue;
            if (!picco_mj_is_orphan(i)) { ok = 0; break; }
            kinds++;
        }
        if (ok && kinds == 13) return 13;    /* thirteen orphans */
    }

    /* Suit/honor profile over every tile in the hand. */
    int suit_mask = 0, honors = 0, suited = 0;
    int all_term_honor = 1, all_honor = 1;
    int full[34];
    memcpy(full, counts, sizeof(full));
    for (int m = 0; m < g->meld_n[p]; m++) {
        int t = g->meld_tile[p][m];
        if (g->meld_type[p][m] == PICCO_MJ_MELD_CHOW) {
            full[t]++; full[t + 1]++; full[t + 2]++;
        } else {
            full[t] += 3;
        }
    }
    for (int i = 0; i < 34; i++) {
        if (!full[i]) continue;
        if (picco_mj_is_honor(i)) honors = 1;
        else {
            suited = 1;
            suit_mask |= 1 << picco_mj_suit(i);
            all_honor = 0;
            if (!picco_mj_is_terminal(i)) all_term_honor = 0;
        }
    }
    int nsuit = (suit_mask & 1) + ((suit_mask >> 1) & 1) +
                ((suit_mask >> 2) & 1);

    picco_mj_decomp_t decomps[24];
    int ndec = 0;
    for (int pair = 0; pair < 34 && ndec < 24; pair++) {
        if (counts[pair] < 2) continue;
        int c[34];
        memcpy(c, counts, sizeof(c));
        c[pair] -= 2;
        picco_mj_decomp_t cur;
        memset(&cur, 0, sizeof(cur));
        cur.pair = pair;
        picco_mj_decomp_rec(c, 4 - g->meld_n[p], &cur, decomps, &ndec,
                            24);
    }

    int best = 0;
    for (int d = 0; d < ndec; d++) {
        int fan = bonus_fan;
        int all_chow = 1, all_pong = 1;
        int dragon_sets = 0, wind_fan = 0;
        /* Concealed sets. */
        for (int s = 0; s < decomps[d].nsets; s++) {
            int type = decomps[d].set_type[s];
            int t = decomps[d].set_tile[s];
            if (type == PICCO_MJ_MELD_CHOW) all_pong = 0;
            else {
                all_chow = 0;
                if (t >= 31) dragon_sets++;
                if (t == 27 + seat) wind_fan++;
                if (t == 27 + g->round_wind) wind_fan++;
            }
        }
        /* Melded sets. */
        for (int m = 0; m < g->meld_n[p]; m++) {
            int type = g->meld_type[p][m];
            int t = g->meld_tile[p][m];
            if (type == PICCO_MJ_MELD_CHOW) all_pong = 0;
            else {
                all_chow = 0;
                if (t >= 31) dragon_sets++;
                if (t == 27 + seat) wind_fan++;
                if (t == 27 + g->round_wind) wind_fan++;
            }
        }
        if (all_chow && !picco_mj_is_honor(decomps[d].pair)) fan += 1;
        if (all_pong) fan += 3;
        if (dragon_sets == 3) fan += 8;
        else if (dragon_sets == 2 && decomps[d].pair >= 31) fan += 5;
        else fan += dragon_sets;
        fan += wind_fan;
        if (suited && nsuit == 1 && honors) fan += 3;       /* half */
        if (suited && nsuit == 1 && !honors) fan += 7;      /* full */
        if (all_honor) fan = fan < 10 ? 10 : fan;
        else if (all_term_honor && suited) fan = fan < 10 ? 10 : fan;
        if (fan > best) best = fan;
    }
    return best > 13 ? 13 : best;
}

static inline int picco_mj_payment(int fan)
{
    static const int table[14] = {0, 2, 4, 8, 16, 24, 32, 48,
                                  64, 96, 128, 192, 256, 384};
    if (fan < 0) fan = 0;
    if (fan > 13) fan = 13;
    return table[fan];
}

/* ── Round flow ────────────────────────────────────────────────── */
static inline void picco_mj_finish_win(picco_mj_t *g, int winner,
                                       int fan, int self_draw,
                                       int discarder)
{
    g->phase = PICCO_MJ_PH_OVER;
    g->winner = winner;
    g->win_fan = fan;
    g->win_self = self_draw;
    g->rounds_won[winner]++;
    g->waiting_human = 0;
    int base = picco_mj_payment(fan);
    for (int p = 0; p < 4; p++) g->last_payment[p] = 0;
    if (self_draw) {
        for (int p = 0; p < 4; p++) {
            if (p == winner) continue;
            int amt = base;
            if (winner == g->dealer || p == g->dealer) amt *= 2;
            g->score[p] -= amt;
            g->score[winner] += amt;
            g->last_payment[p] -= amt;
            g->last_payment[winner] += amt;
        }
    } else {
        int amt = base * 2;
        if (winner == g->dealer || discarder == g->dealer) amt *= 2;
        g->score[discarder] -= amt;
        g->score[winner] += amt;
        g->last_payment[discarder] -= amt;
        g->last_payment[winner] += amt;
    }
}

static inline void picco_mj_deal(picco_mj_t *g)
{
    int wall[144], w = 0;
    for (int k = 0; k < 34; k++)
        for (int i = 0; i < 4; i++) wall[w++] = k;
    for (int k = 34; k < 42; k++) wall[w++] = k;
    for (int i = 143; i > 0; i--) {
        int j = (int)(picco_mj_rand(g) % (uint32_t)(i + 1));
        int t = wall[i]; wall[i] = wall[j]; wall[j] = t;
    }
    memcpy(g->wall, wall, sizeof(wall));
    g->wall_lo = 0;
    g->wall_hi = 143;
    for (int p = 0; p < 4; p++) {
        g->n[p] = 0;
        g->meld_n[p] = 0;
        g->bonus_n[p] = 0;
        g->disc_n[p] = 0;
        g->last_payment[p] = 0;
        for (int m = 0; m < 4; m++) {
            g->meld_type[p][m] = 0;
            g->meld_tile[p][m] = 0;
        }
    }
    for (int p = 0; p < 4; p++)
        for (int i = 0; i < 13; i++)
            g->hand[p][g->n[p]++] = g->wall[g->wall_lo++];
    /* Bonus tiles set aside, replacement from the back. */
    for (int p = 0; p < 4; p++) {
        int i = 0;
        while (i < g->n[p]) {
            if (picco_mj_is_bonus(g->hand[p][i])) {
                if (g->bonus_n[p] < 8)
                    g->bonus[p][g->bonus_n[p]++] = g->hand[p][i];
                g->hand[p][i] = g->wall[g->wall_hi--];
            } else i++;
        }
        picco_mj_sort_hand(g, p);
    }
    g->turn = g->dealer;
    g->phase = PICCO_MJ_PH_DRAW;
    g->last_tile = -1;
    g->last_from = -1;
    g->waiting_human = 0;
    g->human_declined = 0;
    g->draw_from_back = 0;
    g->kong_repl = 0;
    g->last_drawn = -1;
    g->winner = -1;
    g->win_fan = 0;
    g->win_self = 0;
    g->win_tile = -1;
}

static inline void picco_mj_new_match(picco_mj_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x4A11u;
    g->dealer = 0;
    g->round_wind = 0;
    g->round_no = 1;
    for (int p = 0; p < 4; p++) g->score[p] = 500;
    picco_mj_deal(g);
}

static inline void picco_mj_next_round(picco_mj_t *g)
{
    g->dealer = (g->dealer + 1) % 4;
    g->round_no++;
    g->round_wind = ((g->round_no - 1) / 4) % 4;
    picco_mj_deal(g);
}

/* Draw for the turn player (bonus tiles replaced automatically).
 * Returns the tile drawn, or -1 when the wall is empty (round
 * over, drawn). Phase becomes DISCARD. */
static inline int picco_mj_draw_current(picco_mj_t *g)
{
    if (g->phase != PICCO_MJ_PH_DRAW) return -1;
    int p = g->turn;
    int was_kong = g->draw_from_back;
    for (;;) {
        if (picco_mj_wall_left(g) <= 0) {
            g->phase = PICCO_MJ_PH_OVER;
            g->winner = -1;
            g->win_fan = 0;
            for (int i = 0; i < 4; i++) g->last_payment[i] = 0;
            return -1;
        }
        int t = g->draw_from_back ? g->wall[g->wall_hi--]
                                  : g->wall[g->wall_lo++];
        if (picco_mj_is_bonus(t)) {
            if (g->bonus_n[p] < 8) g->bonus[p][g->bonus_n[p]++] = t;
            g->draw_from_back = 1;      /* replacement from the back */
            continue;
        }
        g->hand[p][g->n[p]++] = t;
        picco_mj_sort_hand(g, p);
        g->last_drawn = t;
        g->kong_repl = was_kong;
        g->draw_from_back = 0;
        g->phase = PICCO_MJ_PH_DISCARD;
        return t;
    }
}

static inline int picco_mj_discard(picco_mj_t *g, int p, int idx)
{
    if (g->phase == PICCO_MJ_PH_OVER) return PICCO_MJ_ERR_OVER;
    if (g->phase != PICCO_MJ_PH_DISCARD) return PICCO_MJ_ERR_PHASE;
    if (p != g->turn) return PICCO_MJ_ERR_TURN;
    if (idx < 0 || idx >= g->n[p]) return PICCO_MJ_ERR_TILE;
    int t = g->hand[p][idx];
    for (int i = idx; i + 1 < g->n[p]; i++)
        g->hand[p][i] = g->hand[p][i + 1];
    g->n[p]--;
    if (g->disc_n[p] < 32) g->disc[p][g->disc_n[p]++] = t;
    g->last_tile = t;
    g->last_from = p;
    g->last_drawn = -1;
    g->kong_repl = 0;
    g->human_declined = 0;
    g->waiting_human = 0;
    g->phase = PICCO_MJ_PH_CLAIM;
    return PICCO_MJ_OK;
}

/* ── Claims ────────────────────────────────────────────────────── */
static inline int picco_mj_chow_bases(const picco_mj_t *g, int p,
                                      int bases[3])
{
    int nb = 0;
    int t = g->last_tile;
    if (t < 0 || t >= 27) return 0;
    int counts[34];
    picco_mj_counts(g, p, counts);
    int rank = t % 9;
    for (int base = rank - 2; base <= rank; base++) {
        if (base < 0 || base > 6) continue;
        int need[3] = {0, 0, 0};
        for (int k = 0; k < 3; k++)
            if (base + k != rank) need[k] = 1;
        int ok = 1;
        for (int k = 0; k < 3; k++)
            if (need[k] && counts[t - rank + base + k] < 1) ok = 0;
        if (ok && bases) bases[nb++] = t - rank + base;
        else if (ok) nb++;
    }
    return nb;
}

static inline int picco_mj_claim_options(const picco_mj_t *g, int p)
{
    if (g->phase != PICCO_MJ_PH_CLAIM || p == g->last_from ||
        g->last_tile < 0)
        return 0;
    int opts = 0;
    int counts[34];
    picco_mj_counts(g, p, counts);
    if (picco_mj_fan(g, p, g->last_tile, 0, 0) >= PICCO_MJ_MIN_FAN)
        opts |= PICCO_MJ_CLAIM_WIN;
    if (counts[g->last_tile] >= 3) opts |= PICCO_MJ_CLAIM_KONG;
    if (counts[g->last_tile] >= 2) opts |= PICCO_MJ_CLAIM_PONG;
    if (p == (g->last_from + 1) % 4 &&
        picco_mj_chow_bases(g, p, NULL) > 0)
        opts |= PICCO_MJ_CLAIM_CHOW;
    return opts;
}

static inline void picco_mj_remove_tiles(picco_mj_t *g, int p, int tile,
                                         int count)
{
    int w = 0;
    for (int i = 0; i < g->n[p]; i++) {
        if (g->hand[p][i] == tile && count > 0) { count--; continue; }
        g->hand[p][w++] = g->hand[p][i];
    }
    g->n[p] = w;
}

static inline void picco_mj_pop_discard(picco_mj_t *g)
{
    int from = g->last_from;
    if (from >= 0 && g->disc_n[from] > 0 &&
        g->disc[from][g->disc_n[from] - 1] == g->last_tile)
        g->disc_n[from]--;
}

static inline void picco_mj_do_claim_meld(picco_mj_t *g, int p, int bit,
                                          int chow_base)
{
    int t = g->last_tile;
    picco_mj_pop_discard(g);
    int m = g->meld_n[p]++;
    if (bit == PICCO_MJ_CLAIM_CHOW) {
        g->meld_type[p][m] = PICCO_MJ_MELD_CHOW;
        g->meld_tile[p][m] = chow_base;
        for (int k = 0; k < 3; k++)
            if (chow_base + k != t)
                picco_mj_remove_tiles(g, p, chow_base + k, 1);
        g->turn = p;
        g->phase = PICCO_MJ_PH_DISCARD;
    } else if (bit == PICCO_MJ_CLAIM_KONG) {
        g->meld_type[p][m] = PICCO_MJ_MELD_KONG;
        g->meld_tile[p][m] = t;
        picco_mj_remove_tiles(g, p, t, 3);
        g->turn = p;
        g->draw_from_back = 1;
        g->phase = PICCO_MJ_PH_DRAW;
    } else {   /* pong */
        g->meld_type[p][m] = PICCO_MJ_MELD_PONG;
        g->meld_tile[p][m] = t;
        picco_mj_remove_tiles(g, p, t, 2);
        g->turn = p;
        g->phase = PICCO_MJ_PH_DISCARD;
    }
    picco_mj_sort_hand(g, p);
    g->last_tile = -1;
    g->last_from = -1;
    g->waiting_human = 0;
    g->human_declined = 0;
    g->last_drawn = -1;
}

static inline void picco_mj_do_claim_win(picco_mj_t *g, int p)
{
    int fan = picco_mj_fan(g, p, g->last_tile, 0, 0);
    g->win_tile = g->last_tile;
    /* Winning tile joins the hand for display. */
    if (g->n[p] < 14) {
        g->hand[p][g->n[p]++] = g->last_tile;
        picco_mj_sort_hand(g, p);
    }
    picco_mj_pop_discard(g);
    int discarder = g->last_from;
    g->last_tile = -1;
    g->last_from = -1;
    picco_mj_finish_win(g, p, fan, 0, discarder);
}

/* Best shanten after one discard from these counts. */
static inline int picco_mj_best_after_discard(int counts[34], int meld_n)
{
    int best = 8;
    for (int t = 0; t < 34; t++) {
        if (!counts[t]) continue;
        counts[t]--;
        int sh = picco_mj_shanten(counts, meld_n);
        counts[t]++;
        if (sh < best) best = sh;
    }
    return best;
}

static inline int picco_mj_ai_wants_pong(const picco_mj_t *g, int p)
{
    int t = g->last_tile;
    int seat = (p - g->dealer + 4) % 4;
    if (t >= 31 || t == 27 + seat || t == 27 + g->round_wind)
        return 1;                       /* value pong */
    int counts[34];
    picco_mj_counts(g, p, counts);
    int cur = picco_mj_shanten(counts, g->meld_n[p]);
    counts[t] -= 2;
    int after = picco_mj_best_after_discard(counts, g->meld_n[p] + 1);
    if (after < cur) return 1;
    if (after == 0) return 1;           /* tenpai after pong */
    if (after == cur && g->meld_n[p] >= 2) return 1;  /* all-pongs */
    return 0;
}

static inline int picco_mj_ai_chow_base(const picco_mj_t *g, int p)
{
    int bases[3];
    int nb = picco_mj_chow_bases(g, p, bases);
    if (nb == 0) return -1;
    int counts[34];
    picco_mj_counts(g, p, counts);
    int cur = picco_mj_shanten(counts, g->meld_n[p]);
    int best_base = -1, best_sh = 8;
    for (int i = 0; i < nb; i++) {
        int c[34];
        memcpy(c, counts, sizeof(c));
        for (int k = 0; k < 3; k++)
            if (bases[i] + k != g->last_tile) c[bases[i] + k]--;
        int sh = picco_mj_best_after_discard(c, g->meld_n[p] + 1);
        if (sh < best_sh) { best_sh = sh; best_base = bases[i]; }
    }
    if (best_sh < cur || best_sh == 0) return best_base;
    return -1;
}

/* Resolve the pending discard by priority. Waits for the human
 * only when the human holds the highest-priority claim. */
static inline int picco_mj_resolve_claim(picco_mj_t *g)
{
    if (g->phase != PICCO_MJ_PH_CLAIM) return PICCO_MJ_CLAIM_DONE;
    /* 1. Wins, in turn order from the discarder. */
    for (int step = 1; step <= 3; step++) {
        int p = (g->last_from + step) % 4;
        if (picco_mj_claim_options(g, p) & PICCO_MJ_CLAIM_WIN) {
            if (p == 0) {
                if (g->human_declined) continue;
                g->waiting_human = 1;
                return PICCO_MJ_CLAIM_WAIT;
            }
            picco_mj_do_claim_win(g, p);
            return PICCO_MJ_CLAIM_DONE;
        }
    }
    /* 2. Pong/kong (at most one claimant). */
    for (int step = 1; step <= 3; step++) {
        int p = (g->last_from + step) % 4;
        int opts = picco_mj_claim_options(g, p);
        if (opts & (PICCO_MJ_CLAIM_PONG | PICCO_MJ_CLAIM_KONG)) {
            if (p == 0) {
                if (g->human_declined) break;  /* chow may follow */
                g->waiting_human = 1;
                return PICCO_MJ_CLAIM_WAIT;
            }
            if (opts & PICCO_MJ_CLAIM_KONG) {
                picco_mj_do_claim_meld(g, p, PICCO_MJ_CLAIM_KONG, 0);
                return PICCO_MJ_CLAIM_DONE;
            }
            if (picco_mj_ai_wants_pong(g, p)) {
                picco_mj_do_claim_meld(g, p, PICCO_MJ_CLAIM_PONG, 0);
                return PICCO_MJ_CLAIM_DONE;
            }
            break;      /* declined: chow may still happen */
        }
    }
    /* 3. Chow by the next player. */
    {
        int p = (g->last_from + 1) % 4;
        if (picco_mj_claim_options(g, p) & PICCO_MJ_CLAIM_CHOW) {
            if (p == 0) {
                if (!g->human_declined) {
                    g->waiting_human = 1;
                    return PICCO_MJ_CLAIM_WAIT;
                }
            } else {
            int base = picco_mj_ai_chow_base(g, p);
            if (base >= 0) {
                picco_mj_do_claim_meld(g, p, PICCO_MJ_CLAIM_CHOW, base);
                return PICCO_MJ_CLAIM_DONE;
            }
            }
        }
    }
    /* Nobody claims: next player draws. */
    g->turn = (g->last_from + 1) % 4;
    g->last_tile = -1;
    g->last_from = -1;
    g->waiting_human = 0;
    g->human_declined = 0;
    g->phase = PICCO_MJ_PH_DRAW;
    return PICCO_MJ_CLAIM_DONE;
}

static inline int picco_mj_human_pass(picco_mj_t *g)
{
    if (g->phase != PICCO_MJ_PH_CLAIM || !g->waiting_human)
        return PICCO_MJ_ERR_CLAIM;
    g->human_declined = 1;
    g->waiting_human = 0;
    return PICCO_MJ_OK;
}

static inline int picco_mj_human_claim(picco_mj_t *g, int bit,
                                       int chow_base)
{
    if (g->phase != PICCO_MJ_PH_CLAIM || !g->waiting_human)
        return PICCO_MJ_ERR_CLAIM;
    int opts = picco_mj_claim_options(g, 0);
    if (!(opts & bit)) return PICCO_MJ_ERR_CLAIM;
    if (bit == PICCO_MJ_CLAIM_WIN) {
        picco_mj_do_claim_win(g, 0);
        return PICCO_MJ_OK;
    }
    /* A higher-priority AI claim still wins over the human's. */
    for (int p = 1; p < 4; p++) {
        if (p == g->last_from) continue;
        if (picco_mj_claim_options(g, p) & PICCO_MJ_CLAIM_WIN) {
            picco_mj_do_claim_win(g, p);
            return PICCO_MJ_ERR_CLAIM;
        }
    }
    if (bit == PICCO_MJ_CLAIM_CHOW) {
        int bases[3];
        int nb = picco_mj_chow_bases(g, 0, bases);
        int ok = 0;
        for (int i = 0; i < nb; i++) if (bases[i] == chow_base) ok = 1;
        if (!ok) return PICCO_MJ_ERR_CLAIM;
    }
    picco_mj_do_claim_meld(g, 0, bit, chow_base);
    return PICCO_MJ_OK;
}

/* ── Self win / kong ───────────────────────────────────────────── */
static inline int picco_mj_self_fan(const picco_mj_t *g, int p)
{
    if (g->n[p] != 14 - 3 * g->meld_n[p]) return -1;
    return picco_mj_fan(g, p, g->last_drawn, 1, g->kong_repl);
}

static inline int picco_mj_self_win(picco_mj_t *g, int p)
{
    if (g->phase != PICCO_MJ_PH_DISCARD || p != g->turn)
        return PICCO_MJ_ERR_TURN;
    int fan = picco_mj_self_fan(g, p);
    if (fan < PICCO_MJ_MIN_FAN) return PICCO_MJ_ERR_FAN;
    g->win_tile = g->last_drawn;
    picco_mj_finish_win(g, p, fan, 1, -1);
    return PICCO_MJ_OK;
}

/* Kong tiles available to p on their discard turn. Returns count;
 * tiles[] filled, added[] 1 for added-to-pong kong. */
static inline int picco_mj_kong_tiles(const picco_mj_t *g, int p,
                                      int tiles[4], int added[4])
{
    int counts[34];
    picco_mj_counts(g, p, counts);
    int nk = 0;
    for (int t = 0; t < 34 && nk < 4; t++) {
        if (counts[t] == 4) {
            tiles[nk] = t; added[nk] = 0; nk++;
        }
    }
    for (int m = 0; m < g->meld_n[p] && nk < 4; m++) {
        if (g->meld_type[p][m] == PICCO_MJ_MELD_PONG &&
            counts[g->meld_tile[p][m]] >= 1) {
            tiles[nk] = g->meld_tile[p][m]; added[nk] = 1; nk++;
        }
    }
    return nk;
}

static inline int picco_mj_declare_kong(picco_mj_t *g, int p, int tile)
{
    if (g->phase != PICCO_MJ_PH_DISCARD || p != g->turn)
        return PICCO_MJ_ERR_TURN;
    int tiles[4], added[4];
    int nk = picco_mj_kong_tiles(g, p, tiles, added);
    for (int i = 0; i < nk; i++) {
        if (tiles[i] != tile) continue;
        if (added[i]) {
            for (int m = 0; m < g->meld_n[p]; m++)
                if (g->meld_type[p][m] == PICCO_MJ_MELD_PONG &&
                    g->meld_tile[p][m] == tile)
                    g->meld_type[p][m] = PICCO_MJ_MELD_KONG;
            picco_mj_remove_tiles(g, p, tile, 1);
        } else {
            int m = g->meld_n[p]++;
            g->meld_type[p][m] = PICCO_MJ_MELD_KONG_CONCEALED;
            g->meld_tile[p][m] = tile;
            picco_mj_remove_tiles(g, p, tile, 4);
        }
        picco_mj_sort_hand(g, p);
        g->draw_from_back = 1;
        g->last_drawn = -1;
        g->phase = PICCO_MJ_PH_DRAW;
        return PICCO_MJ_OK;
    }
    return PICCO_MJ_ERR_TILE;
}

/* ── AI discard ────────────────────────────────────────────────── */
static inline int picco_mj_ai_discard_idx(const picco_mj_t *g, int p)
{
    int counts[34];
    picco_mj_counts(g, p, counts);
    int seat = (p - g->dealer + 4) % 4;
    /* Visible copies (discards + melds) for safety/value. */
    int seen[34] = {0};
    for (int q = 0; q < 4; q++) {
        for (int i = 0; i < g->disc_n[q]; i++) seen[g->disc[q][i]]++;
        for (int m = 0; m < g->meld_n[q]; m++) {
            int t = g->meld_tile[q][m];
            if (g->meld_type[q][m] == PICCO_MJ_MELD_CHOW) {
                seen[t]++; seen[t + 1]++; seen[t + 2]++;
            } else seen[t] += 3;
        }
    }
    int best_idx = 0, best_score = 1 << 30;
    for (int i = 0; i < g->n[p]; i++) {
        int t = g->hand[p][i];
        if (i > 0 && g->hand[p][i - 1] == t) continue;
        counts[t]--;
        int sh = picco_mj_shanten(counts, g->meld_n[p]);
        int score = sh * 1000;
        /* Keep useful tiles: pairs, neighbours, value honors. */
        int keep = counts[t] * 30;
        if (t < 27) {
            int r = t % 9;
            if (r > 0 && counts[t - 1]) keep += 18;
            if (r < 8 && counts[t + 1]) keep += 18;
            if (r > 1 && counts[t - 2]) keep += 7;
            if (r < 7 && counts[t + 2]) keep += 7;
            if (r == 0 || r == 8) keep -= 6;      /* terminals */
        } else {
            if (t >= 31 || t == 27 + seat || t == 27 + g->round_wind)
                keep += 22;
        }
        score += keep;
        /* Tenpai: prefer the widest wait with fan. */
        if (sh == 0) {
            int wait = 0;
            for (int w = 0; w < 34; w++) {
                if (counts[w] >= 4) continue;
                counts[w]++;
                if (picco_mj_is_winning(counts, g->meld_n[p]))
                    wait += 4 - counts[w] + 1;
                counts[w]--;
            }
            score -= wait * 4;
        }
        /* Late / threatened: prefer tiles already seen (safer). */
        int danger = 0;
        for (int q = 0; q < 4; q++)
            if (q != p && g->meld_n[q] >= 3) danger = 1;
        if (danger || picco_mj_wall_left(g) < 24)
            score -= seen[t] * 25;
        counts[t]++;
        if (score < best_score) {
            best_score = score;
            best_idx = i;
        }
    }
    return best_idx;
}

/* One AI action for whoever is to act (human seat plays as AI too:
 * used by host tests; the UI stops at human decisions). */
static inline int picco_mj_auto_step(picco_mj_t *g)
{
    if (g->phase == PICCO_MJ_PH_OVER) return 0;
    if (g->phase == PICCO_MJ_PH_DRAW) {
        picco_mj_draw_current(g);
        return 1;
    }
    if (g->phase == PICCO_MJ_PH_CLAIM) {
        if (g->waiting_human) {
            int opts = picco_mj_claim_options(g, 0);
            if (opts & PICCO_MJ_CLAIM_WIN) {
                picco_mj_human_claim(g, PICCO_MJ_CLAIM_WIN, 0);
            } else if (opts & PICCO_MJ_CLAIM_KONG) {
                picco_mj_human_claim(g, PICCO_MJ_CLAIM_KONG, 0);
            } else if ((opts & PICCO_MJ_CLAIM_PONG) &&
                       picco_mj_ai_wants_pong(g, 0)) {
                picco_mj_human_claim(g, PICCO_MJ_CLAIM_PONG, 0);
            } else if (opts & PICCO_MJ_CLAIM_CHOW) {
                int base = picco_mj_ai_chow_base(g, 0);
                if (base >= 0)
                    picco_mj_human_claim(g, PICCO_MJ_CLAIM_CHOW, base);
                else {
                    picco_mj_human_pass(g);
                    picco_mj_resolve_claim(g);
                }
            } else {
                picco_mj_human_pass(g);
                picco_mj_resolve_claim(g);
            }
            return 1;
        }
        picco_mj_resolve_claim(g);
        return 1;
    }
    /* DISCARD phase. */
    int p = g->turn;
    if (picco_mj_self_fan(g, p) >= PICCO_MJ_MIN_FAN) {
        picco_mj_self_win(g, p);
        return 1;
    }
    int tiles[4], added[4];
    int nk = picco_mj_kong_tiles(g, p, tiles, added);
    if (nk > 0) {
        /* Don't break a seven-pairs tenpai for a kong. */
        int counts[34];
        picco_mj_counts(g, p, counts);
        int pairs = 0;
        for (int i = 0; i < 34; i++) if (counts[i] >= 2) pairs++;
        if (!(g->meld_n[p] == 0 && pairs >= 6))
            if (picco_mj_declare_kong(g, p, tiles[0]) == PICCO_MJ_OK)
                return 1;
    }
    int idx = picco_mj_ai_discard_idx(g, p);
    picco_mj_discard(g, p, idx);
    return 1;
}

/* ── Save: versioned, checksummed, range-checked ───────────────── */
static inline int picco_mj_pack(const picco_mj_t *g, uint8_t *buf, int cap)
{
    if (cap < PICCO_MJ_SAVE_LEN) return -1;
    memset(buf, 0, PICCO_MJ_SAVE_LEN);
    int o = 0;
    buf[o++] = 1;
    buf[o++] = (uint8_t)g->turn;
    buf[o++] = (uint8_t)g->phase;
    buf[o++] = (uint8_t)g->dealer;
    buf[o++] = (uint8_t)g->round_wind;
    buf[o++] = (uint8_t)g->round_no;
    buf[o++] = (uint8_t)(g->last_tile + 1);
    buf[o++] = (uint8_t)(g->last_from + 1);
    buf[o++] = (uint8_t)g->waiting_human;
    buf[o++] = (uint8_t)g->human_declined;
    buf[o++] = (uint8_t)g->draw_from_back;
    buf[o++] = (uint8_t)g->kong_repl;
    buf[o++] = (uint8_t)(g->last_drawn + 1);
    buf[o++] = (uint8_t)(g->winner + 1);
    buf[o++] = (uint8_t)g->win_fan;
    buf[o++] = (uint8_t)g->win_self;
    buf[o++] = (uint8_t)(g->win_tile + 1);
    buf[o++] = (uint8_t)g->wall_lo;
    buf[o++] = (uint8_t)g->wall_hi;
    for (int p = 0; p < 4; p++) {
        int16_t sc = (int16_t)g->score[p];
        memcpy(buf + o, &sc, 2); o += 2;
        int16_t pay = (int16_t)g->last_payment[p];
        memcpy(buf + o, &pay, 2); o += 2;
        buf[o++] = (uint8_t)g->rounds_won[p];
        buf[o++] = (uint8_t)g->n[p];
        buf[o++] = (uint8_t)g->meld_n[p];
        buf[o++] = (uint8_t)g->bonus_n[p];
        buf[o++] = (uint8_t)g->disc_n[p];
        for (int i = 0; i < 14; i++)
            buf[o++] = (uint8_t)(i < g->n[p] ? g->hand[p][i] : 0xFF);
        for (int m = 0; m < 4; m++) {
            buf[o++] = (uint8_t)g->meld_type[p][m];
            buf[o++] = (uint8_t)g->meld_tile[p][m];
        }
        for (int i = 0; i < 8; i++)
            buf[o++] = (uint8_t)(i < g->bonus_n[p] ? g->bonus[p][i]
                                                   : 0xFF);
        for (int i = 0; i < 32; i++)
            buf[o++] = (uint8_t)(i < g->disc_n[p] ? g->disc[p][i]
                                                  : 0xFF);
    }
    for (int i = 0; i < 144; i++) buf[o++] = (uint8_t)g->wall[i];
    memcpy(buf + o, &g->rng, 4); o += 4;
    uint32_t h = 2166136261u;
    for (int i = 0; i < o; i++) { h ^= buf[i]; h *= 16777619u; }
    memcpy(buf + o, &h, 4); o += 4;
    return o;
}

/* Two-pass: validate from buf offsets first (*g untouched on any
 * failure), then fill *g in place. No full-size picco_mj_t tmp on
 * the caller's stack (open_mj runs on the UI task). */
static inline int picco_mj_unpack(picco_mj_t *g, const uint8_t *buf,
                                  int len)
{
    int need = 19 + 4 * (2 + 2 + 5 + 14 + 8 + 8 + 32) + 144 + 4 + 4;
    if (len != need || buf[0] != 1) return 0;
    uint32_t h = 2166136261u;
    for (int i = 0; i < len - 4; i++) { h ^= buf[i]; h *= 16777619u; }
    uint32_t stored;
    memcpy(&stored, buf + len - 4, 4);
    if (h != stored) return 0;
    /* Header scalars at fixed offsets (see pack). */
    int turn = buf[1], phase = buf[2], dealer = buf[3];
    int round_wind = buf[4], round_no = buf[5];
    int last_tile = (int)buf[6] - 1, last_from = (int)buf[7] - 1;
    int winner = (int)buf[13] - 1, win_fan = buf[14];
    int wall_lo = buf[17], wall_hi = buf[18];
    if (turn > 3 || phase > 3 || dealer > 3 || round_wind > 3 ||
        round_no < 1 || last_tile < -1 || last_tile > 33 ||
        last_from < -1 || last_from > 3 || winner < -1 ||
        winner > 3 || win_fan > 13 || wall_lo > 144 ||
        wall_hi > 143)
        return 0;
    /* Player block p at 19 + p*71: score, payment, rounds_won, n,
     * meld_n, bonus_n, disc_n, hand[14], melds[4]x2, bonus[8],
     * disc[32]. Wall at 303, rng at 447. */
    int cnt[42] = {0};
    for (int p = 0; p < 4; p++) {
        int b = 19 + p * 71;
        int n = buf[b + 5], meld_n = buf[b + 6];
        int bonus_n = buf[b + 7], disc_n = buf[b + 8];
        if (n > 14 || meld_n > 4 || bonus_n > 8 || disc_n > 32)
            return 0;
        for (int i = 0; i < n; i++) {
            int c = buf[b + 9 + i];
            if (c > 33) return 0;
            cnt[c]++;
        }
        for (int m = 0; m < meld_n; m++) {
            int type = buf[b + 23 + 2 * m];
            int tile = buf[b + 24 + 2 * m];
            if (type < 1 || type > 4 || tile > 33) return 0;
            if (type == PICCO_MJ_MELD_CHOW) {
                if (tile >= 27 || tile % 9 > 6) return 0;
                cnt[tile]++; cnt[tile + 1]++; cnt[tile + 2]++;
            } else if (type == PICCO_MJ_MELD_PONG) {
                cnt[tile] += 3;
            } else {
                cnt[tile] += 4;
            }
        }
        for (int i = 0; i < bonus_n; i++) {
            int c = buf[b + 31 + i];
            if (c < 34 || c > 41) return 0;
            cnt[c]++;
        }
        for (int i = 0; i < disc_n; i++) {
            int c = buf[b + 39 + i];
            if (c > 33) return 0;
            cnt[c]++;
        }
    }
    for (int i = 0; i < 144; i++) {
        int c = buf[303 + i];
        if (c > 41) return 0;
        if (i >= wall_lo && i <= wall_hi) cnt[c]++;
    }
    for (int k = 0; k < 34; k++) if (cnt[k] > 4) return 0;
    for (int k = 34; k < 42; k++) if (cnt[k] > 1) return 0;
    if (phase == PICCO_MJ_PH_OVER && winner >= 0 && win_fan < 1)
        return 0;
    /* Valid: fill *g in place (no failure paths past here). */
    memset(g, 0, sizeof(*g));
    g->turn = turn; g->phase = phase; g->dealer = dealer;
    g->round_wind = round_wind; g->round_no = round_no;
    g->last_tile = last_tile; g->last_from = last_from;
    g->waiting_human = buf[8]; g->human_declined = buf[9];
    g->draw_from_back = buf[10]; g->kong_repl = buf[11];
    g->last_drawn = (int)buf[12] - 1;
    g->winner = winner; g->win_fan = win_fan;
    g->win_self = buf[15]; g->win_tile = (int)buf[16] - 1;
    g->wall_lo = wall_lo; g->wall_hi = wall_hi;
    for (int p = 0; p < 4; p++) {
        int b = 19 + p * 71;
        int16_t sc, pay;
        memcpy(&sc, buf + b, 2);
        memcpy(&pay, buf + b + 2, 2);
        g->score[p] = sc;
        g->last_payment[p] = pay;
        g->rounds_won[p] = buf[b + 4];
        g->n[p] = buf[b + 5];
        g->meld_n[p] = buf[b + 6];
        g->bonus_n[p] = buf[b + 7];
        g->disc_n[p] = buf[b + 8];
        for (int i = 0; i < g->n[p]; i++) g->hand[p][i] = buf[b + 9 + i];
        for (int m = 0; m < 4; m++) {
            g->meld_type[p][m] = buf[b + 23 + 2 * m];
            g->meld_tile[p][m] = buf[b + 24 + 2 * m];
        }
        for (int i = 0; i < g->bonus_n[p]; i++)
            g->bonus[p][i] = buf[b + 31 + i];
        for (int i = 0; i < g->disc_n[p]; i++)
            g->disc[p][i] = buf[b + 39 + i];
    }
    for (int i = 0; i < 144; i++) g->wall[i] = buf[303 + i];
    memcpy(&g->rng, buf + 447, 4);
    return 1;
}

#endif /* PICCO_MJ_H */
