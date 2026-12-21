/* Casino: shared paper-chip bankroll + Blackjack + Video Poker,
 * pure logic, no
 * platform deps. Host-tested in tests/test_picco_casino.c.
 * Harry: casino games all, paper chips only, one bankroll shared
 * across every casino game (UI persists it under one NVS key).
 * Blackjack rules: dealer stands on soft 17, blackjack pays 3:2,
 * double on any first two cards (also after split), split pairs
 * once (ten-value pairs count), split aces get one card each, no
 * insurance, no surrender. Single deck, reshuffled when low.
 * Card id: suit*13 + rank-1 (rank 1=A .. 13=K), like picco_sol.h. */
#ifndef PICCO_CASINO_H
#define PICCO_CASINO_H

#include <stdint.h>
#include <string.h>

#define PICCO_CASINO_START 1000   /* starting / refill bankroll */
#define PICCO_CASINO_MIN_BET 10

#define PICCO_BJ_BETTING 0
#define PICCO_BJ_PLAYING 1
#define PICCO_BJ_DONE    2

#define PICCO_BJ_SAVE_MAX 256

typedef struct {
    int32_t bankroll;             /* shared across casino games */
    int32_t bet;                  /* staged bet while BETTING */
    int8_t state;                 /* PICCO_BJ_* */
    int8_t nhands;                /* 1, or 2 after split */
    int8_t active;                /* hand being played */
    int8_t split_aces;
    uint8_t hand[2][12];
    int8_t n[2];
    int32_t hand_bet[2];          /* stake per hand (double grows it) */
    int8_t hand_done[2];
    uint8_t dealer[12];
    int8_t dn;
    uint8_t deck[52];
    int8_t pos;                   /* next card to draw */
    uint32_t rng;
    int32_t last_net;             /* chips won (+) / lost (-) last hand */
    int32_t last_bet;             /* base bet of last hand (AGAIN) */
    int32_t hands, wins, losses, pushes, blackjacks, refills;
} picco_bj_t;

static inline int picco_bj_rank(int card) { return card % 13 + 1; }
static inline int picco_bj_suit(int card) { return card / 13; }
static inline int picco_bj_card_value(int card)
{
    int r = picco_bj_rank(card);
    return r == 1 ? 11 : r > 10 ? 10 : r;
}

static inline int picco_bj_value(const uint8_t *h, int n)
{
    int total = 0, aces = 0;
    for (int i = 0; i < n; i++) {
        total += picco_bj_card_value(h[i]);
        if (picco_bj_rank(h[i]) == 1) aces++;
    }
    while (total > 21 && aces > 0) { total -= 10; aces--; }
    return total;
}

static inline int picco_bj_soft(const uint8_t *h, int n)
{
    int total = 0, aces = 0;
    for (int i = 0; i < n; i++) {
        total += picco_bj_card_value(h[i]);
        if (picco_bj_rank(h[i]) == 1) aces++;
    }
    while (total > 21 && aces > 0) { total -= 10; aces--; }
    return aces > 0;
}

static inline int picco_bj_is_bj(const uint8_t *h, int n)
{
    return n == 2 && picco_bj_value(h, n) == 21;
}

static inline uint32_t bj_rng(picco_bj_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void bj_shuffle(picco_bj_t *g)
{
    for (int i = 0; i < 52; i++) g->deck[i] = (uint8_t)i;
    for (int i = 51; i > 0; i--) {
        int j = (int)(bj_rng(g) % (uint32_t)(i + 1));
        uint8_t t = g->deck[i]; g->deck[i] = g->deck[j]; g->deck[j] = t;
    }
    g->pos = 0;
}

static inline void picco_bj_init(picco_bj_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    g->state = PICCO_BJ_BETTING;
    g->nhands = 1;
    g->rng = seed ? seed : 0xB1ACCu;
    bj_shuffle(g);
}

static inline uint8_t bj_draw(picco_bj_t *g)
{
    if (g->pos >= 52) bj_shuffle(g);   /* mid-hand safety net */
    return g->deck[g->pos++];
}

static inline int picco_bj_add_chip(picco_bj_t *g, int32_t amt)
{
    if (g->state != PICCO_BJ_BETTING || amt <= 0) return 0;
    if (g->bet + amt > g->bankroll) return 0;
    g->bet += amt;
    return 1;
}

static inline void picco_bj_clear_bet(picco_bj_t *g)
{
    if (g->state == PICCO_BJ_BETTING) g->bet = 0;
}

static inline int picco_bj_can_refill(const picco_bj_t *g)
{
    return g->state == PICCO_BJ_BETTING &&
           g->bankroll + g->bet < PICCO_CASINO_MIN_BET;
}

static inline int picco_bj_refill(picco_bj_t *g)
{
    if (!picco_bj_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    g->bet = 0;
    g->refills++;
    return 1;
}

/* Settle every hand against the dealer final total. Stake was
 * deducted when placed; winners get stake back plus winnings. */
static inline void bj_settle(picco_bj_t *g)
{
    int dv = picco_bj_value(g->dealer, g->dn);
    int32_t net = 0;
    for (int i = 0; i < g->nhands; i++) {
        int pv = picco_bj_value(g->hand[i], g->n[i]);
        int32_t stake = g->hand_bet[i];
        if (pv > 21) {
            net -= stake; g->losses++;
        } else if (g->nhands == 1 && picco_bj_is_bj(g->hand[i], g->n[i]) &&
                   !picco_bj_is_bj(g->dealer, g->dn)) {
            int32_t win = stake * 3 / 2;
            g->bankroll += stake + win;
            net += win; g->wins++; g->blackjacks++;
        } else if (dv > 21 || pv > dv) {
            g->bankroll += stake * 2;
            net += stake; g->wins++;
        } else if (pv == dv) {
            g->bankroll += stake;
            g->pushes++;
        } else {
            net -= stake; g->losses++;
        }
    }
    g->last_net = net;
    g->hands++;
    g->state = PICCO_BJ_DONE;
}

/* Dealer plays out (stands soft 17) unless every player hand
 * busted, then settle. */
static inline void bj_finish(picco_bj_t *g)
{
    int alive = 0;
    for (int i = 0; i < g->nhands; i++)
        if (picco_bj_value(g->hand[i], g->n[i]) <= 21) alive = 1;
    if (alive)
        while (picco_bj_value(g->dealer, g->dn) < 17 && g->dn < 12)
            g->dealer[g->dn++] = bj_draw(g);
    bj_settle(g);
}

/* Advance to the next unfinished hand, or finish the round. */
static inline void bj_advance(picco_bj_t *g)
{
    for (int i = 0; i < g->nhands; i++) {
        if (!g->hand_done[i]) { g->active = (int8_t)i; return; }
    }
    bj_finish(g);
}

static inline int picco_bj_deal(picco_bj_t *g)
{
    if (g->state != PICCO_BJ_BETTING) return 0;
    if (g->bet < PICCO_CASINO_MIN_BET || g->bet > g->bankroll) return 0;
    if (g->pos > 38) bj_shuffle(g);    /* fresh deck when low */
    g->bankroll -= g->bet;
    g->last_bet = g->bet;
    g->nhands = 1;
    g->active = 0;
    g->split_aces = 0;
    g->n[0] = g->n[1] = 0;
    g->hand_done[0] = g->hand_done[1] = 0;
    g->hand_bet[0] = g->bet;
    g->hand_bet[1] = 0;
    g->dn = 0;
    g->hand[0][g->n[0]++] = bj_draw(g);
    g->dealer[g->dn++] = bj_draw(g);
    g->hand[0][g->n[0]++] = bj_draw(g);
    g->dealer[g->dn++] = bj_draw(g);
    g->bet = 0;
    g->state = PICCO_BJ_PLAYING;
    /* Naturals settle at once (dealer peek simplification). */
    if (picco_bj_is_bj(g->hand[0], 2) || picco_bj_is_bj(g->dealer, 2)) {
        g->hand_done[0] = 1;
        bj_settle(g);
    }
    return 1;
}

static inline int picco_bj_hit(picco_bj_t *g)
{
    if (g->state != PICCO_BJ_PLAYING || g->split_aces) return 0;
    int i = g->active;
    if (g->n[i] >= 12) return 0;
    g->hand[i][g->n[i]++] = bj_draw(g);
    if (picco_bj_value(g->hand[i], g->n[i]) >= 21) {
        g->hand_done[i] = 1;
        bj_advance(g);
    }
    return 1;
}

static inline int picco_bj_stand(picco_bj_t *g)
{
    if (g->state != PICCO_BJ_PLAYING) return 0;
    g->hand_done[g->active] = 1;
    bj_advance(g);
    return 1;
}

static inline int picco_bj_can_double(const picco_bj_t *g)
{
    return g->state == PICCO_BJ_PLAYING && !g->split_aces &&
           g->n[g->active] == 2 &&
           g->bankroll >= g->hand_bet[g->active];
}

static inline int picco_bj_double(picco_bj_t *g)
{
    if (!picco_bj_can_double(g)) return 0;
    int i = g->active;
    g->bankroll -= g->hand_bet[i];
    g->hand_bet[i] *= 2;
    g->hand[i][g->n[i]++] = bj_draw(g);
    g->hand_done[i] = 1;
    bj_advance(g);
    return 1;
}

static inline int picco_bj_can_split(const picco_bj_t *g)
{
    return g->state == PICCO_BJ_PLAYING && g->nhands == 1 &&
           g->n[0] == 2 &&
           picco_bj_card_value(g->hand[0][0]) ==
               picco_bj_card_value(g->hand[0][1]) &&
           g->bankroll >= g->hand_bet[0];
}

static inline int picco_bj_split(picco_bj_t *g)
{
    if (!picco_bj_can_split(g)) return 0;
    g->bankroll -= g->hand_bet[0];
    g->hand_bet[1] = g->hand_bet[0];
    g->hand[1][0] = g->hand[0][1];
    g->n[0] = 1;
    g->n[1] = 1;
    g->nhands = 2;
    g->active = 0;
    g->hand[0][g->n[0]++] = bj_draw(g);
    g->hand[1][g->n[1]++] = bj_draw(g);
    if (picco_bj_rank(g->hand[0][0]) == 1) {
        g->split_aces = 1;             /* one card each, done */
        g->hand_done[0] = g->hand_done[1] = 1;
        bj_finish(g);
    }
    return 1;
}

/* DONE -> BETTING with a clean table (bankroll/stats kept). */
static inline void picco_bj_new_bet(picco_bj_t *g)
{
    if (g->state != PICCO_BJ_DONE) return;
    g->state = PICCO_BJ_BETTING;
    g->bet = 0;
    g->nhands = 1;
    g->active = 0;
    g->n[0] = g->n[1] = 0;
    g->dn = 0;
}

/* DONE -> deal the same base bet again, if affordable. */
static inline int picco_bj_again(picco_bj_t *g)
{
    if (g->state != PICCO_BJ_DONE) return 0;
    if (g->last_bet < PICCO_CASINO_MIN_BET ||
        g->last_bet > g->bankroll) return 0;
    picco_bj_new_bet(g);
    g->bet = g->last_bet;
    return picco_bj_deal(g);
}

/* ─── Save pack/unpack: versioned, checksummed, range-checked ── */
static inline void bj_put32(uint8_t *b, int *o, int32_t v)
{
    uint32_t u = (uint32_t)v;
    b[(*o)++] = (uint8_t)u;
    b[(*o)++] = (uint8_t)(u >> 8);
    b[(*o)++] = (uint8_t)(u >> 16);
    b[(*o)++] = (uint8_t)(u >> 24);
}
static inline int32_t bj_get32(const uint8_t *b, int *o)
{
    uint32_t u = (uint32_t)b[*o] | ((uint32_t)b[*o + 1] << 8) |
                 ((uint32_t)b[*o + 2] << 16) |
                 ((uint32_t)b[*o + 3] << 24);
    *o += 4;
    return (int32_t)u;
}

static inline int picco_bj_pack(const picco_bj_t *g, uint8_t *buf, int cap)
{
    int need = 4 + 4 * 12 + 6 + 12 * 3 + 4 + 52 + 4 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'B'; buf[o++] = 'J'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    bj_put32(buf, &o, g->bet);
    bj_put32(buf, &o, g->hand_bet[0]);
    bj_put32(buf, &o, g->hand_bet[1]);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->last_bet);
    bj_put32(buf, &o, g->hands);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->losses);
    bj_put32(buf, &o, g->pushes);
    bj_put32(buf, &o, g->blackjacks);
    bj_put32(buf, &o, g->refills);
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->nhands;
    buf[o++] = (uint8_t)g->active;
    buf[o++] = (uint8_t)g->split_aces;
    buf[o++] = (uint8_t)g->pos;
    buf[o++] = (uint8_t)g->dn;
    for (int i = 0; i < 12; i++) buf[o++] = g->hand[0][i];
    for (int i = 0; i < 12; i++) buf[o++] = g->hand[1][i];
    for (int i = 0; i < 12; i++) buf[o++] = g->dealer[i];
    buf[o++] = (uint8_t)g->n[0];
    buf[o++] = (uint8_t)g->n[1];
    buf[o++] = (uint8_t)g->hand_done[0];
    buf[o++] = (uint8_t)g->hand_done[1];
    for (int i = 0; i < 52; i++) buf[o++] = g->deck[i];
    bj_put32(buf, &o, (int32_t)g->rng);
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_bj_unpack(picco_bj_t *g, const uint8_t *buf, int len)
{
    int need = 4 + 4 * 12 + 6 + 12 * 3 + 4 + 52 + 4 + 1;
    if (len != need) return 0;
    if (buf[0] != 'B' || buf[1] != 'J' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++) sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_bj_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    t.bet = bj_get32(buf, &o);
    t.hand_bet[0] = bj_get32(buf, &o);
    t.hand_bet[1] = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.last_bet = bj_get32(buf, &o);
    t.hands = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.losses = bj_get32(buf, &o);
    t.pushes = bj_get32(buf, &o);
    t.blackjacks = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.state = (int8_t)buf[o++];
    t.nhands = (int8_t)buf[o++];
    t.active = (int8_t)buf[o++];
    t.split_aces = (int8_t)buf[o++];
    t.pos = (int8_t)buf[o++];
    t.dn = (int8_t)buf[o++];
    for (int i = 0; i < 12; i++) t.hand[0][i] = buf[o++];
    for (int i = 0; i < 12; i++) t.hand[1][i] = buf[o++];
    for (int i = 0; i < 12; i++) t.dealer[i] = buf[o++];
    t.n[0] = (int8_t)buf[o++];
    t.n[1] = (int8_t)buf[o++];
    t.hand_done[0] = (int8_t)buf[o++];
    t.hand_done[1] = (int8_t)buf[o++];
    for (int i = 0; i < 52; i++) t.deck[i] = buf[o++];
    t.rng = (uint32_t)bj_get32(buf, &o);
    if (t.bankroll < 0 || t.bet < 0 || t.hand_bet[0] < 0 ||
        t.hand_bet[1] < 0 || t.state < 0 || t.state > 2 ||
        t.nhands < 1 || t.nhands > 2 || t.active < 0 || t.active > 1 ||
        t.pos < 0 || t.pos > 52 || t.dn < 0 || t.dn > 12 ||
        t.n[0] < 0 || t.n[0] > 12 || t.n[1] < 0 || t.n[1] > 12)
        return 0;
    for (int i = 0; i < 52; i++) if (t.deck[i] > 51) return 0;
    for (int i = 0; i < t.n[0]; i++) if (t.hand[0][i] > 51) return 0;
    for (int i = 0; i < t.n[1]; i++) if (t.hand[1][i] > 51) return 0;
    for (int i = 0; i < t.dn; i++) if (t.dealer[i] > 51) return 0;
    *g = t;
    return 1;
}

/* ─── Video Poker: Jacks or Better ────────────────────────────────
 * Same shared bankroll (UI mirrors it with Blackjack + the
 * "casino_bank" NVS key). Fresh shuffled deck every hand, like a
 * machine. Bet: chips stack to PICCO_VP_MAX_BET; MAX BET stakes
 * min(bankroll, cap) and unlocks the 800x royal (250x otherwise).
 * Paytable (x stake): Jacks+ 1, two pair 2, trips 3, straight 4,
 * flush 6, full house 9, quads 25, straight flush 50, royal
 * 250 / 800 at max bet. Payout includes the stake back (a pair
 * of Jacks returns exactly the bet). */
#define PICCO_VP_BETTING 0
#define PICCO_VP_HOLD    1
#define PICCO_VP_DONE    2
#define PICCO_VP_MAX_BET 500
#define PICCO_VP_SAVE_MAX 160

enum {
    PICCO_VP_NONE = 0, PICCO_VP_JACKS, PICCO_VP_TWO_PAIR,
    PICCO_VP_TRIPS, PICCO_VP_STRAIGHT, PICCO_VP_FLUSH,
    PICCO_VP_FULL_HOUSE, PICCO_VP_QUADS, PICCO_VP_STRAIGHT_FLUSH,
    PICCO_VP_ROYAL
};

typedef struct {
    int32_t bankroll;             /* shared across casino games */
    int32_t bet;                  /* staged bet while BETTING */
    int32_t stake;                /* bet in play (deducted) */
    int8_t state;                 /* PICCO_VP_* */
    int8_t max_bet;               /* royal pays 800x */
    uint8_t hand[5];
    uint8_t hold_mask;            /* bit i = card i held */
    uint8_t deck[52];
    int8_t pos;                   /* next card to draw */
    uint32_t rng;
    int32_t last_net, last_payout, last_bet;
    int8_t last_cat, last_max;
    int32_t hands, wins, losses, royals, refills, best_win;
} picco_vp_t;

static inline int picco_vp_eval(const uint8_t h[5])
{
    int cnt[14] = {0};
    int flush = 1;
    for (int i = 0; i < 5; i++) {
        cnt[picco_bj_rank(h[i])]++;
        if (picco_bj_suit(h[i]) != picco_bj_suit(h[0])) flush = 0;
    }
    int pairs = 0, trips = 0, quads = 0, high_pair = 0;
    int distinct = 0, lo = 14, hi = 0;
    for (int r = 1; r <= 13; r++) {
        if (!cnt[r]) continue;
        distinct++;
        if (r < lo) lo = r;
        if (r > hi) hi = r;
        if (cnt[r] == 2) {
            pairs++;
            if (r == 1 || r >= 11) high_pair = 1;
        } else if (cnt[r] == 3) trips++;
        else if (cnt[r] == 4) quads++;
    }
    int broadway = cnt[1] && cnt[10] && cnt[11] && cnt[12] && cnt[13];
    int straight = distinct == 5 &&
        (hi - lo == 4 || broadway ||
         (cnt[1] && cnt[2] && cnt[3] && cnt[4] && cnt[5])); /* wheel */
    if (straight && flush)
        return broadway ? PICCO_VP_ROYAL : PICCO_VP_STRAIGHT_FLUSH;
    if (quads) return PICCO_VP_QUADS;
    if (trips && pairs) return PICCO_VP_FULL_HOUSE;
    if (flush) return PICCO_VP_FLUSH;
    if (straight) return PICCO_VP_STRAIGHT;
    if (trips) return PICCO_VP_TRIPS;
    if (pairs == 2) return PICCO_VP_TWO_PAIR;
    if (pairs == 1 && high_pair) return PICCO_VP_JACKS;
    return PICCO_VP_NONE;
}

static inline int32_t picco_vp_mult(int cat, int max_bet)
{
    static const int16_t M[10] = {0, 1, 2, 3, 4, 6, 9, 25, 50, 250};
    if (cat < 0 || cat > PICCO_VP_ROYAL) return 0;
    if (cat == PICCO_VP_ROYAL && max_bet) return 800;
    return M[cat];
}

static inline const char *picco_vp_cat_name(int cat)
{
    static const char *const N[10] = {
        "NO WIN", "JACKS OR BETTER", "TWO PAIR", "THREE OF A KIND",
        "STRAIGHT", "FLUSH", "FULL HOUSE", "FOUR OF A KIND",
        "STRAIGHT FLUSH", "ROYAL FLUSH"};
    return (cat >= 0 && cat <= PICCO_VP_ROYAL) ? N[cat] : "NO WIN";
}

static inline uint32_t vp_rng(picco_vp_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void vp_shuffle(picco_vp_t *g)
{
    for (int i = 0; i < 52; i++) g->deck[i] = (uint8_t)i;
    for (int i = 51; i > 0; i--) {
        int j = (int)(vp_rng(g) % (uint32_t)(i + 1));
        uint8_t t = g->deck[i]; g->deck[i] = g->deck[j]; g->deck[j] = t;
    }
    g->pos = 0;
}

static inline void picco_vp_init(picco_vp_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    g->state = PICCO_VP_BETTING;
    g->rng = seed ? seed : 0x51DEu;
    vp_shuffle(g);
}

static inline int picco_vp_add_chip(picco_vp_t *g, int32_t amt)
{
    if (g->state != PICCO_VP_BETTING || amt <= 0) return 0;
    if (g->bet + amt > g->bankroll) return 0;
    if (g->bet + amt > PICCO_VP_MAX_BET) return 0;
    g->bet += amt;
    g->max_bet = 0;               /* hand-built bet: no royal bonus */
    return 1;
}

static inline void picco_vp_clear_bet(picco_vp_t *g)
{
    if (g->state == PICCO_VP_BETTING) { g->bet = 0; g->max_bet = 0; }
}

static inline int picco_vp_set_max_bet(picco_vp_t *g)
{
    if (g->state != PICCO_VP_BETTING) return 0;
    int32_t amt = g->bankroll < PICCO_VP_MAX_BET ? g->bankroll
                                                 : PICCO_VP_MAX_BET;
    if (amt < PICCO_CASINO_MIN_BET) return 0;
    g->bet = amt;
    g->max_bet = 1;
    return 1;
}

static inline int picco_vp_can_refill(const picco_vp_t *g)
{
    return g->state == PICCO_VP_BETTING &&
           g->bankroll + g->bet < PICCO_CASINO_MIN_BET;
}

static inline int picco_vp_refill(picco_vp_t *g)
{
    if (!picco_vp_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    g->bet = 0;
    g->max_bet = 0;
    g->refills++;
    return 1;
}

static inline int picco_vp_deal(picco_vp_t *g)
{
    if (g->state != PICCO_VP_BETTING) return 0;
    if (g->bet < PICCO_CASINO_MIN_BET || g->bet > g->bankroll) return 0;
    vp_shuffle(g);                /* fresh deck every hand */
    g->bankroll -= g->bet;
    g->stake = g->bet;
    g->last_bet = g->bet;
    g->last_max = g->max_bet;
    g->bet = 0;
    g->hold_mask = 0;
    for (int i = 0; i < 5; i++) g->hand[i] = g->deck[g->pos++];
    g->state = PICCO_VP_HOLD;
    return 1;
}

static inline int picco_vp_toggle_hold(picco_vp_t *g, int i)
{
    if (g->state != PICCO_VP_HOLD || i < 0 || i > 4) return 0;
    g->hold_mask = (uint8_t)(g->hold_mask ^ (1u << i));
    return 1;
}

static inline int picco_vp_draw(picco_vp_t *g)
{
    if (g->state != PICCO_VP_HOLD) return 0;
    for (int i = 0; i < 5; i++)
        if (!(g->hold_mask & (1u << i)))
            g->hand[i] = g->deck[g->pos++];   /* same deck: no dupes */
    int cat = picco_vp_eval(g->hand);
    g->last_cat = (int8_t)cat;
    g->last_payout = g->stake * picco_vp_mult(cat, g->max_bet);
    /* Saturate: a lifetime of royals must not overflow the bank. */
    g->bankroll = g->bankroll > 2147483647 - g->last_payout
                      ? 2147483647
                      : g->bankroll + g->last_payout;
    g->last_net = g->last_payout - g->stake;
    if (g->last_net > g->best_win) g->best_win = g->last_net;
    g->hands++;
    if (cat != PICCO_VP_NONE) g->wins++; else g->losses++;
    if (cat == PICCO_VP_ROYAL) g->royals++;
    g->state = PICCO_VP_DONE;
    return 1;
}

static inline void picco_vp_new_bet(picco_vp_t *g)
{
    if (g->state != PICCO_VP_DONE) return;
    g->state = PICCO_VP_BETTING;
    g->bet = 0;
    g->stake = 0;
    g->max_bet = 0;
    g->hold_mask = 0;
}

static inline int picco_vp_again(picco_vp_t *g)
{
    if (g->state != PICCO_VP_DONE) return 0;
    if (g->last_bet < PICCO_CASINO_MIN_BET ||
        g->last_bet > g->bankroll) return 0;
    picco_vp_new_bet(g);
    g->bet = g->last_bet;
    g->max_bet = g->last_max;
    return picco_vp_deal(g);
}

/* Save pack/unpack: versioned, checksummed, range-checked.
 * "VP" v1, 120 bytes. */
static inline int picco_vp_pack(const picco_vp_t *g, uint8_t *buf, int cap)
{
    int need = 4 + 4 * 12 + 6 + 5 + 52 + 4 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'V'; buf[o++] = 'P'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    bj_put32(buf, &o, g->bet);
    bj_put32(buf, &o, g->stake);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->last_payout);
    bj_put32(buf, &o, g->last_bet);
    bj_put32(buf, &o, g->hands);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->losses);
    bj_put32(buf, &o, g->royals);
    bj_put32(buf, &o, g->refills);
    bj_put32(buf, &o, g->best_win);
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->max_bet;
    buf[o++] = g->hold_mask;
    buf[o++] = (uint8_t)g->pos;
    buf[o++] = (uint8_t)g->last_cat;
    buf[o++] = (uint8_t)g->last_max;
    for (int i = 0; i < 5; i++) buf[o++] = g->hand[i];
    for (int i = 0; i < 52; i++) buf[o++] = g->deck[i];
    bj_put32(buf, &o, (int32_t)g->rng);
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_vp_unpack(picco_vp_t *g, const uint8_t *buf, int len)
{
    int need = 4 + 4 * 12 + 6 + 5 + 52 + 4 + 1;
    if (len != need) return 0;
    if (buf[0] != 'V' || buf[1] != 'P' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++) sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_vp_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    t.bet = bj_get32(buf, &o);
    t.stake = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.last_payout = bj_get32(buf, &o);
    t.last_bet = bj_get32(buf, &o);
    t.hands = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.losses = bj_get32(buf, &o);
    t.royals = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.best_win = bj_get32(buf, &o);
    t.state = (int8_t)buf[o++];
    t.max_bet = (int8_t)buf[o++];
    t.hold_mask = buf[o++];
    t.pos = (int8_t)buf[o++];
    t.last_cat = (int8_t)buf[o++];
    t.last_max = (int8_t)buf[o++];
    for (int i = 0; i < 5; i++) t.hand[i] = buf[o++];
    for (int i = 0; i < 52; i++) t.deck[i] = buf[o++];
    t.rng = (uint32_t)bj_get32(buf, &o);
    if (t.bankroll < 0 || t.bet < 0 || t.bet > PICCO_VP_MAX_BET ||
        t.stake < 0 || t.stake > PICCO_VP_MAX_BET ||
        t.state < 0 || t.state > 2 || t.hold_mask > 0x1F ||
        t.pos < 0 || t.pos > 52 ||
        t.last_cat < 0 || t.last_cat > PICCO_VP_ROYAL)
        return 0;
    uint64_t seen = 0;
    for (int i = 0; i < 52; i++) {
        if (t.deck[i] > 51 || (seen & (1ull << t.deck[i]))) return 0;
        seen |= 1ull << t.deck[i];
    }
    for (int i = 0; i < 5; i++) if (t.hand[i] > 51) return 0;
    *g = t;
    return 1;
}

#endif /* PICCO_CASINO_H */
