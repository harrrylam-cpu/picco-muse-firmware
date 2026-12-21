/* Casino: shared paper-chip bankroll + Blackjack + Video Poker +
 * Texas Hold'em, pure logic, no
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

/* ─── Texas Hold'em: you vs 3 AI dash players ─────────────────────
 * Blinds 5/10, buy-in/top-up to 500 from the shared bankroll
 * (stack is separate from bankroll while at the table; cash out
 * returns it). AI stacks are house chips, topped back to 500
 * between hands when short. Full betting rules: min-raise,
 * short all-in raises do not reopen raising for players who
 * already acted, side pots by committed level, odd split chips
 * to the first winner left of the button. AI: Chen-formula
 * preflop, made-hand + draw heuristic postflop, three
 * personalities (1 cautious, 2 balanced, 3 reckless). */
#define PICCO_HE_IDLE    0
#define PICCO_HE_BETTING 1
#define PICCO_HE_DONE    2
#define PICCO_HE_FOLD    0
#define PICCO_HE_CHECK   1
#define PICCO_HE_CALL    2
#define PICCO_HE_RAISE   3
#define PICCO_HE_SB      5
#define PICCO_HE_BB      10
#define PICCO_HE_BUYIN   500
#define PICCO_HE_SAVE_MAX 224

typedef struct {
    int32_t bankroll;             /* shared, not at the table */
    int32_t stack[4];             /* 0 = Harry, 1..3 = AI dash */
    int32_t bet[4];               /* this betting round */
    int32_t committed[4];         /* whole hand (side pots) */
    int32_t winnings[4];
    int32_t current_bet, min_raise;
    uint8_t hole[4][2];
    uint8_t board[5];
    uint8_t deck[52];
    int8_t state, street;         /* street 0 pre .. 3 river */
    int8_t button, to_act, nboard, pos;
    int8_t folded[4], acted[4], no_reraise[4];
    int8_t last_actor, last_action, showdown, win_cat, winner_mask;
    int32_t last_amount, last_net, last_pot;
    uint32_t rng;
    int32_t hands, wins, losses, biggest_pot, showdowns;
    int32_t refills, rebuys;
} picco_he_t;

static inline int picco_he_rank14(int card)
{
    int r = picco_bj_rank(card);
    return r == 1 ? 14 : r;
}

/* Best-5-of-7 score: category<<20 | five 4-bit tiebreak ranks.
 * Works for 5..7 cards. Categories 0 high .. 8 straight flush. */
static inline uint32_t picco_he_eval(const uint8_t *cards, int n)
{
    int cnt[15] = {0}, suit_cnt[4] = {0};
    for (int i = 0; i < n; i++) {
        cnt[picco_he_rank14(cards[i])]++;
        suit_cnt[picco_bj_suit(cards[i])]++;
    }
    int flush_suit = -1;
    for (int s = 0; s < 4; s++) if (suit_cnt[s] >= 5) flush_suit = s;
    /* Straight high card (5 = wheel), optionally within a suit. */
    int straight_hi = 0, sf_hi = 0;
    for (int hi = 14; hi >= 5; hi--) {
        int ok = 1, okf = flush_suit >= 0;
        for (int k = 0; k < 5; k++) {
            int r = hi - k == 1 ? 14 : hi - k;
            if (!cnt[r]) ok = 0;
            if (okf) {
                int found = 0;
                for (int i = 0; i < n; i++)
                    if (picco_he_rank14(cards[i]) == r &&
                        picco_bj_suit(cards[i]) == flush_suit)
                        found = 1;
                if (!found) okf = 0;
            }
        }
        if (ok && !straight_hi) straight_hi = hi;
        if (okf && !sf_hi) sf_hi = hi;
    }
    /* Groups sorted by count desc, then rank desc. */
    int gr[7], gc[7], ng = 0;
    for (int r = 14; r >= 2; r--)
        if (cnt[r]) { gr[ng] = r; gc[ng] = cnt[r]; ng++; }
    for (int i = 0; i < ng; i++)
        for (int j = i + 1; j < ng; j++)
            if (gc[j] > gc[i] || (gc[j] == gc[i] && gr[j] > gr[i])) {
                int t = gr[i]; gr[i] = gr[j]; gr[j] = t;
                t = gc[i]; gc[i] = gc[j]; gc[j] = t;
            }
    int cat, tb[5] = {0, 0, 0, 0, 0};
    if (sf_hi) {
        cat = 8; tb[0] = sf_hi;
    } else if (gc[0] == 4) {
        cat = 7; tb[0] = gr[0]; tb[1] = gr[1];
    } else if (gc[0] == 3 && ng > 1 && gc[1] >= 2) {
        cat = 6; tb[0] = gr[0]; tb[1] = gr[1];
    } else if (flush_suit >= 0) {
        cat = 5;
        int m = 0;
        for (int r = 14; r >= 2 && m < 5; r--)
            for (int i = 0; i < n && m < 5; i++)
                if (picco_he_rank14(cards[i]) == r &&
                    picco_bj_suit(cards[i]) == flush_suit)
                    tb[m++] = r;
    } else if (straight_hi) {
        cat = 4; tb[0] = straight_hi;
    } else if (gc[0] == 3) {
        cat = 3; tb[0] = gr[0]; tb[1] = gr[1]; tb[2] = gr[2];
    } else if (gc[0] == 2 && ng > 1 && gc[1] == 2) {
        cat = 2; tb[0] = gr[0]; tb[1] = gr[1]; tb[2] = gr[2];
    } else if (gc[0] == 2) {
        cat = 1; tb[0] = gr[0]; tb[1] = gr[1]; tb[2] = gr[2];
        tb[3] = gr[3];
    } else {
        cat = 0;
        for (int i = 0; i < ng && i < 5; i++) tb[i] = gr[i];
    }
    uint32_t score = (uint32_t)cat << 20;
    for (int i = 0; i < 5; i++)
        score |= (uint32_t)(tb[i] & 0xF) << (16 - 4 * i);
    return score;
}

static inline int picco_he_eval_cat(uint32_t score)
{
    return (int)(score >> 20);
}

static inline const char *picco_he_cat_name(int cat)
{
    static const char *const N[9] = {
        "HIGH CARD", "PAIR", "TWO PAIR", "THREE OF A KIND",
        "STRAIGHT", "FLUSH", "FULL HOUSE", "FOUR OF A KIND",
        "STRAIGHT FLUSH"};
    return (cat >= 0 && cat <= 8) ? N[cat] : "";
}

static inline uint32_t he_rng(picco_he_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void picco_he_init(picco_he_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    for (int i = 1; i < 4; i++) g->stack[i] = PICCO_HE_BUYIN;
    g->state = PICCO_HE_IDLE;
    g->button = 3;                /* first deal: Harry is button */
    g->last_actor = -1;
    g->win_cat = -1;
    g->rng = seed ? seed : 0x401DEu;
}

static inline int32_t picco_he_pot(const picco_he_t *g)
{
    int32_t pot = 0;
    for (int i = 0; i < 4; i++) pot += g->committed[i];
    return pot;
}

static inline int32_t picco_he_to_call(const picco_he_t *g, int p)
{
    int32_t tc = g->current_bet - g->bet[p];
    return tc > 0 ? tc : 0;
}

static inline int32_t picco_he_min_raise_to(const picco_he_t *g)
{
    return g->current_bet + g->min_raise;
}

static inline int32_t picco_he_max_raise_to(const picco_he_t *g, int p)
{
    return g->bet[p] + g->stack[p];
}

/* Raise sizing presets for big buttons: 0 min, 1 half-pot,
 * 2 pot, 3 all-in. Returns target bet-round total. */
static inline int32_t picco_he_raise_preset(const picco_he_t *g, int p,
                                            int kind)
{
    int32_t pot = picco_he_pot(g);
    int32_t target;
    if (kind == 3) return picco_he_max_raise_to(g, p);
    if (kind == 2) target = g->current_bet + pot;
    else if (kind == 1) target = g->current_bet + pot / 2;
    else target = picco_he_min_raise_to(g);
    if (target < picco_he_min_raise_to(g))
        target = picco_he_min_raise_to(g);
    if (target > picco_he_max_raise_to(g, p))
        target = picco_he_max_raise_to(g, p);
    return target;
}

static inline int picco_he_buyin(picco_he_t *g)
{
    if (g->state == PICCO_HE_BETTING) return 0;
    if (g->stack[0] >= PICCO_HE_BUYIN || g->bankroll <= 0) return 0;
    int32_t amt = PICCO_HE_BUYIN - g->stack[0];
    if (amt > g->bankroll) amt = g->bankroll;
    g->bankroll -= amt;
    g->stack[0] += amt;
    g->rebuys++;
    return 1;
}

static inline int picco_he_cashout(picco_he_t *g)
{
    if (g->state == PICCO_HE_BETTING || g->stack[0] <= 0) return 0;
    g->bankroll += g->stack[0];
    g->stack[0] = 0;
    return 1;
}

static inline int picco_he_can_refill(const picco_he_t *g)
{
    return g->state != PICCO_HE_BETTING &&
           g->bankroll + g->stack[0] < PICCO_HE_BB;
}

static inline int picco_he_refill(picco_he_t *g)
{
    if (!picco_he_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    g->refills++;
    return 1;
}

/* Distribute the pot by committed levels (side pots). Adds
 * winnings to stacks; caller sets state/stats. */
static inline void picco_he_award(picco_he_t *g)
{
    for (int i = 0; i < 4; i++) g->winnings[i] = 0;
    g->winner_mask = 0;
    g->win_cat = -1;
    g->last_pot = picco_he_pot(g);
    /* Showdown scores for non-folded players. */
    uint32_t score[4] = {0, 0, 0, 0};
    int alive = 0;
    for (int i = 0; i < 4; i++) {
        if (g->folded[i]) continue;
        alive++;
        if (g->nboard == 5) {
            uint8_t seven[7];
            seven[0] = g->hole[i][0]; seven[1] = g->hole[i][1];
            for (int k = 0; k < 5; k++) seven[2 + k] = g->board[k];
            score[i] = picco_he_eval(seven, 7);
        }
    }
    if (alive == 1) {
        for (int i = 0; i < 4; i++)
            if (!g->folded[i]) {
                g->winnings[i] = g->last_pot;
                g->winner_mask = (int8_t)(1 << i);
            }
    } else {
        int32_t levels[4];
        int nl = 0;
        for (int i = 0; i < 4; i++) {
            if (g->committed[i] <= 0) continue;
            int seen = 0;
            for (int j = 0; j < nl; j++)
                if (levels[j] == g->committed[i]) seen = 1;
            if (!seen) levels[nl++] = g->committed[i];
        }
        for (int i = 0; i < nl; i++)
            for (int j = i + 1; j < nl; j++)
                if (levels[j] < levels[i]) {
                    int32_t t = levels[i]; levels[i] = levels[j];
                    levels[j] = t;
                }
        int32_t prev = 0;
        for (int li = 0; li < nl; li++) {
            int32_t level = levels[li];
            int contributors = 0;
            for (int i = 0; i < 4; i++)
                if (g->committed[i] >= level) contributors++;
            int32_t slice = (level - prev) * contributors;
            prev = level;
            if (slice <= 0) continue;
            uint32_t best = 0;
            for (int i = 0; i < 4; i++)
                if (!g->folded[i] && g->committed[i] >= level &&
                    score[i] > best)
                    best = score[i];
            int winners[4], nw = 0;
            for (int i = 0; i < 4; i++)
                if (!g->folded[i] && g->committed[i] >= level &&
                    score[i] == best)
                    winners[nw++] = i;
            if (nw == 0) {        /* uncalled excess: best alive */
                for (int i = 0; i < 4; i++)
                    if (!g->folded[i] && score[i] > best)
                        best = score[i];
                for (int i = 0; i < 4; i++)
                    if (!g->folded[i] && score[i] == best)
                        winners[nw++] = i;
            }
            if (nw == 0) continue;
            int32_t share = slice / nw;
            int32_t odd = slice - share * nw;
            for (int w = 0; w < nw; w++) {
                g->winnings[winners[w]] += share;
                g->winner_mask |= (int8_t)(1 << winners[w]);
            }
            /* Odd chips: first winners left of the button. */
            for (int k = 1; k <= 4 && odd > 0; k++) {
                int p = (g->button + k) % 4;
                for (int w = 0; w < nw; w++)
                    if (winners[w] == p && odd > 0) {
                        g->winnings[p]++;
                        odd--;
                    }
            }
            if (g->nboard == 5)
                g->win_cat = (int8_t)picco_he_eval_cat(best);
        }
    }
    for (int i = 0; i < 4; i++) g->stack[i] += g->winnings[i];
    g->last_net = g->winnings[0] - g->committed[0];
}

static inline void he_finish(picco_he_t *g, int showdown)
{
    g->showdown = (int8_t)showdown;
    picco_he_award(g);
    g->hands++;
    if (g->last_net > 0) g->wins++;
    else if (g->last_net < 0) g->losses++;
    if (showdown) g->showdowns++;
    if (g->last_pot > g->biggest_pot) g->biggest_pot = g->last_pot;
    g->state = PICCO_HE_DONE;
    g->to_act = -1;
}

static inline int he_can_act(const picco_he_t *g, int p)
{
    return !g->folded[p] && g->stack[p] > 0;
}

static inline int he_round_complete(const picco_he_t *g)
{
    int can = 0, can_p = -1;
    for (int i = 0; i < 4; i++)
        if (he_can_act(g, i)) { can++; can_p = i; }
    if (can == 0) return 1;
    if (can == 1) return g->bet[can_p] >= g->current_bet;
    for (int i = 0; i < 4; i++) {
        if (!he_can_act(g, i)) continue;
        if (!g->acted[i] || g->bet[i] < g->current_bet) return 0;
    }
    return 1;
}

/* After any action (or the deal): close the round, deal streets,
 * run out all-ins, or pick the next player who must act. */
static inline void he_progress(picco_he_t *g, int next_start)
{
    for (;;) {
        int alive = 0;
        for (int i = 0; i < 4; i++) if (!g->folded[i]) alive++;
        if (alive <= 1) { he_finish(g, 0); return; }
        if (!he_round_complete(g)) {
            for (int k = 0; k < 4; k++) {
                int p = (next_start + k) % 4;
                if (he_can_act(g, p) &&
                    (!g->acted[p] || g->bet[p] < g->current_bet)) {
                    g->to_act = (int8_t)p;
                    return;
                }
            }
            return;               /* unreachable, stay safe */
        }
        if (g->street >= 3) { he_finish(g, 1); return; }
        g->street++;
        int want = g->street == 1 ? 3 : g->street == 2 ? 4 : 5;
        while (g->nboard < want && g->pos < 52)
            g->board[g->nboard++] = g->deck[g->pos++];
        for (int i = 0; i < 4; i++) {
            g->bet[i] = 0;
            g->acted[i] = 0;
            g->no_reraise[i] = 0;
        }
        g->current_bet = 0;
        g->min_raise = PICCO_HE_BB;
        next_start = g->button + 1;
    }
}

static inline int picco_he_deal(picco_he_t *g)
{
    if (g->state == PICCO_HE_BETTING) return 0;
    if (g->stack[0] <= 0) return 0;
    for (int i = 1; i < 4; i++)
        if (g->stack[i] < 100) g->stack[i] = PICCO_HE_BUYIN;
    g->button = (int8_t)((g->button + 1) % 4);
    for (int i = 0; i < 52; i++) g->deck[i] = (uint8_t)i;
    for (int i = 51; i > 0; i--) {
        int j = (int)(he_rng(g) % (uint32_t)(i + 1));
        uint8_t t = g->deck[i]; g->deck[i] = g->deck[j]; g->deck[j] = t;
    }
    g->pos = 0;
    g->street = 0;
    g->nboard = 0;
    g->current_bet = 0;
    g->min_raise = PICCO_HE_BB;
    g->last_actor = -1;
    g->last_amount = 0;
    g->showdown = 0;
    g->winner_mask = 0;
    g->win_cat = -1;
    for (int i = 0; i < 4; i++) {
        g->bet[i] = 0;
        g->committed[i] = 0;
        g->winnings[i] = 0;
        g->folded[i] = 0;
        g->acted[i] = 0;
        g->no_reraise[i] = 0;
    }
    for (int round = 0; round < 2; round++)
        for (int k = 1; k <= 4; k++) {
            int p = (g->button + k) % 4;
            g->hole[p][round] = g->deck[g->pos++];
        }
    /* Blinds (short stacks post what they have). */
    int sb = (g->button + 1) % 4, bb = (g->button + 2) % 4;
    int32_t amt = g->stack[sb] < PICCO_HE_SB ? g->stack[sb] : PICCO_HE_SB;
    g->stack[sb] -= amt; g->bet[sb] = amt; g->committed[sb] = amt;
    amt = g->stack[bb] < PICCO_HE_BB ? g->stack[bb] : PICCO_HE_BB;
    g->stack[bb] -= amt; g->bet[bb] = amt; g->committed[bb] = amt;
    g->current_bet = g->bet[sb] > g->bet[bb] ? g->bet[sb] : g->bet[bb];
    g->state = PICCO_HE_BETTING;
    he_progress(g, g->button + 3);
    return 1;
}

static inline int picco_he_act(picco_he_t *g, int p, int action,
                               int32_t raise_to)
{
    if (g->state != PICCO_HE_BETTING || p != g->to_act) return 0;
    if (p < 0 || p > 3 || !he_can_act(g, p)) return 0;
    int32_t to_call = picco_he_to_call(g, p);
    if (action == PICCO_HE_FOLD) {
        g->folded[p] = 1;
        g->acted[p] = 1;
        g->last_amount = 0;
    } else if (action == PICCO_HE_CHECK) {
        if (to_call > 0) return 0;
        g->acted[p] = 1;
        g->last_amount = 0;
    } else if (action == PICCO_HE_CALL) {
        if (to_call <= 0) return 0;
        int32_t amt = to_call < g->stack[p] ? to_call : g->stack[p];
        g->stack[p] -= amt;
        g->bet[p] += amt;
        g->committed[p] += amt;
        g->acted[p] = 1;
        g->last_amount = g->bet[p];
    } else if (action == PICCO_HE_RAISE) {
        if (g->no_reraise[p]) return 0;
        int32_t max_to = picco_he_max_raise_to(g, p);
        if (raise_to <= g->current_bet || raise_to > max_to) return 0;
        if (raise_to < picco_he_min_raise_to(g) && raise_to != max_to)
            return 0;             /* short raise only all-in */
        int32_t inc = raise_to - g->current_bet;
        int full = inc >= g->min_raise;
        int32_t amt = raise_to - g->bet[p];
        g->stack[p] -= amt;
        g->bet[p] = raise_to;
        g->committed[p] += amt;
        g->current_bet = raise_to;
        if (full) g->min_raise = inc;
        g->acted[p] = 1;
        g->last_amount = raise_to;
        for (int i = 0; i < 4; i++) {
            if (i == p || !he_can_act(g, i)) continue;
            if (full) {
                g->acted[i] = 0;
                g->no_reraise[i] = 0;
            } else if (g->bet[i] < raise_to) {
                if (g->acted[i]) g->no_reraise[i] = 1;
                g->acted[i] = 0;
            }
        }
    } else {
        return 0;
    }
    g->last_actor = (int8_t)p;
    g->last_action = (int8_t)action;
    he_progress(g, p + 1);
    return 1;
}

/* Hand strength 0..1000 for AI (and the UI hint). */
static inline int picco_he_strength(const picco_he_t *g, int p)
{
    int r1 = picco_he_rank14(g->hole[p][0]);
    int r2 = picco_he_rank14(g->hole[p][1]);
    int hi = r1 > r2 ? r1 : r2, lo = r1 > r2 ? r2 : r1;
    if (g->nboard == 0) {
        /* Chen formula x2. */
        int high = hi == 14 ? 20 : hi == 13 ? 16 : hi == 12 ? 14
                   : hi == 11 ? 12 : hi;
        int chen;
        if (r1 == r2) {
            chen = 2 * high;
            if (chen < 10) chen = 10;
        } else {
            chen = high;
            int gap = hi - lo - 1;
            if (gap == 0) { if (hi < 12) chen += 2; }
            else if (gap == 1) chen -= 2;
            else if (gap == 2) chen -= 4;
            else if (gap == 3) chen -= 8;
            else chen -= 10;
        }
        if (picco_bj_suit(g->hole[p][0]) ==
            picco_bj_suit(g->hole[p][1]))
            chen += 4;
        int s = (chen + 10) * 18;
        return s < 0 ? 0 : s > 1000 ? 1000 : s;
    }
    uint8_t cards[7];
    cards[0] = g->hole[p][0]; cards[1] = g->hole[p][1];
    for (int i = 0; i < g->nboard; i++) cards[2 + i] = g->board[i];
    uint32_t score = picco_he_eval(cards, 2 + g->nboard);
    int cat = picco_he_eval_cat(score);
    static const int16_t BASE[9] = {80, 300, 550, 680, 780,
                                    830, 900, 970, 995};
    int s = BASE[cat] + (int)((score >> 16) & 0xF) * 4;
    if (cat == 1) {
        /* Top pair / overpair is worth more; a board pair that
         * everyone shares is worth less. */
        int board_pair = 0, board_hi = 0;
        int bcnt[15] = {0};
        for (int i = 0; i < g->nboard; i++) {
            int r = picco_he_rank14(g->board[i]);
            bcnt[r]++;
            if (r > board_hi) board_hi = r;
            if (bcnt[r] == 2) board_pair = r;
        }
        int pair_rank = (int)((score >> 16) & 0xF);
        if (board_pair && pair_rank == board_pair &&
            r1 != board_pair && r2 != board_pair)
            s -= 120;
        else if (pair_rank >= board_hi)
            s += 70;
    }
    if (g->nboard < 5) {
        /* Draws: flush draw, straight draws. */
        int suit_cnt[4] = {0}, present[15] = {0};
        for (int i = 0; i < 2 + g->nboard; i++) {
            suit_cnt[picco_bj_suit(cards[i])]++;
            present[picco_he_rank14(cards[i])] = 1;
        }
        present[1] = present[14];
        if (cat < 5)
            for (int su = 0; su < 4; su++)
                if (suit_cnt[su] == 4) s += 80;
        if (cat < 4) {
            int open = 0, gut = 0;
            for (int low = 1; low <= 10; low++) {
                int have = 0;
                for (int k = 0; k < 5; k++)
                    if (present[low + k]) have++;
                if (have == 4) {
                    if (!present[low] || !present[low + 4]) open = 1;
                    else gut = 1;
                }
            }
            s += open ? 60 : gut ? 30 : 0;
        }
    }
    return s < 0 ? 0 : s > 1000 ? 1000 : s;
}

/* One AI decision for whoever is to act (seats 1..3).
 * Returns the action taken, or -1 if not an AI turn. */
static inline int picco_he_ai_act(picco_he_t *g)
{
    if (g->state != PICCO_HE_BETTING) return -1;
    int p = g->to_act;
    if (p < 1 || p > 3) return -1;
    static const int16_t LOOSE[4] = {0, -70, 0, 90};
    static const int16_t AGGRO[4] = {0, -60, 0, 80};
    static const int16_t BLUFF[4] = {0, 2, 5, 12};
    int str = picco_he_strength(g, p) + LOOSE[p] / 2 +
              (int)(he_rng(g) % 81) - 40;
    int32_t to_call = picco_he_to_call(g, p);
    int32_t pot = picco_he_pot(g);
    int bluff = (int)(he_rng(g) % 100) < BLUFF[p] && str > 250;
    int action, raise_to = 0;
    /* Short-stack push with a real hand. */
    if (g->street == 0 && g->stack[p] + g->bet[p] <= 120 &&
        picco_he_strength(g, p) >= 620 && !g->no_reraise[p] &&
        picco_he_max_raise_to(g, p) > g->current_bet) {
        action = PICCO_HE_RAISE;
        raise_to = picco_he_max_raise_to(g, p);
    } else if (to_call == 0) {
        if ((str > 600 - AGGRO[p] || bluff) && !g->no_reraise[p] &&
            picco_he_max_raise_to(g, p) > g->current_bet) {
            action = PICCO_HE_RAISE;
            raise_to = picco_he_raise_preset(
                g, p, str > 860 ? 2 : 1);
            if (raise_to <= g->current_bet)
                action = PICCO_HE_CHECK;
        } else {
            action = PICCO_HE_CHECK;
        }
    } else {
        int32_t odds_x1000 = pot + to_call > 0
            ? to_call * 1000 / (pot + to_call) : 500;
        int req = (int)(odds_x1000 * 850 / 1000) - LOOSE[p];
        if (to_call > g->stack[p]) req += 80;   /* calling all-in */
        if ((str > 800 - AGGRO[p] || (bluff && to_call <= pot)) &&
            !g->no_reraise[p] &&
            picco_he_max_raise_to(g, p) > g->current_bet) {
            action = PICCO_HE_RAISE;
            raise_to = picco_he_raise_preset(
                g, p, str > 880 ? 2 : 1);
            if (raise_to <= g->current_bet)
                action = PICCO_HE_CALL;
        } else if (str > req) {
            action = PICCO_HE_CALL;
        } else {
            action = PICCO_HE_FOLD;
        }
    }
    if (picco_he_act(g, p, action, raise_to)) return action;
    /* Fallbacks keep the game moving no matter what. */
    if (to_call == 0 && picco_he_act(g, p, PICCO_HE_CHECK, 0))
        return PICCO_HE_CHECK;
    if (to_call > 0 && picco_he_act(g, p, PICCO_HE_CALL, 0))
        return PICCO_HE_CALL;
    if (picco_he_act(g, p, PICCO_HE_FOLD, 0)) return PICCO_HE_FOLD;
    return -1;
}

/* Save pack/unpack: versioned, checksummed, range-checked.
 * "HE" v1, 213 bytes. */
static inline int picco_he_pack(const picco_he_t *g, uint8_t *buf, int cap)
{
    int need = 4 + 4 * 29 + 11 + 12 + 8 + 5 + 52 + 4 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'H'; buf[o++] = 'E'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    for (int i = 0; i < 4; i++) bj_put32(buf, &o, g->stack[i]);
    for (int i = 0; i < 4; i++) bj_put32(buf, &o, g->bet[i]);
    for (int i = 0; i < 4; i++) bj_put32(buf, &o, g->committed[i]);
    for (int i = 0; i < 4; i++) bj_put32(buf, &o, g->winnings[i]);
    bj_put32(buf, &o, g->current_bet);
    bj_put32(buf, &o, g->min_raise);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->last_pot);
    bj_put32(buf, &o, g->last_amount);
    bj_put32(buf, &o, g->hands);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->losses);
    bj_put32(buf, &o, g->biggest_pot);
    bj_put32(buf, &o, g->showdowns);
    bj_put32(buf, &o, g->refills);
    bj_put32(buf, &o, g->rebuys);
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->street;
    buf[o++] = (uint8_t)g->button;
    buf[o++] = (uint8_t)g->to_act;
    buf[o++] = (uint8_t)g->nboard;
    buf[o++] = (uint8_t)g->pos;
    buf[o++] = (uint8_t)g->last_actor;
    buf[o++] = (uint8_t)g->last_action;
    buf[o++] = (uint8_t)g->showdown;
    buf[o++] = (uint8_t)g->win_cat;
    buf[o++] = (uint8_t)g->winner_mask;
    for (int i = 0; i < 4; i++) buf[o++] = (uint8_t)g->folded[i];
    for (int i = 0; i < 4; i++) buf[o++] = (uint8_t)g->acted[i];
    for (int i = 0; i < 4; i++) buf[o++] = (uint8_t)g->no_reraise[i];
    for (int i = 0; i < 4; i++) {
        buf[o++] = g->hole[i][0];
        buf[o++] = g->hole[i][1];
    }
    for (int i = 0; i < 5; i++) buf[o++] = g->board[i];
    for (int i = 0; i < 52; i++) buf[o++] = g->deck[i];
    bj_put32(buf, &o, (int32_t)g->rng);
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_he_unpack(picco_he_t *g, const uint8_t *buf, int len)
{
    int need = 4 + 4 * 29 + 11 + 12 + 8 + 5 + 52 + 4 + 1;
    if (len != need) return 0;
    if (buf[0] != 'H' || buf[1] != 'E' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++) sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_he_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    for (int i = 0; i < 4; i++) t.stack[i] = bj_get32(buf, &o);
    for (int i = 0; i < 4; i++) t.bet[i] = bj_get32(buf, &o);
    for (int i = 0; i < 4; i++) t.committed[i] = bj_get32(buf, &o);
    for (int i = 0; i < 4; i++) t.winnings[i] = bj_get32(buf, &o);
    t.current_bet = bj_get32(buf, &o);
    t.min_raise = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.last_pot = bj_get32(buf, &o);
    t.last_amount = bj_get32(buf, &o);
    t.hands = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.losses = bj_get32(buf, &o);
    t.biggest_pot = bj_get32(buf, &o);
    t.showdowns = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.rebuys = bj_get32(buf, &o);
    t.state = (int8_t)buf[o++];
    t.street = (int8_t)buf[o++];
    t.button = (int8_t)buf[o++];
    t.to_act = (int8_t)buf[o++];
    t.nboard = (int8_t)buf[o++];
    t.pos = (int8_t)buf[o++];
    t.last_actor = (int8_t)buf[o++];
    t.last_action = (int8_t)buf[o++];
    t.showdown = (int8_t)buf[o++];
    t.win_cat = (int8_t)buf[o++];
    t.winner_mask = (int8_t)buf[o++];
    for (int i = 0; i < 4; i++) t.folded[i] = (int8_t)buf[o++];
    for (int i = 0; i < 4; i++) t.acted[i] = (int8_t)buf[o++];
    for (int i = 0; i < 4; i++) t.no_reraise[i] = (int8_t)buf[o++];
    for (int i = 0; i < 4; i++) {
        t.hole[i][0] = buf[o++];
        t.hole[i][1] = buf[o++];
    }
    for (int i = 0; i < 5; i++) t.board[i] = buf[o++];
    for (int i = 0; i < 52; i++) t.deck[i] = buf[o++];
    t.rng = (uint32_t)bj_get32(buf, &o);
    if (t.bankroll < 0 || t.state < 0 || t.state > 2 ||
        t.street < 0 || t.street > 3 || t.button < 0 || t.button > 3 ||
        t.to_act < -1 || t.to_act > 3 || t.nboard < 0 || t.nboard > 5 ||
        t.pos < 0 || t.pos > 52 || t.current_bet < 0 ||
        t.min_raise < 0)
        return 0;
    for (int i = 0; i < 4; i++)
        if (t.stack[i] < 0 || t.bet[i] < 0 || t.committed[i] < 0 ||
            t.hole[i][0] > 51 || t.hole[i][1] > 51)
            return 0;
    for (int i = 0; i < t.nboard; i++) if (t.board[i] > 51) return 0;
    uint64_t seen = 0;
    for (int i = 0; i < 52; i++) {
        if (t.deck[i] > 51 || (seen & (1ull << t.deck[i]))) return 0;
        seen |= 1ull << t.deck[i];
    }
    *g = t;
    return 1;
}

#endif /* PICCO_CASINO_H */

/* ─── Slots: classic 3-reel, one line ─────────────────────────────
 * Symbols (dash/manga themed, drawn in UI): 0 CHERRY, 1 INK,
 * 2 BOOK, 3 MANGA, 4 STAR, 5 BELL, 6 DASH (jackpot).
 * Weighted virtual stops per reel (of 32): 8/7/6/5/3/2/1.
 * Paytable (x stake, stake included): any pair 1 (push),
 * 3 cherry 5, ink 8, book 12, manga 20, star 50, bell 250,
 * dash 2500 (jackpot). Exact RTP = 93.38% (host test recomputes
 * it from the weights and simulates 200k spins). Bet staged with
 * chips to PICCO_SL_MAX_BET. Spin deducts and locks the result
 * (state SPINNING, so a mid-spin save resumes and settles once);
 * settle credits the payout. Same shared bankroll. */
#define PICCO_SL_BETTING  0
#define PICCO_SL_SPINNING 1
#define PICCO_SL_DONE     2
#define PICCO_SL_MAX_BET  100
#define PICCO_SL_SAVE_MAX 128
#define PICCO_SL_NSYM     7

typedef struct {
    int32_t bankroll;             /* shared across casino games */
    int32_t bet;                  /* staged bet while BETTING */
    int32_t stake;                /* bet in play (deducted) */
    int8_t state;                 /* PICCO_SL_* */
    int8_t auto_spin;
    uint8_t reel[3];              /* final symbols of last spin */
    uint32_t rng;
    int32_t last_net, last_payout, last_bet;
    int32_t spins, wins, jackpots, refills, biggest_win;
    int64_t wagered, returned;    /* lifetime RTP stats */
} picco_sl_t;

static inline int picco_sl_weight(int sym)
{
    static const int8_t W[PICCO_SL_NSYM] = {8, 7, 6, 5, 3, 2, 1};
    return (sym >= 0 && sym < PICCO_SL_NSYM) ? W[sym] : 0;
}

static inline const char *picco_sl_sym_name(int sym)
{
    static const char *const N[PICCO_SL_NSYM] = {
        "CHERRY", "INK", "BOOK", "MANGA", "STAR", "BELL", "DASH"};
    return (sym >= 0 && sym < PICCO_SL_NSYM) ? N[sym] : "?";
}

static inline int32_t picco_sl_mult(int a, int b, int c)
{
    static const int16_t M[PICCO_SL_NSYM] = {5, 8, 12, 20, 50, 250,
                                             2500};
    if (a == b && b == c)
        return (a >= 0 && a < PICCO_SL_NSYM) ? M[a] : 0;
    if (a == b || b == c || a == c) return 1;   /* any pair pushes */
    return 0;
}

/* Two of a jackpot-tier symbol (bell/dash) and a miss: the
 * classic near-miss tease. */
static inline int picco_sl_near_miss(int a, int b, int c)
{
    if (a == b && b == c) return 0;
    int bell = (a == 5) + (b == 5) + (c == 5);
    int dash = (a == 6) + (b == 6) + (c == 6);
    return bell == 2 || dash == 2;
}

static inline uint32_t sl_rng(picco_sl_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void picco_sl_init(picco_sl_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    g->state = PICCO_SL_BETTING;
    g->reel[0] = 6; g->reel[1] = 6; g->reel[2] = 6;  /* attract */
    g->rng = seed ? seed : 0x51075u;
}

static inline int picco_sl_add_chip(picco_sl_t *g, int32_t amt)
{
    if (g->state == PICCO_SL_SPINNING || amt <= 0) return 0;
    if (g->state == PICCO_SL_DONE) {   /* start a fresh bet */
        g->state = PICCO_SL_BETTING;
        g->bet = 0;
    }
    if (g->bet + amt > g->bankroll) return 0;
    if (g->bet + amt > PICCO_SL_MAX_BET) return 0;
    g->bet += amt;
    return 1;
}

static inline void picco_sl_clear_bet(picco_sl_t *g)
{
    if (g->state != PICCO_SL_SPINNING) {
        g->state = PICCO_SL_BETTING;
        g->bet = 0;
    }
}

static inline int picco_sl_set_max_bet(picco_sl_t *g)
{
    if (g->state == PICCO_SL_SPINNING) return 0;
    int32_t amt = g->bankroll < PICCO_SL_MAX_BET ? g->bankroll
                                                 : PICCO_SL_MAX_BET;
    if (amt < PICCO_CASINO_MIN_BET) return 0;
    g->state = PICCO_SL_BETTING;
    g->bet = amt;
    return 1;
}

static inline int picco_sl_can_refill(const picco_sl_t *g)
{
    return g->state != PICCO_SL_SPINNING &&
           g->bankroll + g->bet < PICCO_CASINO_MIN_BET;
}

static inline int picco_sl_refill(picco_sl_t *g)
{
    if (!picco_sl_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    g->bet = 0;
    g->state = PICCO_SL_BETTING;
    g->refills++;
    return 1;
}

static inline uint8_t sl_draw_sym(picco_sl_t *g)
{
    int roll = (int)(sl_rng(g) % 32u);
    for (int s = 0; s < PICCO_SL_NSYM; s++) {
        roll -= picco_sl_weight(s);
        if (roll < 0) return (uint8_t)s;
    }
    return 0;
}

/* Deduct stake, lock the result. UI animates reels stopping,
 * then calls settle (also the resume path after a mid-spin save). */
static inline int picco_sl_spin(picco_sl_t *g)
{
    if (g->state == PICCO_SL_SPINNING) return 0;
    if (g->state == PICCO_SL_DONE) {
        g->state = PICCO_SL_BETTING;
        if (g->bet == 0) g->bet = g->last_bet;
    }
    if (g->bet < PICCO_CASINO_MIN_BET || g->bet > g->bankroll)
        return 0;
    g->bankroll -= g->bet;
    g->stake = g->bet;
    g->last_bet = g->bet;
    g->bet = 0;
    for (int i = 0; i < 3; i++) g->reel[i] = sl_draw_sym(g);
    g->state = PICCO_SL_SPINNING;
    return 1;
}

static inline int picco_sl_again(picco_sl_t *g)
{
    if (g->state != PICCO_SL_DONE) return 0;
    if (g->last_bet < PICCO_CASINO_MIN_BET ||
        g->last_bet > g->bankroll) return 0;
    g->bet = g->last_bet;
    g->state = PICCO_SL_BETTING;
    return picco_sl_spin(g);
}

static inline int picco_sl_settle(picco_sl_t *g)
{
    if (g->state != PICCO_SL_SPINNING) return 0;
    int32_t mult = picco_sl_mult(g->reel[0], g->reel[1], g->reel[2]);
    g->last_payout = g->stake * mult;
    /* Saturate: a lifetime of jackpots must not overflow. */
    g->bankroll = g->bankroll > 2147483647 - g->last_payout
                      ? 2147483647
                      : g->bankroll + g->last_payout;
    g->last_net = g->last_payout - g->stake;
    if (g->last_net > g->biggest_win) g->biggest_win = g->last_net;
    g->spins++;
    g->wagered += g->stake;
    g->returned += g->last_payout;
    if (mult > 1) g->wins++;
    if (g->reel[0] == 6 && g->reel[1] == 6 && g->reel[2] == 6)
        g->jackpots++;
    g->state = PICCO_SL_DONE;
    return 1;
}

/* Save pack/unpack: versioned, checksummed, range-checked.
 * "SL" v1, 78 bytes. */
static inline int picco_sl_pack(const picco_sl_t *g, uint8_t *buf, int cap)
{
    int need = 4 + 4 * 15 + 2 + 3 + 4 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'S'; buf[o++] = 'L'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    bj_put32(buf, &o, g->bet);
    bj_put32(buf, &o, g->stake);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->last_payout);
    bj_put32(buf, &o, g->last_bet);
    bj_put32(buf, &o, g->spins);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->jackpots);
    bj_put32(buf, &o, g->refills);
    bj_put32(buf, &o, g->biggest_win);
    bj_put32(buf, &o, (int32_t)(g->wagered & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->wagered >> 32));
    bj_put32(buf, &o, (int32_t)(g->returned & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->returned >> 32));
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->auto_spin;
    buf[o++] = g->reel[0];
    buf[o++] = g->reel[1];
    buf[o++] = g->reel[2];
    bj_put32(buf, &o, (int32_t)g->rng);
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_sl_unpack(picco_sl_t *g, const uint8_t *buf, int len)
{
    int need = 4 + 4 * 15 + 2 + 3 + 4 + 1;
    if (len != need) return 0;
    if (buf[0] != 'S' || buf[1] != 'L' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++) sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_sl_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    t.bet = bj_get32(buf, &o);
    t.stake = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.last_payout = bj_get32(buf, &o);
    t.last_bet = bj_get32(buf, &o);
    t.spins = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.jackpots = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.biggest_win = bj_get32(buf, &o);
    uint32_t wlo = (uint32_t)bj_get32(buf, &o);
    uint32_t whi = (uint32_t)bj_get32(buf, &o);
    uint32_t rlo = (uint32_t)bj_get32(buf, &o);
    uint32_t rhi = (uint32_t)bj_get32(buf, &o);
    t.wagered = (int64_t)(((uint64_t)whi << 32) | wlo);
    t.returned = (int64_t)(((uint64_t)rhi << 32) | rlo);
    t.state = (int8_t)buf[o++];
    t.auto_spin = (int8_t)buf[o++];
    t.reel[0] = buf[o++];
    t.reel[1] = buf[o++];
    t.reel[2] = buf[o++];
    t.rng = (uint32_t)bj_get32(buf, &o);
    if (t.bankroll < 0 || t.bet < 0 || t.bet > PICCO_SL_MAX_BET ||
        t.stake < 0 || t.stake > PICCO_SL_MAX_BET ||
        t.state < 0 || t.state > 2 || t.wagered < 0 ||
        t.returned < 0 ||
        t.reel[0] >= PICCO_SL_NSYM || t.reel[1] >= PICCO_SL_NSYM ||
        t.reel[2] >= PICCO_SL_NSYM)
        return 0;
    *g = t;
    return 1;
}

/* ─── Roulette: European single-zero ────────────────────────────────
 * Bets: even-money (red/black/even/odd/low/high) pay 1:1, dozens
 * and columns 2:1, straight number 35:1; zero kills every outside
 * bet. Multiple bets merge by type+number (max PICCO_RO_MAX_BETS
 * spots), staged against the shared bankroll and deducted once at
 * spin; the result locks in state SPINNING so a mid-spin save
 * resumes and settles exactly once. Bets stay on the felt after
 * settle for REPEAT; CLEAR/UNDO edit them. Chip selector index is
 * UI denominations 5/10/25/50/100, persisted with the game. */
#define PICCO_RO_BETTING  0
#define PICCO_RO_SPINNING 1
#define PICCO_RO_DONE     2
#define PICCO_RO_MAX_BETS 12
#define PICCO_RO_HIST     12
#define PICCO_RO_SAVE_MAX 320

enum {
    PICCO_RO_RED = 0, PICCO_RO_BLACK, PICCO_RO_EVEN, PICCO_RO_ODD,
    PICCO_RO_LOW, PICCO_RO_HIGH, PICCO_RO_DOZEN1, PICCO_RO_DOZEN2,
    PICCO_RO_DOZEN3, PICCO_RO_COL1, PICCO_RO_COL2, PICCO_RO_COL3,
    PICCO_RO_STRAIGHT
};

typedef struct {
    int8_t type;                  /* PICCO_RO_* bet type */
    int8_t num;                   /* straight number, else 0 */
    int32_t amt;
} picco_ro_bet_t;

typedef struct {
    int32_t bankroll;             /* shared across casino games */
    int8_t state;                 /* PICCO_RO_* */
    int8_t chip_idx;              /* UI chip selector 0..4 */
    int8_t nbets;
    int8_t result;                /* locked pocket 0..36, -1 none */
    picco_ro_bet_t bets[PICCO_RO_MAX_BETS];
    int8_t history[PICCO_RO_HIST]; /* newest first */
    int8_t nhist;
    uint32_t rng;
    int32_t last_net, last_payout, last_stake;
    int32_t spins, wins, refills, biggest_win;
    int64_t wagered, returned;    /* lifetime RTP stats */
} picco_ro_t;

/* European wheel order, clockwise from zero. */
static inline int picco_ro_wheel(int i)
{
    static const int8_t W[37] = {0, 32, 15, 19, 4, 21, 2, 25, 17, 34,
        6, 27, 13, 36, 11, 30, 8, 23, 10, 5, 24, 16, 33, 1, 20, 14,
        31, 9, 22, 18, 29, 7, 28, 12, 35, 3, 26};
    return (i >= 0 && i < 37) ? W[i] : -1;
}

static inline int picco_ro_is_red(int n)
{
    static const int8_t RED[18] = {1, 3, 5, 7, 9, 12, 14, 16, 18,
        19, 21, 23, 25, 27, 30, 32, 34, 36};
    for (int i = 0; i < 18; i++) if (RED[i] == n) return 1;
    return 0;
}

/* Chips returned (stake included) for one bet on pocket `res`. */
static inline int32_t picco_ro_bet_return(int type, int num,
                                          int32_t amt, int res)
{
    if (amt <= 0 || res < 0 || res > 36) return 0;
    switch (type) {
    case PICCO_RO_STRAIGHT:
        return res == num ? amt * 36 : 0;
    case PICCO_RO_RED:   return picco_ro_is_red(res) ? amt * 2 : 0;
    case PICCO_RO_BLACK:
        return res != 0 && !picco_ro_is_red(res) ? amt * 2 : 0;
    case PICCO_RO_EVEN:
        return res != 0 && res % 2 == 0 ? amt * 2 : 0;
    case PICCO_RO_ODD:   return res % 2 == 1 ? amt * 2 : 0;
    case PICCO_RO_LOW:   return res >= 1 && res <= 18 ? amt * 2 : 0;
    case PICCO_RO_HIGH:  return res >= 19 ? amt * 2 : 0;
    case PICCO_RO_DOZEN1: return res >= 1 && res <= 12 ? amt * 3 : 0;
    case PICCO_RO_DOZEN2: return res >= 13 && res <= 24 ? amt * 3 : 0;
    case PICCO_RO_DOZEN3: return res >= 25 ? amt * 3 : 0;
    case PICCO_RO_COL1:
        return res != 0 && res % 3 == 1 ? amt * 3 : 0;
    case PICCO_RO_COL2:
        return res != 0 && res % 3 == 2 ? amt * 3 : 0;
    case PICCO_RO_COL3:
        return res != 0 && res % 3 == 0 ? amt * 3 : 0;
    default:
        return 0;
    }
}

static inline int32_t picco_ro_total(const picco_ro_t *g)
{
    int32_t total = 0;
    for (int i = 0; i < g->nbets; i++) total += g->bets[i].amt;
    return total;
}

static inline int32_t picco_ro_bet_amt(const picco_ro_t *g, int type,
                                       int num)
{
    for (int i = 0; i < g->nbets; i++)
        if (g->bets[i].type == type &&
            (type != PICCO_RO_STRAIGHT || g->bets[i].num == num))
            return g->bets[i].amt;
    return 0;
}

static inline uint32_t ro_rng(picco_ro_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void picco_ro_init(picco_ro_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    g->state = PICCO_RO_BETTING;
    g->chip_idx = 1;              /* 10 */
    g->result = -1;
    g->rng = seed ? seed : 0x20137u;
}

static inline int picco_ro_add_bet(picco_ro_t *g, int type, int num,
                                   int32_t amt)
{
    if (g->state == PICCO_RO_SPINNING || amt <= 0) return 0;
    if (type < PICCO_RO_RED || type > PICCO_RO_STRAIGHT) return 0;
    if (type == PICCO_RO_STRAIGHT && (num < 0 || num > 36)) return 0;
    if (picco_ro_total(g) + amt > g->bankroll) return 0;
    for (int i = 0; i < g->nbets; i++) {
        if (g->bets[i].type == type &&
            (type != PICCO_RO_STRAIGHT || g->bets[i].num == num)) {
            g->bets[i].amt += amt;
            g->state = PICCO_RO_BETTING;
            return 1;
        }
    }
    if (g->nbets >= PICCO_RO_MAX_BETS) return 0;
    g->bets[g->nbets].type = (int8_t)type;
    g->bets[g->nbets].num = (int8_t)(type == PICCO_RO_STRAIGHT
                                         ? num : 0);
    g->bets[g->nbets].amt = amt;
    g->nbets++;
    g->state = PICCO_RO_BETTING;
    return 1;
}

/* Undo removes the most recently placed spot (misclick escape). */
static inline int picco_ro_undo(picco_ro_t *g)
{
    if (g->state == PICCO_RO_SPINNING || g->nbets <= 0) return 0;
    g->nbets--;
    g->state = PICCO_RO_BETTING;
    return 1;
}

static inline void picco_ro_clear(picco_ro_t *g)
{
    if (g->state == PICCO_RO_SPINNING) return;
    g->nbets = 0;
    g->state = PICCO_RO_BETTING;
}

static inline int picco_ro_can_refill(const picco_ro_t *g)
{
    return g->state != PICCO_RO_SPINNING &&
           g->bankroll + picco_ro_total(g) < PICCO_CASINO_MIN_BET;
}

static inline int picco_ro_refill(picco_ro_t *g)
{
    if (!picco_ro_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    g->nbets = 0;
    g->state = PICCO_RO_BETTING;
    g->refills++;
    return 1;
}

/* Deduct the felt total, lock the pocket. From DONE this is the
 * REPEAT spin with the same bets. */
static inline int picco_ro_spin(picco_ro_t *g)
{
    if (g->state == PICCO_RO_SPINNING) return 0;
    int32_t total = picco_ro_total(g);
    if (total < PICCO_CASINO_MIN_BET || total > g->bankroll) return 0;
    g->bankroll -= total;
    g->last_stake = total;
    g->result = (int8_t)(ro_rng(g) % 37u);
    g->state = PICCO_RO_SPINNING;
    return 1;
}

static inline int picco_ro_settle(picco_ro_t *g)
{
    if (g->state != PICCO_RO_SPINNING) return 0;
    int32_t payout = 0;
    for (int i = 0; i < g->nbets; i++)
        payout += picco_ro_bet_return(g->bets[i].type,
                                      g->bets[i].num,
                                      g->bets[i].amt, g->result);
    g->last_payout = payout;
    g->bankroll = g->bankroll > 2147483647 - payout
                      ? 2147483647 : g->bankroll + payout;
    g->last_net = payout - g->last_stake;
    if (g->last_net > g->biggest_win) g->biggest_win = g->last_net;
    g->spins++;
    g->wagered += g->last_stake;
    g->returned += payout;
    if (g->last_net > 0) g->wins++;
    for (int i = PICCO_RO_HIST - 1; i > 0; i--)
        g->history[i] = g->history[i - 1];
    g->history[0] = g->result;
    if (g->nhist < PICCO_RO_HIST) g->nhist++;
    g->state = PICCO_RO_DONE;     /* bets stay for REPEAT */
    return 1;
}

/* Save pack/unpack: versioned, checksummed, range-checked.
 * "RO" v1: header + 13 i32 + bets(12 x 6) + history + tail. */
static inline int picco_ro_pack(const picco_ro_t *g, uint8_t *buf,
                                int cap)
{
    int need = 4 + 4 * 13 + PICCO_RO_MAX_BETS * 6 + PICCO_RO_HIST +
               4 + 4 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'R'; buf[o++] = 'O'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->last_payout);
    bj_put32(buf, &o, g->last_stake);
    bj_put32(buf, &o, g->spins);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->refills);
    bj_put32(buf, &o, g->biggest_win);
    bj_put32(buf, &o, (int32_t)(g->wagered & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->wagered >> 32));
    bj_put32(buf, &o, (int32_t)(g->returned & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->returned >> 32));
    bj_put32(buf, &o, (int32_t)g->rng);
    for (int i = 0; i < PICCO_RO_MAX_BETS; i++) {
        buf[o++] = (uint8_t)g->bets[i].type;
        buf[o++] = (uint8_t)g->bets[i].num;
        bj_put32(buf, &o, g->bets[i].amt);
    }
    for (int i = 0; i < PICCO_RO_HIST; i++)
        buf[o++] = (uint8_t)g->history[i];
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->chip_idx;
    buf[o++] = (uint8_t)g->nbets;
    buf[o++] = (uint8_t)g->result;
    buf[o++] = (uint8_t)g->nhist;
    buf[o++] = 0; buf[o++] = 0; buf[o++] = 0;
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_ro_unpack(picco_ro_t *g, const uint8_t *buf,
                                  int len)
{
    int need = 4 + 4 * 13 + PICCO_RO_MAX_BETS * 6 + PICCO_RO_HIST +
               4 + 4 + 1;
    if (len != need) return 0;
    if (buf[0] != 'R' || buf[1] != 'O' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++) sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_ro_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.last_payout = bj_get32(buf, &o);
    t.last_stake = bj_get32(buf, &o);
    t.spins = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.biggest_win = bj_get32(buf, &o);
    uint32_t wlo = (uint32_t)bj_get32(buf, &o);
    uint32_t whi = (uint32_t)bj_get32(buf, &o);
    uint32_t rlo = (uint32_t)bj_get32(buf, &o);
    uint32_t rhi = (uint32_t)bj_get32(buf, &o);
    t.wagered = (int64_t)(((uint64_t)whi << 32) | wlo);
    t.returned = (int64_t)(((uint64_t)rhi << 32) | rlo);
    t.rng = (uint32_t)bj_get32(buf, &o);
    for (int i = 0; i < PICCO_RO_MAX_BETS; i++) {
        t.bets[i].type = (int8_t)buf[o++];
        t.bets[i].num = (int8_t)buf[o++];
        t.bets[i].amt = bj_get32(buf, &o);
    }
    for (int i = 0; i < PICCO_RO_HIST; i++)
        t.history[i] = (int8_t)buf[o++];
    t.state = (int8_t)buf[o++];
    t.chip_idx = (int8_t)buf[o++];
    t.nbets = (int8_t)buf[o++];
    t.result = (int8_t)buf[o++];
    t.nhist = (int8_t)buf[o++];
    if (t.bankroll < 0 || t.state < 0 || t.state > 2 ||
        t.chip_idx < 0 || t.chip_idx > 4 ||
        t.nbets < 0 || t.nbets > PICCO_RO_MAX_BETS ||
        t.nhist < 0 || t.nhist > PICCO_RO_HIST ||
        t.result < -1 || t.result > 36 ||
        t.wagered < 0 || t.returned < 0)
        return 0;
    if (t.state == PICCO_RO_SPINNING && t.result < 0) return 0;
    for (int i = 0; i < t.nbets; i++) {
        if (t.bets[i].type < PICCO_RO_RED ||
            t.bets[i].type > PICCO_RO_STRAIGHT ||
            t.bets[i].amt <= 0 || t.bets[i].amt > 100000)
            return 0;
        if (t.bets[i].type == PICCO_RO_STRAIGHT &&
            (t.bets[i].num < 0 || t.bets[i].num > 36))
            return 0;
    }
    for (int i = 0; i < t.nhist; i++)
        if (t.history[i] < 0 || t.history[i] > 36) return 0;
    *g = t;
    return 1;
}

/* ─── Baccarat: Player vs Banker (dash deals) ──────────────────────
 * Standard punto banco tableau, 8-deck shoe (reshuffled with a
 * deck to spare), natural 8/9 stops drawing. Player pays 1:1,
 * Banker 1:1 minus 5% commission, Tie 8:1; Player/Banker bets
 * push on a tie. Commission is exact: dues accumulate in
 * twentieths of a chip (5% of a bet = bet/20 chips) and whole
 * chips are charged as they accrue, the remainder carried in
 * commission_carry -- a 10-chip Banker win owes half a chip,
 * charged on the next Banker win. Bets stage against the shared
 * bankroll, deducted once at deal, stay on the felt for AGAIN.
 * The hand is fully dealt into state DEALING so a mid-reveal save
 * resumes and settles exactly once. The shoe regenerates from
 * shoe_seed on unpack, so the save stays small. */
#define PICCO_BA_BETTING 0
#define PICCO_BA_DEALING 1
#define PICCO_BA_DONE    2
#define PICCO_BA_HIST    36       /* bead-plate road, newest first */
#define PICCO_BA_SAVE_MAX 320
#define PICCO_BA_SHOE    416      /* 8 decks */

enum { PICCO_BA_PLAYER = 0, PICCO_BA_BANKER = 1, PICCO_BA_TIE = 2 };

typedef struct {
    int32_t bankroll;             /* shared across casino games */
    int8_t state;                 /* PICCO_BA_* */
    int8_t chip_idx;              /* UI chip selector 0..4 */
    int32_t bets[3];              /* staged: player/banker/tie */
    int8_t last_side;             /* undo: last chip placed */
    int32_t last_amt;
    uint8_t player[3], banker[3];
    int8_t pn, bn;
    int8_t outcome;               /* PICCO_BA_* once dealt, else -1 */
    int8_t commission_carry;      /* twentieths of a chip owed 0..19 */
    uint8_t deck[PICCO_BA_SHOE];
    int16_t pos;                  /* next card to draw */
    uint32_t shoe_seed;           /* regenerates deck[] exactly */
    uint32_t rng;
    int8_t history[PICCO_BA_HIST];/* outcomes, newest first */
    int8_t nhist;
    int32_t last_net, last_payout, last_stake, last_commission;
    int32_t hands, wins, refills, biggest_win;
    int32_t player_wins, banker_wins, ties;
    int64_t wagered, returned;    /* lifetime RTP stats */
} picco_ba_t;

static inline int picco_ba_card_value(int card)
{
    int r = card % 13 + 1;        /* A=1 .. K=13 */
    return r >= 10 ? 0 : r;
}

static inline int picco_ba_value(const uint8_t *h, int n)
{
    int total = 0;
    for (int i = 0; i < n; i++) total += picco_ba_card_value(h[i]);
    return total % 10;
}

static inline int picco_ba_player_draws(int total)
{
    return total <= 5;            /* stand 6-7; 8/9 natural earlier */
}

/* Banker tableau. player_drew=0: Player stood, draw 0-5.
 * player_drew=1: p_third is Player's third-card value 0-9. */
static inline int picco_ba_banker_draws(int total, int player_drew,
                                        int p_third)
{
    if (!player_drew) return total <= 5;
    switch (total) {
    case 0: case 1: case 2: return 1;
    case 3: return p_third != 8;
    case 4: return p_third >= 2 && p_third <= 7;
    case 5: return p_third >= 4 && p_third <= 7;
    case 6: return p_third == 6 || p_third == 7;
    default: return 0;            /* 7 stands */
    }
}

static inline int picco_ba_outcome(int pv, int bv)
{
    return pv > bv ? PICCO_BA_PLAYER
                   : bv > pv ? PICCO_BA_BANKER : PICCO_BA_TIE;
}

/* Chips returned (stake included) for one bet. Banker wins charge
 * 5% commission through *carry (twentieths); other results leave
 * the carry untouched. */
static inline int32_t picco_ba_bet_return(int side, int32_t amt,
                                          int outcome, int *carry)
{
    if (amt <= 0) return 0;
    if (outcome == PICCO_BA_TIE)
        return side == PICCO_BA_TIE ? amt * 9 : amt;  /* push */
    if (side != outcome) return 0;
    if (side == PICCO_BA_PLAYER) return amt * 2;
    /* Banker win: commission due grows by amt twentieths. */
    int due = (carry ? *carry : 0) + (int)amt;
    int32_t charged = due / 20;
    if (carry) *carry = due % 20;
    return amt * 2 - charged;
}

static inline int32_t picco_ba_total(const picco_ba_t *g)
{
    return g->bets[0] + g->bets[1] + g->bets[2];
}

static inline uint32_t ba_rng(picco_ba_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

/* Deterministic shoe from seed alone, so unpack can rebuild it. */
static inline void ba_build_shoe(picco_ba_t *g)
{
    for (int i = 0; i < PICCO_BA_SHOE; i++)
        g->deck[i] = (uint8_t)(i % 52);
    uint32_t x = g->shoe_seed ? g->shoe_seed : 0xBACCAu;
    for (int i = PICCO_BA_SHOE - 1; i > 0; i--) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        int j = (int)(x % (uint32_t)(i + 1));
        uint8_t t = g->deck[i]; g->deck[i] = g->deck[j];
        g->deck[j] = t;
    }
    g->pos = 0;
}

static inline void picco_ba_init(picco_ba_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    g->state = PICCO_BA_BETTING;
    g->chip_idx = 1;              /* 10 */
    g->outcome = -1;
    g->last_side = -1;
    g->rng = seed ? seed : 0xBACCAu;
    g->shoe_seed = ba_rng(g);
    ba_build_shoe(g);
}

static inline int picco_ba_add_bet(picco_ba_t *g, int side,
                                   int32_t amt)
{
    if (g->state == PICCO_BA_DEALING || amt <= 0) return 0;
    if (side < 0 || side > 2) return 0;
    if (picco_ba_total(g) + amt > g->bankroll) return 0;
    g->bets[side] += amt;
    g->last_side = (int8_t)side;
    g->last_amt = amt;
    g->state = PICCO_BA_BETTING;
    return 1;
}

/* Undo removes the last chip placed (misclick escape). */
static inline int picco_ba_undo(picco_ba_t *g)
{
    if (g->state == PICCO_BA_DEALING || g->last_side < 0 ||
        g->last_amt <= 0)
        return 0;
    if (g->bets[g->last_side] < g->last_amt) return 0;
    g->bets[g->last_side] -= g->last_amt;
    g->last_side = -1;
    g->last_amt = 0;
    g->state = PICCO_BA_BETTING;
    return 1;
}

static inline void picco_ba_clear(picco_ba_t *g)
{
    if (g->state == PICCO_BA_DEALING) return;
    g->bets[0] = g->bets[1] = g->bets[2] = 0;
    g->last_side = -1;
    g->last_amt = 0;
    g->state = PICCO_BA_BETTING;
}

static inline int picco_ba_can_refill(const picco_ba_t *g)
{
    return g->state != PICCO_BA_DEALING &&
           g->bankroll + picco_ba_total(g) < PICCO_CASINO_MIN_BET;
}

static inline int picco_ba_refill(picco_ba_t *g)
{
    if (!picco_ba_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    g->bets[0] = g->bets[1] = g->bets[2] = 0;
    g->last_side = -1;
    g->last_amt = 0;
    g->state = PICCO_BA_BETTING;
    g->refills++;
    return 1;
}

/* Deduct the felt total and deal the whole hand by the tableau.
 * From DONE this is AGAIN with the same bets. */
static inline int picco_ba_deal(picco_ba_t *g)
{
    if (g->state == PICCO_BA_DEALING) return 0;
    int32_t total = picco_ba_total(g);
    if (total < PICCO_CASINO_MIN_BET || total > g->bankroll) return 0;
    if (g->pos > PICCO_BA_SHOE - 52) {   /* cut card: fresh shoe */
        g->shoe_seed = ba_rng(g);
        ba_build_shoe(g);
    }
    g->bankroll -= total;
    g->last_stake = total;
    g->player[0] = g->deck[g->pos++];
    g->banker[0] = g->deck[g->pos++];
    g->player[1] = g->deck[g->pos++];
    g->banker[1] = g->deck[g->pos++];
    g->pn = 2; g->bn = 2;
    int pv = picco_ba_value(g->player, 2);
    int bv = picco_ba_value(g->banker, 2);
    if (pv < 8 && bv < 8) {              /* no natural */
        int p_drew = 0, p_third = -1;
        if (picco_ba_player_draws(pv)) {
            g->player[2] = g->deck[g->pos++];
            g->pn = 3;
            p_drew = 1;
            p_third = picco_ba_card_value(g->player[2]);
            pv = picco_ba_value(g->player, 3);
        }
        if (picco_ba_banker_draws(bv, p_drew, p_third)) {
            g->banker[2] = g->deck[g->pos++];
            g->bn = 3;
            bv = picco_ba_value(g->banker, 3);
        }
    }
    g->outcome = (int8_t)picco_ba_outcome(pv, bv);
    g->state = PICCO_BA_DEALING;
    return 1;
}

static inline int picco_ba_settle(picco_ba_t *g)
{
    if (g->state != PICCO_BA_DEALING) return 0;
    int carry = g->commission_carry;
    int32_t payout = 0;
    for (int side = 0; side < 3; side++)
        payout += picco_ba_bet_return(side, g->bets[side],
                                      g->outcome, &carry);
    /* Commission actually charged this hand (for the message). */
    g->last_commission = g->outcome == PICCO_BA_BANKER &&
                                 g->bets[PICCO_BA_BANKER] > 0
        ? (g->commission_carry + (int)g->bets[PICCO_BA_BANKER]) / 20
        : 0;
    g->commission_carry = (int8_t)carry;
    g->last_payout = payout;
    g->bankroll = g->bankroll > 2147483647 - payout
                      ? 2147483647 : g->bankroll + payout;
    g->last_net = payout - g->last_stake;
    if (g->last_net > g->biggest_win) g->biggest_win = g->last_net;
    g->hands++;
    g->wagered += g->last_stake;
    g->returned += payout;
    if (g->last_net > 0) g->wins++;
    if (g->outcome == PICCO_BA_PLAYER) g->player_wins++;
    else if (g->outcome == PICCO_BA_BANKER) g->banker_wins++;
    else g->ties++;
    for (int i = PICCO_BA_HIST - 1; i > 0; i--)
        g->history[i] = g->history[i - 1];
    g->history[0] = g->outcome;
    if (g->nhist < PICCO_BA_HIST) g->nhist++;
    g->state = PICCO_BA_DONE;     /* bets stay for AGAIN */
    return 1;
}

/* Save pack/unpack: versioned, checksummed, range-checked.
 * "BA" v1: header + 16 i32 + bets/cards/history + tail. The shoe
 * rebuilds from shoe_seed; pos says where dealing resumes. */
static inline int picco_ba_pack(const picco_ba_t *g, uint8_t *buf,
                                int cap)
{
    int need = 4 + 4 * 22 + 6 + PICCO_BA_HIST + 12 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'B'; buf[o++] = 'A'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    bj_put32(buf, &o, g->bets[0]);
    bj_put32(buf, &o, g->bets[1]);
    bj_put32(buf, &o, g->bets[2]);
    bj_put32(buf, &o, g->last_amt);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->last_payout);
    bj_put32(buf, &o, g->last_stake);
    bj_put32(buf, &o, g->last_commission);
    bj_put32(buf, &o, g->hands);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->refills);
    bj_put32(buf, &o, g->biggest_win);
    bj_put32(buf, &o, g->player_wins);
    bj_put32(buf, &o, g->banker_wins);
    bj_put32(buf, &o, g->ties);
    for (int i = 0; i < 3; i++) buf[o++] = g->player[i];
    for (int i = 0; i < 3; i++) buf[o++] = g->banker[i];
    for (int i = 0; i < PICCO_BA_HIST; i++)
        buf[o++] = (uint8_t)g->history[i];
    bj_put32(buf, &o, (int32_t)g->shoe_seed);
    bj_put32(buf, &o, (int32_t)g->rng);
    bj_put32(buf, &o, (int32_t)(g->wagered & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->wagered >> 32));
    bj_put32(buf, &o, (int32_t)(g->returned & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->returned >> 32));
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->chip_idx;
    buf[o++] = (uint8_t)g->pn;
    buf[o++] = (uint8_t)g->bn;
    buf[o++] = (uint8_t)g->outcome;
    buf[o++] = (uint8_t)g->commission_carry;
    buf[o++] = (uint8_t)g->nhist;
    buf[o++] = (uint8_t)g->last_side;
    buf[o++] = (uint8_t)(g->pos & 0xFF);
    buf[o++] = (uint8_t)((g->pos >> 8) & 0xFF);
    buf[o++] = 0; buf[o++] = 0;
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_ba_unpack(picco_ba_t *g, const uint8_t *buf,
                                  int len)
{
    int need = 4 + 4 * 22 + 6 + PICCO_BA_HIST + 12 + 1;
    if (len != need) return 0;
    if (buf[0] != 'B' || buf[1] != 'A' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++) sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_ba_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    t.bets[0] = bj_get32(buf, &o);
    t.bets[1] = bj_get32(buf, &o);
    t.bets[2] = bj_get32(buf, &o);
    t.last_amt = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.last_payout = bj_get32(buf, &o);
    t.last_stake = bj_get32(buf, &o);
    t.last_commission = bj_get32(buf, &o);
    t.hands = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.biggest_win = bj_get32(buf, &o);
    t.player_wins = bj_get32(buf, &o);
    t.banker_wins = bj_get32(buf, &o);
    t.ties = bj_get32(buf, &o);
    for (int i = 0; i < 3; i++) t.player[i] = buf[o++];
    for (int i = 0; i < 3; i++) t.banker[i] = buf[o++];
    for (int i = 0; i < PICCO_BA_HIST; i++)
        t.history[i] = (int8_t)buf[o++];
    t.shoe_seed = (uint32_t)bj_get32(buf, &o);
    t.rng = (uint32_t)bj_get32(buf, &o);
    uint32_t wlo = (uint32_t)bj_get32(buf, &o);
    uint32_t whi = (uint32_t)bj_get32(buf, &o);
    uint32_t rlo = (uint32_t)bj_get32(buf, &o);
    uint32_t rhi = (uint32_t)bj_get32(buf, &o);
    t.wagered = (int64_t)(((uint64_t)whi << 32) | wlo);
    t.returned = (int64_t)(((uint64_t)rhi << 32) | rlo);
    t.state = (int8_t)buf[o++];
    t.chip_idx = (int8_t)buf[o++];
    t.pn = (int8_t)buf[o++];
    t.bn = (int8_t)buf[o++];
    t.outcome = (int8_t)buf[o++];
    t.commission_carry = (int8_t)buf[o++];
    t.nhist = (int8_t)buf[o++];
    t.last_side = (int8_t)buf[o++];
    t.pos = (int16_t)(buf[o] | (buf[o + 1] << 8));
    o += 4;
    if (t.bankroll < 0 || t.state < 0 || t.state > 2 ||
        t.chip_idx < 0 || t.chip_idx > 4 ||
        t.pn < 0 || t.pn > 3 || t.bn < 0 || t.bn > 3 ||
        t.outcome < -1 || t.outcome > 2 ||
        t.commission_carry < 0 || t.commission_carry > 19 ||
        t.nhist < 0 || t.nhist > PICCO_BA_HIST ||
        t.last_side < -1 || t.last_side > 2 ||
        t.pos < 0 || t.pos > PICCO_BA_SHOE ||
        t.wagered < 0 || t.returned < 0)
        return 0;
    if (t.state == PICCO_BA_DEALING &&
        (t.outcome < 0 || t.pn < 2 || t.bn < 2))
        return 0;
    for (int i = 0; i < 3; i++)
        if (t.bets[i] < 0 || t.bets[i] > 100000) return 0;
    for (int i = 0; i < t.pn; i++)
        if (t.player[i] > 51) return 0;
    for (int i = 0; i < t.bn; i++)
        if (t.banker[i] > 51) return 0;
    for (int i = 0; i < t.nhist; i++)
        if (t.history[i] < 0 || t.history[i] > 2) return 0;
    ba_build_shoe(&t);            /* exact shoe from seed */
    t.pos = (int16_t)(buf[len - 5] | (buf[len - 4] << 8));
    if (t.pos < 0 || t.pos > PICCO_BA_SHOE) return 0;
    *g = t;
    return 1;
}

/* ─── Craps: pass / don't / odds / field / place 6-8 ─────────────
 * Standard table, paper chips, bets deducted when placed and
 * live across rolls (mid-point save resumes exactly). Pass and
 * Don't Pass (bar 12 push) on the come-out only; pass is a
 * contract bet once the point is set, don't/odds/lay/field/
 * place can come down. Odds behind pass pay true odds, capped
 * 3-4-5x by point; lay odds behind don't pay the inverse.
 * Field pays 2:1 on 2, 3:1 on 12, 1:1 on 3/4/9/10/11. Place
 * 6/8 pay 7:6, stay up after a win, and are OFF on the
 * come-out. Fractional profits (3:2, 7:6, lay inverses) are
 * exact via a sixtieths-of-a-chip carry, like baccarat's
 * commission carry. The roll is drawn into state ROLLING and
 * saved before the dice animation, so sleep/exit mid-roll
 * settles exactly once. No come bets / hardways (clean scope). */
#define PICCO_CR_BETTING 0
#define PICCO_CR_ROLLING 1
#define PICCO_CR_HIST    24       /* roll totals, newest first */
#define PICCO_CR_SAVE_MAX 192

enum { PICCO_CR_PASS = 0, PICCO_CR_DONT = 1, PICCO_CR_ODDS = 2,
       PICCO_CR_LAY = 3, PICCO_CR_FIELD = 4, PICCO_CR_PLACE6 = 5,
       PICCO_CR_PLACE8 = 6 };

typedef struct {
    int32_t bankroll;             /* shared, uncommitted chips */
    int8_t state;                 /* PICCO_CR_* */
    int8_t chip_idx;              /* UI chip selector 0..4 */
    int8_t point;                 /* 0 = come-out, else 4/5/6/8/9/10 */
    uint8_t dice[2];              /* drawn roll while ROLLING */
    int32_t pass, dont, odds, lay, field, place6, place8;
    int8_t last_kind;             /* undo: last chip placed */
    int32_t last_amt;
    int8_t profit_carry;          /* sixtieths of a chip owed 0..59 */
    int8_t history[PICCO_CR_HIST];/* totals, newest first */
    int8_t nhist;
    int8_t last_total;
    uint32_t rng;
    int32_t last_net;
    int32_t rolls, wins, refills, biggest_win;
    int32_t points_made, seven_outs, naturals, craps;
    int64_t wagered, returned;    /* lifetime RTP stats */
} picco_cr_t;

static inline int picco_cr_is_point(int t)
{
    return t == 4 || t == 5 || t == 6 || t == 8 || t == 9 ||
           t == 10;
}

static inline int picco_cr_max_odds_mult(int point)
{
    if (point == 4 || point == 10) return 3;
    if (point == 5 || point == 9) return 4;
    if (point == 6 || point == 8) return 5;
    return 0;
}

/* True odds profit ratio behind pass for a point. */
static inline void picco_cr_true_odds(int point, int *num, int *den)
{
    if (point == 4 || point == 10) { *num = 2; *den = 1; }
    else if (point == 5 || point == 9) { *num = 3; *den = 2; }
    else { *num = 6; *den = 5; }          /* 6 / 8 */
}

/* Field profit multiple for a total, -1 = loses. */
static inline int picco_cr_field_mult(int t)
{
    if (t == 2) return 2;
    if (t == 12) return 3;
    if (t == 3 || t == 4 || t == 9 || t == 10 || t == 11)
        return 1;
    return -1;
}

static inline int32_t picco_cr_total(const picco_cr_t *g)
{
    return g->pass + g->dont + g->odds + g->lay + g->field +
           g->place6 + g->place8;
}

static inline uint32_t cr_rng(picco_cr_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void picco_cr_init(picco_cr_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    g->state = PICCO_CR_BETTING;
    g->chip_idx = 1;              /* 10 */
    g->last_kind = -1;
    g->rng = seed ? seed : 0xC9A95u;
}

static inline int32_t *cr_bet_ptr(picco_cr_t *g, int kind)
{
    switch (kind) {
    case PICCO_CR_PASS:   return &g->pass;
    case PICCO_CR_DONT:   return &g->dont;
    case PICCO_CR_ODDS:   return &g->odds;
    case PICCO_CR_LAY:    return &g->lay;
    case PICCO_CR_FIELD:  return &g->field;
    case PICCO_CR_PLACE6: return &g->place6;
    case PICCO_CR_PLACE8: return &g->place8;
    default:              return NULL;
    }
}

static inline int picco_cr_add_bet(picco_cr_t *g, int kind,
                                   int32_t amt)
{
    if (g->state == PICCO_CR_ROLLING || amt <= 0) return 0;
    int32_t *bet = cr_bet_ptr(g, kind);
    if (!bet || amt > g->bankroll) return 0;
    if (kind == PICCO_CR_PASS || kind == PICCO_CR_DONT) {
        if (g->point != 0) return 0;      /* come-out only */
    } else if (kind == PICCO_CR_ODDS) {
        if (g->point == 0 || g->pass <= 0) return 0;
        if (g->odds + amt >
            picco_cr_max_odds_mult(g->point) * g->pass) return 0;
    } else if (kind == PICCO_CR_LAY) {
        if (g->point == 0 || g->dont <= 0) return 0;
        if (g->lay + amt >
            picco_cr_max_odds_mult(g->point) * g->dont) return 0;
    }
    g->bankroll -= amt;
    *bet += amt;
    g->wagered += amt;
    g->last_kind = (int8_t)kind;
    g->last_amt = amt;
    return 1;
}

/* Undo removes the last chip placed (misclick escape), except a
 * contract pass bet after the point is set. */
static inline int picco_cr_undo(picco_cr_t *g)
{
    if (g->state == PICCO_CR_ROLLING || g->last_kind < 0 ||
        g->last_amt <= 0)
        return 0;
    if (g->last_kind == PICCO_CR_PASS && g->point != 0) return 0;
    int32_t *bet = cr_bet_ptr(g, g->last_kind);
    if (!bet || *bet < g->last_amt) return 0;
    *bet -= g->last_amt;
    g->bankroll += g->last_amt;
    g->wagered -= g->last_amt;
    g->last_kind = -1;
    g->last_amt = 0;
    return 1;
}

/* Take down everything removable; pass stays once point is set. */
static inline void picco_cr_clear(picco_cr_t *g)
{
    if (g->state == PICCO_CR_ROLLING) return;
    for (int k = 0; k <= PICCO_CR_PLACE8; k++) {
        if (k == PICCO_CR_PASS && g->point != 0) continue;
        int32_t *bet = cr_bet_ptr(g, k);
        g->bankroll += *bet;
        g->wagered -= *bet;
        *bet = 0;
    }
    g->last_kind = -1;
    g->last_amt = 0;
}

static inline int picco_cr_can_refill(const picco_cr_t *g)
{
    return g->state != PICCO_CR_ROLLING &&
           picco_cr_total(g) == 0 &&
           g->bankroll < PICCO_CASINO_MIN_BET;
}

static inline int picco_cr_refill(picco_cr_t *g)
{
    if (!picco_cr_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    g->refills++;
    return 1;
}

/* Draw the dice into ROLLING; settle after the animation. */
static inline int picco_cr_roll(picco_cr_t *g)
{
    if (g->state == PICCO_CR_ROLLING) return 0;
    if (picco_cr_total(g) <= 0) return 0;
    g->dice[0] = (uint8_t)((cr_rng(g) >> 16) % 6 + 1);
    g->dice[1] = (uint8_t)((cr_rng(g) >> 16) % 6 + 1);
    g->state = PICCO_CR_ROLLING;
    return 1;
}

static inline void cr_credit(picco_cr_t *g, int64_t amt)
{
    if (amt <= 0) return;
    g->returned += amt;
    g->bankroll = g->bankroll > 2147483647 - amt
                      ? 2147483647 : g->bankroll + (int32_t)amt;
}

/* Credit a fractional profit amt*num/den exactly: the remainder
 * carries in sixtieths (den 1/2/3/5/6 all divide 60). */
static inline void cr_credit_profit(picco_cr_t *g, int32_t amt,
                                    int num, int den)
{
    if (amt <= 0) return;
    int64_t due = g->profit_carry +
                  (int64_t)amt * num * 60 / den;
    g->profit_carry = (int8_t)(due % 60);
    cr_credit(g, due / 60);
}

static inline int picco_cr_settle(picco_cr_t *g)
{
    if (g->state != PICCO_CR_ROLLING) return 0;
    int t = g->dice[0] + g->dice[1];
    int64_t before = (int64_t)g->bankroll + picco_cr_total(g);
    int point = g->point;

    /* Field: one roll, always resolves. */
    if (g->field > 0) {
        int m = picco_cr_field_mult(t);
        if (m >= 0) cr_credit(g, (int64_t)g->field * (m + 1));
        g->field = 0;
    }
    /* Place 6/8: working only with a point on. */
    if (point != 0) {
        if (t == 7) {
            g->place6 = 0;
            g->place8 = 0;
        } else {
            if (t == 6 && g->place6 > 0)
                cr_credit_profit(g, g->place6, 7, 6);
            if (t == 8 && g->place8 > 0)
                cr_credit_profit(g, g->place8, 7, 6);
        }
    }
    if (point == 0) {                     /* come-out */
        if (t == 7 || t == 11) {
            if (g->pass > 0) cr_credit(g, (int64_t)g->pass * 2);
            g->pass = 0; g->dont = 0;
            g->naturals++;
        } else if (t == 2 || t == 3 || t == 12) {
            if (t == 12) {
                if (g->dont > 0) cr_credit(g, g->dont); /* push */
            } else if (g->dont > 0) {
                cr_credit(g, (int64_t)g->dont * 2);
            }
            g->pass = 0; g->dont = 0;
            g->craps++;
        } else {
            g->point = (int8_t)t;
        }
    } else if (t == point) {              /* point made */
        int n, d;
        picco_cr_true_odds(point, &n, &d);
        if (g->pass > 0) cr_credit(g, (int64_t)g->pass * 2);
        if (g->odds > 0) {
            cr_credit(g, g->odds);
            cr_credit_profit(g, g->odds, n, d);
        }
        g->pass = 0; g->dont = 0; g->odds = 0; g->lay = 0;
        g->point = 0;
        g->points_made++;
    } else if (t == 7) {                  /* seven-out */
        int n, d;
        picco_cr_true_odds(point, &n, &d);
        if (g->dont > 0) cr_credit(g, (int64_t)g->dont * 2);
        if (g->lay > 0) {
            cr_credit(g, g->lay);
            cr_credit_profit(g, g->lay, d, n);  /* inverse */
        }
        g->pass = 0; g->dont = 0; g->odds = 0; g->lay = 0;
        g->point = 0;
        g->seven_outs++;
    }
    g->last_total = (int8_t)t;
    g->last_net = (int32_t)((int64_t)g->bankroll +
                            picco_cr_total(g) - before);
    if (g->last_net > g->biggest_win) g->biggest_win = g->last_net;
    if (g->last_net > 0) g->wins++;
    g->rolls++;
    for (int i = PICCO_CR_HIST - 1; i > 0; i--)
        g->history[i] = g->history[i - 1];
    g->history[0] = (int8_t)t;
    if (g->nhist < PICCO_CR_HIST) g->nhist++;
    g->last_kind = -1;
    g->last_amt = 0;
    g->state = PICCO_CR_BETTING;
    return 1;
}

/* Save pack/unpack: versioned, checksummed, range-checked.
 * "CR" v1: header + 23 i32 + dice/history + tail. */
static inline int picco_cr_pack(const picco_cr_t *g, uint8_t *buf,
                                int cap)
{
    int need = 4 + 4 * 23 + 2 + PICCO_CR_HIST + 8 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'C'; buf[o++] = 'R'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    bj_put32(buf, &o, g->pass);
    bj_put32(buf, &o, g->dont);
    bj_put32(buf, &o, g->odds);
    bj_put32(buf, &o, g->lay);
    bj_put32(buf, &o, g->field);
    bj_put32(buf, &o, g->place6);
    bj_put32(buf, &o, g->place8);
    bj_put32(buf, &o, g->last_amt);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->rolls);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->refills);
    bj_put32(buf, &o, g->biggest_win);
    bj_put32(buf, &o, g->points_made);
    bj_put32(buf, &o, g->seven_outs);
    bj_put32(buf, &o, g->naturals);
    bj_put32(buf, &o, g->craps);
    bj_put32(buf, &o, (int32_t)g->rng);
    bj_put32(buf, &o, (int32_t)(g->wagered & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->wagered >> 32));
    bj_put32(buf, &o, (int32_t)(g->returned & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->returned >> 32));
    buf[o++] = g->dice[0];
    buf[o++] = g->dice[1];
    for (int i = 0; i < PICCO_CR_HIST; i++)
        buf[o++] = (uint8_t)g->history[i];
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->chip_idx;
    buf[o++] = (uint8_t)g->point;
    buf[o++] = (uint8_t)g->profit_carry;
    buf[o++] = (uint8_t)g->nhist;
    buf[o++] = (uint8_t)g->last_kind;
    buf[o++] = (uint8_t)g->last_total;
    buf[o++] = 0;
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_cr_unpack(picco_cr_t *g, const uint8_t *buf,
                                  int len)
{
    int need = 4 + 4 * 23 + 2 + PICCO_CR_HIST + 8 + 1;
    if (len != need) return 0;
    if (buf[0] != 'C' || buf[1] != 'R' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++) sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_cr_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    t.pass = bj_get32(buf, &o);
    t.dont = bj_get32(buf, &o);
    t.odds = bj_get32(buf, &o);
    t.lay = bj_get32(buf, &o);
    t.field = bj_get32(buf, &o);
    t.place6 = bj_get32(buf, &o);
    t.place8 = bj_get32(buf, &o);
    t.last_amt = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.rolls = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.biggest_win = bj_get32(buf, &o);
    t.points_made = bj_get32(buf, &o);
    t.seven_outs = bj_get32(buf, &o);
    t.naturals = bj_get32(buf, &o);
    t.craps = bj_get32(buf, &o);
    t.rng = (uint32_t)bj_get32(buf, &o);
    uint32_t wlo = (uint32_t)bj_get32(buf, &o);
    uint32_t whi = (uint32_t)bj_get32(buf, &o);
    uint32_t rlo = (uint32_t)bj_get32(buf, &o);
    uint32_t rhi = (uint32_t)bj_get32(buf, &o);
    t.wagered = (int64_t)(((uint64_t)whi << 32) | wlo);
    t.returned = (int64_t)(((uint64_t)rhi << 32) | rlo);
    t.dice[0] = buf[o++];
    t.dice[1] = buf[o++];
    for (int i = 0; i < PICCO_CR_HIST; i++)
        t.history[i] = (int8_t)buf[o++];
    t.state = (int8_t)buf[o++];
    t.chip_idx = (int8_t)buf[o++];
    t.point = (int8_t)buf[o++];
    t.profit_carry = (int8_t)buf[o++];
    t.nhist = (int8_t)buf[o++];
    t.last_kind = (int8_t)buf[o++];
    t.last_total = (int8_t)buf[o++];
    o++;
    if (t.bankroll < 0 || t.state < 0 || t.state > 1 ||
        t.chip_idx < 0 || t.chip_idx > 4 ||
        (t.point != 0 && !picco_cr_is_point(t.point)) ||
        t.profit_carry < 0 || t.profit_carry > 59 ||
        t.nhist < 0 || t.nhist > PICCO_CR_HIST ||
        t.last_kind < -1 || t.last_kind > PICCO_CR_PLACE8 ||
        t.last_total < 0 || t.last_total > 12 ||
        t.wagered < 0 || t.returned < 0)
        return 0;
    if (t.state == PICCO_CR_ROLLING &&
        (t.dice[0] < 1 || t.dice[0] > 6 ||
         t.dice[1] < 1 || t.dice[1] > 6))
        return 0;
    if (t.dice[0] > 6 || t.dice[1] > 6) return 0;
    if (t.point == 0 && (t.odds != 0 || t.lay != 0)) return 0;
    if (t.odds > 0 && t.pass <= 0) return 0;
    if (t.lay > 0 && t.dont <= 0) return 0;
    const int32_t bets[7] = {t.pass, t.dont, t.odds, t.lay,
                             t.field, t.place6, t.place8};
    for (int i = 0; i < 7; i++)
        if (bets[i] < 0 || bets[i] > 1000000) return 0;
    for (int i = 0; i < t.nhist; i++)
        if (t.history[i] < 2 || t.history[i] > 12) return 0;
    *g = t;
    return 1;
}

/* ─── Keno: pick 1-10 spots, 20 drawn from 80 ───────────────────
 * Paper chips, shared bankroll. Bet is staged (not deducted)
 * until DRAW; picks + bet stay for repeat draws. The 20 numbers
 * are drawn into state DRAWING and saved before the stepped
 * reveal, so sleep/exit mid-draw settles exactly once. Editing
 * picks after DONE clears the draw back to BETTING.
 * Paytable stores TWICE the return multiple (stake included),
 * so half multiples like 3.5x are exact; the odd half chip
 * carries to the next win (carry field), never rounded away.
 * Exact RTP by spot count (hypergeometric): 1:87.5% 2:89.1%
 * 3:90.2% 4:87.0% 5:91.7% 6:86.1% 7:88.0% 8:87.1% 9:90.3%
 * 10:89.6% — host test recomputes every row. */
#define PICCO_KN_BETTING 0
#define PICCO_KN_DRAWING 1
#define PICCO_KN_DONE    2
#define PICCO_KN_MAX_SPOTS 10
#define PICCO_KN_DRAWN     20
#define PICCO_KN_SAVE_MAX  192

typedef struct {
    int32_t bankroll;             /* shared, uncommitted chips */
    int32_t bet;                  /* staged / last bet */
    int8_t state;                 /* PICCO_KN_* */
    int8_t chip_idx;              /* UI chip selector 0..4 */
    uint8_t picks[PICCO_KN_MAX_SPOTS];
    int8_t npicks;
    uint8_t drawn[PICCO_KN_DRAWN];
    int8_t ndrawn;                /* 0 or 20 */
    int8_t last_hits;
    int8_t carry;                 /* half chip owed 0..1 */
    uint32_t rng;
    int32_t last_net;
    int32_t draws, wins, refills, biggest_win, best_hits;
    int64_t wagered, returned;    /* lifetime RTP stats */
} picco_kn_t;

/* Twice the return multiple for spots/hits (0 = no pay). */
static inline int picco_kn_pay2(int spots, int hits)
{
    static const int32_t PAY[10][11] = {
        {0, 7},                                  /* 1 spot  */
        {0, 2, 17},                              /* 2       */
        {0, 0, 5, 80},                           /* 3       */
        {0, 0, 2, 12, 260},                      /* 4       */
        {0, 0, 0, 6, 30, 1500},                  /* 5       */
        {0, 0, 0, 2, 16, 200, 3000},             /* 6       */
        {0, 0, 0, 2, 7, 56, 500, 8000},          /* 7       */
        {0, 0, 0, 0, 4, 24, 240, 2000, 20000},   /* 8       */
        {0, 0, 0, 0, 3, 11, 70, 700, 8000, 40000}, /* 9     */
        {0, 0, 0, 0, 0, 6, 40, 300, 3000, 20000, 100000}, /* 10 */
    };
    if (spots < 1 || spots > 10 || hits < 0 || hits > spots)
        return 0;
    return PAY[spots - 1][hits];
}

static inline uint32_t kn_rng(picco_kn_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void picco_kn_init(picco_kn_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    g->state = PICCO_KN_BETTING;
    g->chip_idx = 1;              /* 10 */
    g->rng = seed ? seed : 0xCE110u;
}

static inline int picco_kn_is_picked(const picco_kn_t *g, int n)
{
    for (int i = 0; i < g->npicks; i++)
        if (g->picks[i] == n) return 1;
    return 0;
}

static inline int picco_kn_is_drawn(const picco_kn_t *g, int n)
{
    for (int i = 0; i < g->ndrawn; i++)
        if (g->drawn[i] == n) return 1;
    return 0;
}

/* Toggle a spot: 1 picked, 0 unpicked, -1 refused. */
static inline int picco_kn_toggle(picco_kn_t *g, int n)
{
    if (g->state == PICCO_KN_DRAWING) return -1;
    if (n < 1 || n > 80) return -1;
    for (int i = 0; i < g->npicks; i++) {
        if (g->picks[i] == n) {
            for (int j = i + 1; j < g->npicks; j++)
                g->picks[j - 1] = g->picks[j];
            g->npicks--;
            if (g->state == PICCO_KN_DONE) {
                g->state = PICCO_KN_BETTING;
                g->ndrawn = 0;
            }
            return 0;
        }
    }
    if (g->npicks >= PICCO_KN_MAX_SPOTS) return -1;
    g->picks[g->npicks++] = (uint8_t)n;
    if (g->state == PICCO_KN_DONE) {
        g->state = PICCO_KN_BETTING;
        g->ndrawn = 0;
    }
    return 1;
}

static inline void picco_kn_clear_picks(picco_kn_t *g)
{
    if (g->state == PICCO_KN_DRAWING) return;
    g->npicks = 0;
    if (g->state == PICCO_KN_DONE) {
        g->state = PICCO_KN_BETTING;
        g->ndrawn = 0;
    }
}

/* Quick pick: replace picks with `spots` random numbers. */
static inline int picco_kn_quick(picco_kn_t *g, int spots)
{
    if (g->state == PICCO_KN_DRAWING) return 0;
    if (spots < 1 || spots > PICCO_KN_MAX_SPOTS) return 0;
    uint8_t pool[80];
    for (int i = 0; i < 80; i++) pool[i] = (uint8_t)(i + 1);
    for (int i = 0; i < spots; i++) {
        int j = i + (int)((kn_rng(g) >> 16) % (uint32_t)(80 - i));
        uint8_t t = pool[i]; pool[i] = pool[j]; pool[j] = t;
        g->picks[i] = pool[i];
    }
    g->npicks = (int8_t)spots;
    if (g->state == PICCO_KN_DONE) {
        g->state = PICCO_KN_BETTING;
        g->ndrawn = 0;
    }
    return 1;
}

static inline int picco_kn_add_bet(picco_kn_t *g, int32_t amt)
{
    if (g->state == PICCO_KN_DRAWING || amt <= 0) return 0;
    if (g->bet + amt > g->bankroll) return 0;
    g->bet += amt;
    return 1;
}

static inline void picco_kn_clear_bet(picco_kn_t *g)
{
    if (g->state == PICCO_KN_DRAWING) return;
    g->bet = 0;
}

static inline int picco_kn_can_refill(const picco_kn_t *g)
{
    return g->state != PICCO_KN_DRAWING &&
           g->bankroll < PICCO_CASINO_MIN_BET;
}

static inline int picco_kn_refill(picco_kn_t *g)
{
    if (!picco_kn_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    if (g->bet > g->bankroll) g->bet = 0;
    g->refills++;
    return 1;
}

/* Deduct the staged bet and draw 20 unique numbers. */
static inline int picco_kn_draw(picco_kn_t *g)
{
    if (g->state == PICCO_KN_DRAWING) return 0;
    if (g->npicks < 1 || g->bet < PICCO_CASINO_MIN_BET)
        return 0;
    if (g->bet > g->bankroll) return 0;
    g->bankroll -= g->bet;
    g->wagered += g->bet;
    uint8_t pool[80];
    for (int i = 0; i < 80; i++) pool[i] = (uint8_t)(i + 1);
    for (int i = 0; i < PICCO_KN_DRAWN; i++) {
        int j = i + (int)((kn_rng(g) >> 16) % (uint32_t)(80 - i));
        uint8_t t = pool[i]; pool[i] = pool[j]; pool[j] = t;
        g->drawn[i] = pool[i];
    }
    g->ndrawn = PICCO_KN_DRAWN;
    g->state = PICCO_KN_DRAWING;
    return 1;
}

static inline int picco_kn_hits(const picco_kn_t *g)
{
    int hits = 0;
    for (int i = 0; i < g->npicks; i++)
        if (picco_kn_is_drawn(g, g->picks[i])) hits++;
    return hits;
}

static inline int picco_kn_settle(picco_kn_t *g)
{
    if (g->state != PICCO_KN_DRAWING) return 0;
    int hits = picco_kn_hits(g);
    int pay2 = picco_kn_pay2(g->npicks, hits);
    int64_t due = g->carry + (int64_t)g->bet * pay2;
    g->carry = (int8_t)(due % 2);
    int64_t credit = due / 2;
    if (credit > 0) {
        g->returned += credit;
        g->bankroll = g->bankroll > 2147483647 - credit
                          ? 2147483647
                          : g->bankroll + (int32_t)credit;
    }
    g->last_hits = (int8_t)hits;
    g->last_net = (int32_t)(credit - g->bet);
    if (g->last_net > g->biggest_win)
        g->biggest_win = g->last_net;
    if (hits > g->best_hits) g->best_hits = hits;
    if (g->last_net > 0) g->wins++;
    g->draws++;
    g->state = PICCO_KN_DONE;     /* picks + bet stay for repeat */
    return 1;
}

/* Save pack/unpack: versioned, checksummed, range-checked.
 * "KN" v1: header + 13 i32 + picks/drawn + tail. */
static inline int picco_kn_pack(const picco_kn_t *g, uint8_t *buf,
                                int cap)
{
    int need = 4 + 4 * 13 + PICCO_KN_MAX_SPOTS +
               PICCO_KN_DRAWN + 8 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'K'; buf[o++] = 'N'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    bj_put32(buf, &o, g->bet);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->draws);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->refills);
    bj_put32(buf, &o, g->biggest_win);
    bj_put32(buf, &o, g->best_hits);
    bj_put32(buf, &o, (int32_t)g->rng);
    bj_put32(buf, &o, (int32_t)(g->wagered & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->wagered >> 32));
    bj_put32(buf, &o, (int32_t)(g->returned & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->returned >> 32));
    for (int i = 0; i < PICCO_KN_MAX_SPOTS; i++)
        buf[o++] = g->picks[i];
    for (int i = 0; i < PICCO_KN_DRAWN; i++)
        buf[o++] = g->drawn[i];
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->chip_idx;
    buf[o++] = (uint8_t)g->npicks;
    buf[o++] = (uint8_t)g->ndrawn;
    buf[o++] = (uint8_t)g->last_hits;
    buf[o++] = (uint8_t)g->carry;
    buf[o++] = 0;
    buf[o++] = 0;
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_kn_unpack(picco_kn_t *g, const uint8_t *buf,
                                  int len)
{
    int need = 4 + 4 * 13 + PICCO_KN_MAX_SPOTS +
               PICCO_KN_DRAWN + 8 + 1;
    if (len != need) return 0;
    if (buf[0] != 'K' || buf[1] != 'N' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++)
        sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_kn_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    t.bet = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.draws = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.biggest_win = bj_get32(buf, &o);
    t.best_hits = bj_get32(buf, &o);
    t.rng = (uint32_t)bj_get32(buf, &o);
    uint32_t wlo = (uint32_t)bj_get32(buf, &o);
    uint32_t whi = (uint32_t)bj_get32(buf, &o);
    uint32_t rlo = (uint32_t)bj_get32(buf, &o);
    uint32_t rhi = (uint32_t)bj_get32(buf, &o);
    t.wagered = (int64_t)(((uint64_t)whi << 32) | wlo);
    t.returned = (int64_t)(((uint64_t)rhi << 32) | rlo);
    for (int i = 0; i < PICCO_KN_MAX_SPOTS; i++)
        t.picks[i] = buf[o++];
    for (int i = 0; i < PICCO_KN_DRAWN; i++)
        t.drawn[i] = buf[o++];
    t.state = (int8_t)buf[o++];
    t.chip_idx = (int8_t)buf[o++];
    t.npicks = (int8_t)buf[o++];
    t.ndrawn = (int8_t)buf[o++];
    t.last_hits = (int8_t)buf[o++];
    t.carry = (int8_t)buf[o++];
    o += 2;
    if (t.bankroll < 0 || t.bet < 0 || t.bet > 1000000 ||
        t.state < 0 || t.state > 2 ||
        t.chip_idx < 0 || t.chip_idx > 4 ||
        t.npicks < 0 || t.npicks > PICCO_KN_MAX_SPOTS ||
        (t.ndrawn != 0 && t.ndrawn != PICCO_KN_DRAWN) ||
        t.last_hits < 0 || t.last_hits > PICCO_KN_MAX_SPOTS ||
        t.carry < 0 || t.carry > 1 ||
        t.best_hits < 0 || t.best_hits > PICCO_KN_MAX_SPOTS ||
        t.wagered < 0 || t.returned < 0)
        return 0;
    if (t.state == PICCO_KN_DRAWING &&
        (t.npicks < 1 || t.ndrawn != PICCO_KN_DRAWN ||
         t.bet < PICCO_CASINO_MIN_BET))
        return 0;
    for (int i = 0; i < t.npicks; i++) {
        if (t.picks[i] < 1 || t.picks[i] > 80) return 0;
        for (int j = i + 1; j < t.npicks; j++)
            if (t.picks[i] == t.picks[j]) return 0;
    }
    for (int i = 0; i < t.ndrawn; i++) {
        if (t.drawn[i] < 1 || t.drawn[i] > 80) return 0;
        for (int j = i + 1; j < t.ndrawn; j++)
            if (t.drawn[i] == t.drawn[j]) return 0;
    }
    *g = t;
    return 1;
}

/* ─── Bingo: 1-4 cards, 75-ball caller ───────────────────────────
 * Paper chips, shared bankroll. Bet is per card (staged, not
 * deducted until START; total = bet x cards). Cards are standard
 * 5x5 B/I/N/G/O columns (1-15/16-30/31-45/46-60/61-75) with a
 * free centre. The caller order is shuffled at START and saved,
 * so sleep/exit mid-game resumes the exact same balls; dash
 * calls one ball per UI tick. Auto-daub (default) marks called
 * numbers; manual mode the player taps cells (tap again to
 * undaub a misclick) and a pattern only wins once daubed.
 * Patterns: any line (row/col/diag), four corners, full house.
 * The game always ends in a win if daubed, so the return per
 * winning card falls as balls-to-win rises (video-bingo style);
 * more cards raise the per-winning-card return because the
 * total wager scales with cards. pay100 = hundredths of the
 * per-card bet returned per winning card; fractional chips
 * carry (carry100) to the next win, never rounded away.
 * Simulated RTP ~82-95% by pattern/cards (host test). */
#define PICCO_BG_BETTING 0
#define PICCO_BG_CALLING 1
#define PICCO_BG_DONE    2
#define PICCO_BG_LINE    0
#define PICCO_BG_CORNERS 1
#define PICCO_BG_FULL    2
#define PICCO_BG_MAX_CARDS 4
#define PICCO_BG_SAVE_MAX  384

typedef struct {
    int32_t bankroll;             /* shared, uncommitted chips */
    int32_t bet;                  /* per card, staged / in play */
    int8_t state;                 /* PICCO_BG_* */
    int8_t ncards;                /* 1..4 */
    int8_t pattern;               /* PICCO_BG_LINE/CORNERS/FULL */
    int8_t auto_daub;             /* 1 auto (default), 0 manual */
    int8_t chip_idx;              /* UI chip selector 0..4 */
    int8_t paused;                /* caller paused (UI tick) */
    uint8_t cards[PICCO_BG_MAX_CARDS][25]; /* row-major, 12 = free */
    uint32_t daub_mask[PICCO_BG_MAX_CARDS]; /* bit per cell */
    uint8_t balls[75];            /* caller order */
    int8_t ncalled;               /* 0..75 */
    int8_t win_mask;              /* winning cards bitmask */
    int8_t win_balls;             /* balls called when won */
    int8_t carry100;              /* fractional chip owed 0..99 */
    uint32_t rng;
    int32_t last_net;
    int32_t last_credit;
    int32_t games, wins, refills, biggest_win, fastest_win;
    int64_t wagered, returned;    /* lifetime RTP stats */
} picco_bg_t;

static inline char picco_bg_ball_letter(int n)
{
    if (n < 1 || n > 75) return '?';
    return "BINGO"[(n - 1) / 15];
}

static inline const char *picco_bg_pattern_name(int pattern)
{
    return pattern == PICCO_BG_CORNERS ? "4 CORNERS"
           : pattern == PICCO_BG_FULL  ? "FULL HOUSE"
                                       : "ANY LINE";
}

/* Hundredths of per-card bet returned per winning card. */
static inline int picco_bg_pay100(int pattern, int balls, int ncards)
{
    static const int8_t LIM[3][8] = {
        {20, 25, 30, 35, 40, 45, 50, 75},   /* line    */
        {35, 45, 55, 65, 70, 75, 0, 0},     /* corners */
        {62, 66, 69, 71, 73, 75, 0, 0},     /* full    */
    };
    static const int16_t BASE[3][8] = {
        {1000, 500, 250, 150, 100, 75, 50, 25},
        {800, 350, 125, 65, 50, 25, 0, 0},
        {2500, 1000, 350, 175, 100, 50, 0, 0},
    };
    static const int8_t FACTOR[4] = {70, 90, 110, 125};
    if (pattern < 0 || pattern > 2 || balls < 1 || balls > 75 ||
        ncards < 1 || ncards > PICCO_BG_MAX_CARDS)
        return 0;
    for (int i = 0; i < 8 && LIM[pattern][i]; i++)
        if (balls <= LIM[pattern][i])
            return BASE[pattern][i] * FACTOR[ncards - 1] / 100;
    return 0;
}

static inline int picco_bg_card_valid(const uint8_t *card)
{
    if (!card || card[12] != 0) return 0;
    for (int cell = 0; cell < 25; cell++) {
        if (cell == 12) continue;
        int col = cell % 5, n = card[cell];
        if (n < col * 15 + 1 || n > col * 15 + 15) return 0;
        for (int j = cell + 1; j < 25; j++)
            if (card[j] == n) return 0;
    }
    return 1;
}

static inline int picco_bg_pattern_complete(uint32_t mask, int pattern)
{
    if (pattern == PICCO_BG_CORNERS) {
        uint32_t c = (1u << 0) | (1u << 4) | (1u << 20) | (1u << 24);
        return (mask & c) == c;
    }
    if (pattern == PICCO_BG_FULL) {
        uint32_t full = (1u << 25) - 1u;
        return (mask & full) == full;
    }
    if (pattern != PICCO_BG_LINE) return 0;
    for (int r = 0; r < 5; r++) {
        uint32_t line = 0x1Fu << (r * 5);
        if ((mask & line) == line) return 1;
    }
    for (int c = 0; c < 5; c++) {
        uint32_t line = 0;
        for (int r = 0; r < 5; r++) line |= 1u << (r * 5 + c);
        if ((mask & line) == line) return 1;
    }
    uint32_t d1 = (1u<<0)|(1u<<6)|(1u<<12)|(1u<<18)|(1u<<24);
    uint32_t d2 = (1u<<4)|(1u<<8)|(1u<<12)|(1u<<16)|(1u<<20);
    return (mask & d1) == d1 || (mask & d2) == d2;
}

static inline uint32_t bg_rng(picco_bg_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void bg_gen_cards(picco_bg_t *g)
{
    for (int c = 0; c < PICCO_BG_MAX_CARDS; c++) {
        for (int col = 0; col < 5; col++) {
            uint8_t pool[15];
            for (int i = 0; i < 15; i++)
                pool[i] = (uint8_t)(col * 15 + i + 1);
            for (int r = 0; r < 5; r++) {
                int j = r + (int)((bg_rng(g) >> 16) %
                                  (uint32_t)(15 - r));
                uint8_t t = pool[r]; pool[r] = pool[j]; pool[j] = t;
                g->cards[c][r * 5 + col] = pool[r];
            }
        }
        g->cards[c][12] = 0;      /* free centre */
        g->daub_mask[c] = 1u << 12;
    }
}

static inline void picco_bg_init(picco_bg_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    g->state = PICCO_BG_BETTING;
    g->ncards = 2;
    g->pattern = PICCO_BG_LINE;
    g->auto_daub = 1;
    g->chip_idx = 1;              /* 10 */
    g->rng = seed ? seed : 0xB1660u;
    bg_gen_cards(g);
}

/* Fresh cards; from DONE this also reopens betting (bet, cards
 * count and pattern stay for a quick repeat). */
static inline int picco_bg_new_cards(picco_bg_t *g)
{
    if (g->state == PICCO_BG_CALLING) return 0;
    bg_gen_cards(g);
    g->ncalled = 0;
    g->win_mask = 0;
    g->win_balls = 0;
    g->paused = 0;
    g->state = PICCO_BG_BETTING;
    return 1;
}

static inline int32_t picco_bg_total_bet(const picco_bg_t *g)
{
    return g->bet * g->ncards;
}

static inline int picco_bg_set_cards(picco_bg_t *g, int n)
{
    if (g->state == PICCO_BG_CALLING) return 0;
    if (n < 1 || n > PICCO_BG_MAX_CARDS) return 0;
    if (g->bet * n > g->bankroll) return 0;
    g->ncards = (int8_t)n;
    if (g->state == PICCO_BG_DONE) picco_bg_new_cards(g);
    return 1;
}

static inline int picco_bg_cycle_pattern(picco_bg_t *g)
{
    if (g->state == PICCO_BG_CALLING) return 0;
    g->pattern = (int8_t)((g->pattern + 1) % 3);
    if (g->state == PICCO_BG_DONE) picco_bg_new_cards(g);
    return 1;
}

static inline int picco_bg_add_bet(picco_bg_t *g, int32_t amt)
{
    if (g->state == PICCO_BG_CALLING || amt <= 0) return 0;
    if ((g->bet + amt) * g->ncards > g->bankroll) return 0;
    g->bet += amt;
    if (g->state == PICCO_BG_DONE) picco_bg_new_cards(g);
    return 1;
}

static inline void picco_bg_clear_bet(picco_bg_t *g)
{
    if (g->state == PICCO_BG_CALLING) return;
    g->bet = 0;
}

static inline int picco_bg_can_refill(const picco_bg_t *g)
{
    return g->state != PICCO_BG_CALLING &&
           g->bankroll < PICCO_CASINO_MIN_BET;
}

static inline int picco_bg_refill(picco_bg_t *g)
{
    if (!picco_bg_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    if (picco_bg_total_bet(g) > g->bankroll) g->bet = 0;
    g->refills++;
    return 1;
}

static inline int picco_bg_is_called(const picco_bg_t *g, int n)
{
    for (int i = 0; i < g->ncalled; i++)
        if (g->balls[i] == n) return 1;
    return 0;
}

/* Settle if any in-play card completes the pattern. Returns 1
 * when the game just ended in a win. */
static inline int bg_check_win(picco_bg_t *g)
{
    if (g->state != PICCO_BG_CALLING) return 0;
    int mask = 0, winners = 0;
    for (int c = 0; c < g->ncards; c++)
        if (picco_bg_pattern_complete(g->daub_mask[c], g->pattern)) {
            mask |= 1 << c;
            winners++;
        }
    if (!winners) return 0;
    int pay100 = picco_bg_pay100(g->pattern, g->ncalled, g->ncards);
    int64_t due = g->carry100 +
                  (int64_t)winners * g->bet * pay100;
    g->carry100 = (int8_t)(due % 100);
    int64_t credit = due / 100;
    if (credit > 0) {
        g->returned += credit;
        g->bankroll = g->bankroll > 2147483647 - credit
                          ? 2147483647
                          : g->bankroll + (int32_t)credit;
    }
    g->win_mask = (int8_t)mask;
    g->win_balls = g->ncalled;
    g->last_credit = (int32_t)credit;
    g->last_net = (int32_t)(credit - picco_bg_total_bet(g));
    if (g->last_net > g->biggest_win)
        g->biggest_win = g->last_net;
    if (!g->fastest_win || g->ncalled < g->fastest_win)
        g->fastest_win = g->ncalled;
    g->wins++;
    g->games++;
    g->paused = 0;
    g->state = PICCO_BG_DONE;
    return 1;
}

static inline void bg_auto_daub(picco_bg_t *g)
{
    for (int c = 0; c < PICCO_BG_MAX_CARDS; c++) {
        g->daub_mask[c] = 1u << 12;
        for (int cell = 0; cell < 25; cell++) {
            int n = g->cards[c][cell];
            if (n && picco_bg_is_called(g, n))
                g->daub_mask[c] |= 1u << cell;
        }
    }
}

/* Toggle auto-daub. Turning it on daubs everything already
 * called (and may win on the spot). Returns new mode, or -1. */
static inline int picco_bg_toggle_auto(picco_bg_t *g)
{
    g->auto_daub = g->auto_daub ? 0 : 1;
    if (g->auto_daub && g->state == PICCO_BG_CALLING) {
        bg_auto_daub(g);
        bg_check_win(g);
    }
    return g->auto_daub;
}

/* Deduct total bet, shuffle the caller, start calling. From
 * DONE this is AGAIN: fresh cards, same bet/cards/pattern. */
static inline int picco_bg_start(picco_bg_t *g)
{
    if (g->state == PICCO_BG_CALLING) return 0;
    if (g->bet < PICCO_CASINO_MIN_BET) return 0;
    if (picco_bg_total_bet(g) > g->bankroll) return 0;
    if (g->state == PICCO_BG_DONE) bg_gen_cards(g);
    g->bankroll -= picco_bg_total_bet(g);
    g->wagered += picco_bg_total_bet(g);
    for (int i = 0; i < 75; i++) g->balls[i] = (uint8_t)(i + 1);
    for (int i = 74; i > 0; i--) {
        int j = (int)((bg_rng(g) >> 16) % (uint32_t)(i + 1));
        uint8_t t = g->balls[i]; g->balls[i] = g->balls[j];
        g->balls[j] = t;
    }
    for (int c = 0; c < PICCO_BG_MAX_CARDS; c++)
        g->daub_mask[c] = 1u << 12;
    g->ncalled = 0;
    g->win_mask = 0;
    g->win_balls = 0;
    g->last_net = 0;
    g->last_credit = 0;
    g->paused = 0;
    g->state = PICCO_BG_CALLING;
    return 1;
}

/* Call the next ball. 1 = called, 2 = called and won,
 * 0 = not calling / all 75 out (manual daub may still win). */
static inline int picco_bg_call_next(picco_bg_t *g)
{
    if (g->state != PICCO_BG_CALLING || g->ncalled >= 75)
        return 0;
    g->ncalled++;
    if (g->auto_daub) {
        bg_auto_daub(g);
        if (bg_check_win(g)) return 2;
    }
    return 1;
}

/* Manual daub toggle: 1 daubed, 0 undaubed, 2 winning daub,
 * -1 refused (not calling, bad cell, number not called). */
static inline int picco_bg_daub(picco_bg_t *g, int card, int cell)
{
    if (g->state != PICCO_BG_CALLING) return -1;
    if (card < 0 || card >= g->ncards || cell < 0 || cell >= 25)
        return -1;
    if (cell == 12) return -1;    /* free centre stays daubed */
    int n = g->cards[card][cell];
    if (!picco_bg_is_called(g, n)) return -1;
    if (g->daub_mask[card] & (1u << cell)) {
        g->daub_mask[card] &= ~(1u << cell);
        return 0;
    }
    g->daub_mask[card] |= 1u << cell;
    if (bg_check_win(g)) return 2;
    return 1;
}

/* End a manual game after all 75 balls with no daubed pattern:
 * a loss. (Auto-daub always wins by 75.) */
static inline int picco_bg_end_game(picco_bg_t *g)
{
    if (g->state != PICCO_BG_CALLING || g->ncalled < 75) return 0;
    if (bg_check_win(g)) return 1;
    g->win_mask = 0;
    g->win_balls = 0;
    g->last_credit = 0;
    g->last_net = -picco_bg_total_bet(g);
    g->games++;
    g->paused = 0;
    g->state = PICCO_BG_DONE;
    return 1;
}

/* Save pack/unpack: versioned, checksummed, range-checked.
 * "BG" v1: header + 14 i32 + cards + balls + masks + tail. */
static inline int picco_bg_pack(const picco_bg_t *g, uint8_t *buf,
                                int cap)
{
    int need = 4 + 4 * 14 + PICCO_BG_MAX_CARDS * 25 + 75 +
               PICCO_BG_MAX_CARDS * 4 + 12 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'B'; buf[o++] = 'G'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    bj_put32(buf, &o, g->bet);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->last_credit);
    bj_put32(buf, &o, g->games);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->refills);
    bj_put32(buf, &o, g->biggest_win);
    bj_put32(buf, &o, g->fastest_win);
    bj_put32(buf, &o, (int32_t)g->rng);
    bj_put32(buf, &o, (int32_t)(g->wagered & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->wagered >> 32));
    bj_put32(buf, &o, (int32_t)(g->returned & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->returned >> 32));
    for (int c = 0; c < PICCO_BG_MAX_CARDS; c++)
        for (int cell = 0; cell < 25; cell++)
            buf[o++] = g->cards[c][cell];
    for (int i = 0; i < 75; i++) buf[o++] = g->balls[i];
    for (int c = 0; c < PICCO_BG_MAX_CARDS; c++)
        bj_put32(buf, &o, (int32_t)g->daub_mask[c]);
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->ncards;
    buf[o++] = (uint8_t)g->pattern;
    buf[o++] = (uint8_t)g->auto_daub;
    buf[o++] = (uint8_t)g->chip_idx;
    buf[o++] = (uint8_t)g->paused;
    buf[o++] = (uint8_t)g->ncalled;
    buf[o++] = (uint8_t)g->win_mask;
    buf[o++] = (uint8_t)g->win_balls;
    buf[o++] = (uint8_t)g->carry100;
    buf[o++] = 0;
    buf[o++] = 0;
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_bg_unpack(picco_bg_t *g, const uint8_t *buf,
                                  int len)
{
    int need = 4 + 4 * 14 + PICCO_BG_MAX_CARDS * 25 + 75 +
               PICCO_BG_MAX_CARDS * 4 + 12 + 1;
    if (len != need) return 0;
    if (buf[0] != 'B' || buf[1] != 'G' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++)
        sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_bg_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    t.bet = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.last_credit = bj_get32(buf, &o);
    t.games = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.biggest_win = bj_get32(buf, &o);
    t.fastest_win = bj_get32(buf, &o);
    t.rng = (uint32_t)bj_get32(buf, &o);
    uint32_t wlo = (uint32_t)bj_get32(buf, &o);
    uint32_t whi = (uint32_t)bj_get32(buf, &o);
    uint32_t rlo = (uint32_t)bj_get32(buf, &o);
    uint32_t rhi = (uint32_t)bj_get32(buf, &o);
    t.wagered = (int64_t)(((uint64_t)whi << 32) | wlo);
    t.returned = (int64_t)(((uint64_t)rhi << 32) | rlo);
    for (int c = 0; c < PICCO_BG_MAX_CARDS; c++)
        for (int cell = 0; cell < 25; cell++)
            t.cards[c][cell] = buf[o++];
    for (int i = 0; i < 75; i++) t.balls[i] = buf[o++];
    for (int c = 0; c < PICCO_BG_MAX_CARDS; c++)
        t.daub_mask[c] = (uint32_t)bj_get32(buf, &o);
    t.state = (int8_t)buf[o++];
    t.ncards = (int8_t)buf[o++];
    t.pattern = (int8_t)buf[o++];
    t.auto_daub = (int8_t)buf[o++];
    t.chip_idx = (int8_t)buf[o++];
    t.paused = (int8_t)buf[o++];
    t.ncalled = (int8_t)buf[o++];
    t.win_mask = (int8_t)buf[o++];
    t.win_balls = (int8_t)buf[o++];
    t.carry100 = (int8_t)buf[o++];
    o += 2;
    if (t.bankroll < 0 || t.bet < 0 || t.bet > 1000000 ||
        t.state < 0 || t.state > 2 ||
        t.ncards < 1 || t.ncards > PICCO_BG_MAX_CARDS ||
        t.pattern < 0 || t.pattern > 2 ||
        t.auto_daub < 0 || t.auto_daub > 1 ||
        t.chip_idx < 0 || t.chip_idx > 4 ||
        t.paused < 0 || t.paused > 1 ||
        t.ncalled < 0 || t.ncalled > 75 ||
        t.win_mask < 0 || t.win_mask > 15 ||
        t.win_balls < 0 || t.win_balls > 75 ||
        t.carry100 < 0 || t.carry100 > 99 ||
        t.fastest_win < 0 || t.fastest_win > 75 ||
        t.wagered < 0 || t.returned < 0)
        return 0;
    if (t.state == PICCO_BG_CALLING &&
        t.bet < PICCO_CASINO_MIN_BET)
        return 0;
    for (int c = 0; c < PICCO_BG_MAX_CARDS; c++) {
        if (!picco_bg_card_valid(t.cards[c])) return 0;
        if (t.daub_mask[c] & ~((1u << 25) - 1u)) return 0;
        if (!(t.daub_mask[c] & (1u << 12))) return 0;
    }
    /* Balls are a permutation of 1..75 once a game has started;
     * before the first game they are all zero. */
    int any_ball = 0;
    for (int i = 0; i < 75; i++) if (t.balls[i]) any_ball = 1;
    if (any_ball || t.state == PICCO_BG_CALLING) {
        int seen[76] = {0};
        for (int i = 0; i < 75; i++) {
            if (t.balls[i] < 1 || t.balls[i] > 75) return 0;
            if (seen[t.balls[i]]) return 0;
            seen[t.balls[i]] = 1;
        }
    }
    *g = t;
    return 1;
}

/* ─── Scratch cards: match-3 ticket ─────────────────────────────
 * Paper chips, shared bankroll. Ticket prices 10/25/50/100.
 * The prize tier is drawn FIRST from the exact table below,
 * then the 3x3 panels are generated to match it: a winner has
 * exactly three of the winning symbol and six distinct others;
 * a loser never has three of anything. With 10 symbols a loser
 * can be all-distinct or carry one pair — that pair is the
 * near-miss (drawn ~60% of losers), flagged for the UI tease.
 * Prize = price x multiplier, credited once when the last
 * panel is revealed (tap, drag-scratch, or REVEAL ALL).
 *
 * Exact RTP from the table (weights per 10000 tickets):
 *   mult:    0     1x    2x    5x    10x   25x   100x  500x
 *   weight:  7948  650   800   400   150   40    10    2
 *   return:  0     650   1600  2000  1500  1000  1000  1000
 * Total return 8750 per 10000 wagered = 87.5% RTP at every
 * price. Win (any prize incl. money-back 1x) = 20.52%. */
#define PICCO_SC_IDLE       0
#define PICCO_SC_SCRATCHING 1
#define PICCO_SC_DONE       2
#define PICCO_SC_TIERS      8
#define PICCO_SC_SYMBOLS    10
#define PICCO_SC_PANELS     9
#define PICCO_SC_SAVE_MAX   192

typedef struct {
    int32_t bankroll;             /* shared, uncommitted chips */
    int32_t price;                /* live / last ticket price */
    int8_t state;                 /* PICCO_SC_* */
    int8_t tier;                  /* prize tier 0..7 */
    int8_t win_sym;               /* winning symbol, -1 if loser */
    int8_t near_miss;             /* loser with a pair showing */
    int8_t price_idx;             /* UI price selector 0..3 */
    uint8_t panels[PICCO_SC_PANELS]; /* symbol per panel */
    uint16_t revealed;            /* bit per panel */
    uint32_t rng;
    int32_t last_prize;
    int32_t last_net;
    int32_t tickets, wins, refills, biggest_prize;
    int64_t wagered, returned;    /* lifetime RTP stats */
} picco_sc_t;

static inline int picco_sc_tier_mult(int tier)
{
    static const int16_t MULT[PICCO_SC_TIERS] = {
        0, 1, 2, 5, 10, 25, 100, 500,
    };
    if (tier < 0 || tier >= PICCO_SC_TIERS) return 0;
    return MULT[tier];
}

static inline int picco_sc_tier_weight(int tier)
{
    static const int16_t W[PICCO_SC_TIERS] = {
        7948, 650, 800, 400, 150, 40, 10, 2,
    };
    if (tier < 0 || tier >= PICCO_SC_TIERS) return 0;
    return W[tier];
}

/* Roll 0..9999 -> tier, or -1 out of range. */
static inline int picco_sc_tier_for_roll(int roll)
{
    if (roll < 0 || roll >= 10000) return -1;
    for (int t = 0; t < PICCO_SC_TIERS; t++) {
        if (roll < picco_sc_tier_weight(t)) return t;
        roll -= picco_sc_tier_weight(t);
    }
    return -1;                    /* unreachable: weights sum 10000 */
}

static inline const char *picco_sc_symbol_name(int sym)
{
    static const char *const NAMES[PICCO_SC_SYMBOLS] = {
        "DASH", "STAR", "MOON", "GEM", "BELL",
        "COIN", "LUCK", "HEART", "KEY", "SUN",
    };
    if (sym < 0 || sym >= PICCO_SC_SYMBOLS) return "?";
    return NAMES[sym];
}

static inline int picco_sc_price_ok(int32_t price)
{
    return price == 10 || price == 25 || price == 50 ||
           price == 100;
}

static inline uint32_t sc_rng(picco_sc_t *g)
{
    uint32_t x = g->rng;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline int sc_rand(picco_sc_t *g, int n)
{
    return (int)((sc_rng(g) >> 16) % (uint32_t)n);
}

static inline void picco_sc_init(picco_sc_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->bankroll = PICCO_CASINO_START;
    g->state = PICCO_SC_IDLE;
    g->win_sym = -1;
    g->price_idx = 0;             /* 10 */
    g->rng = seed ? seed : 0x5C9A7Cu;
}

/* Generate panels consistent with the drawn tier. */
static inline void sc_gen_panels(picco_sc_t *g)
{
    /* Shuffled symbol pool to pick distinct fillers from. */
    uint8_t pool[PICCO_SC_SYMBOLS];
    for (int i = 0; i < PICCO_SC_SYMBOLS; i++)
        pool[i] = (uint8_t)i;
    for (int i = PICCO_SC_SYMBOLS - 1; i > 0; i--) {
        int j = sc_rand(g, i + 1);
        uint8_t t = pool[i]; pool[i] = pool[j]; pool[j] = t;
    }
    int n = 0;
    if (g->tier > 0) {
        g->win_sym = (int8_t)pool[0];
        g->near_miss = 0;
        for (int i = 0; i < 3; i++)
            g->panels[n++] = pool[0];
        for (int i = 1; i <= 6; i++)
            g->panels[n++] = pool[i];
    } else {
        g->win_sym = -1;
        /* ~60% of losers carry exactly one pair (near-miss);
         * the rest are nine distinct symbols. */
        g->near_miss = sc_rand(g, 100) < 60;
        if (g->near_miss) {
            g->panels[n++] = pool[0];
            g->panels[n++] = pool[0];
            for (int i = 1; i <= 7; i++)
                g->panels[n++] = pool[i];
        } else {
            for (int i = 0; i < 9; i++)
                g->panels[n++] = pool[i];
        }
    }
    /* Shuffle panel positions so matches hide anywhere. */
    for (int i = PICCO_SC_PANELS - 1; i > 0; i--) {
        int j = sc_rand(g, i + 1);
        uint8_t t = g->panels[i];
        g->panels[i] = g->panels[j];
        g->panels[j] = t;
    }
}

/* Buy a ticket: price deducted now, prize credited on settle.
 * Refused mid-scratch, bad price, or cant afford. */
static inline int picco_sc_buy(picco_sc_t *g, int32_t price)
{
    if (g->state == PICCO_SC_SCRATCHING) return 0;
    if (!picco_sc_price_ok(price)) return 0;
    if (price > g->bankroll) return 0;
    g->bankroll -= price;
    g->wagered += price;
    g->price = price;
    g->tier = (int8_t)picco_sc_tier_for_roll(sc_rand(g, 10000));
    sc_gen_panels(g);
    g->revealed = 0;
    g->last_prize = 0;
    g->last_net = 0;
    g->state = PICCO_SC_SCRATCHING;
    return 1;
}

static inline int picco_sc_can_refill(const picco_sc_t *g)
{
    return g->state != PICCO_SC_SCRATCHING &&
           g->bankroll < PICCO_CASINO_MIN_BET;
}

static inline int picco_sc_refill(picco_sc_t *g)
{
    if (!picco_sc_can_refill(g)) return 0;
    g->bankroll = PICCO_CASINO_START;
    g->refills++;
    return 1;
}

/* Settle once every panel is open. 1 = just settled. */
static inline int sc_settle(picco_sc_t *g)
{
    if (g->state != PICCO_SC_SCRATCHING) return 0;
    if (g->revealed != (uint16_t)((1u << PICCO_SC_PANELS) - 1u))
        return 0;
    int32_t prize = g->price * picco_sc_tier_mult(g->tier);
    g->last_prize = prize;
    g->last_net = prize - g->price;
    if (prize > 0) {
        g->returned += prize;
        g->bankroll = g->bankroll > 2147483647 - prize
                          ? 2147483647
                          : g->bankroll + prize;
        g->wins++;
        if (prize > g->biggest_prize) g->biggest_prize = prize;
    }
    g->tickets++;
    g->state = PICCO_SC_DONE;
    return 1;
}

/* Reveal one panel: 1 opened, 2 opened + settled, 0 already
 * open / no live ticket, -1 bad panel. */
static inline int picco_sc_reveal(picco_sc_t *g, int panel)
{
    if (panel < 0 || panel >= PICCO_SC_PANELS) return -1;
    if (g->state != PICCO_SC_SCRATCHING) return 0;
    if (g->revealed & (uint16_t)(1u << panel)) return 0;
    g->revealed |= (uint16_t)(1u << panel);
    return sc_settle(g) ? 2 : 1;
}

/* REVEAL ALL: 2 settled, 0 no live ticket. */
static inline int picco_sc_reveal_all(picco_sc_t *g)
{
    if (g->state != PICCO_SC_SCRATCHING) return 0;
    g->revealed = (uint16_t)((1u << PICCO_SC_PANELS) - 1u);
    return sc_settle(g) ? 2 : 0;
}

static inline int picco_sc_revealed_count(const picco_sc_t *g)
{
    int n = 0;
    for (int i = 0; i < PICCO_SC_PANELS; i++)
        if (g->revealed & (uint16_t)(1u << i)) n++;
    return n;
}

/* Revealed count of one symbol (UI match tease). */
static inline int picco_sc_symbol_shown(const picco_sc_t *g, int sym)
{
    int n = 0;
    for (int i = 0; i < PICCO_SC_PANELS; i++)
        if ((g->revealed & (uint16_t)(1u << i)) &&
            g->panels[i] == sym)
            n++;
    return n;
}

/* Save pack/unpack: versioned, checksummed, range-checked.
 * "SC" v1: header + 12 i32 + panels + tail. A mid-scratch
 * ticket resumes with the same panels/reveals and settles
 * exactly once. */
static inline int picco_sc_pack(const picco_sc_t *g, uint8_t *buf,
                                int cap)
{
    int need = 4 + 4 * 12 + PICCO_SC_PANELS + 10 + 1;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'S'; buf[o++] = 'C'; buf[o++] = 1; buf[o++] = 0;
    bj_put32(buf, &o, g->bankroll);
    bj_put32(buf, &o, g->price);
    bj_put32(buf, &o, g->last_prize);
    bj_put32(buf, &o, g->last_net);
    bj_put32(buf, &o, g->tickets);
    bj_put32(buf, &o, g->wins);
    bj_put32(buf, &o, g->refills);
    bj_put32(buf, &o, g->biggest_prize);
    bj_put32(buf, &o, (int32_t)g->rng);
    bj_put32(buf, &o, (int32_t)(g->wagered & 0xFFFFFFFF));
    bj_put32(buf, &o, (int32_t)((uint64_t)g->wagered >> 32));
    bj_put32(buf, &o, (int32_t)(g->returned & 0xFFFFFFFF));
    /* returned high word rides in the tail spare below */
    for (int i = 0; i < PICCO_SC_PANELS; i++)
        buf[o++] = g->panels[i];
    buf[o++] = (uint8_t)g->state;
    buf[o++] = (uint8_t)g->tier;
    buf[o++] = (uint8_t)g->win_sym;
    buf[o++] = (uint8_t)g->near_miss;
    buf[o++] = (uint8_t)g->price_idx;
    buf[o++] = (uint8_t)(g->revealed & 0xFF);
    buf[o++] = (uint8_t)(g->revealed >> 8);
    buf[o++] = (uint8_t)(((uint64_t)g->returned >> 32) & 0xFF);
    buf[o++] = (uint8_t)(((uint64_t)g->returned >> 40) & 0xFF);
    buf[o++] = (uint8_t)(((uint64_t)g->returned >> 48) & 0xFF);
    uint8_t sum = 0;
    for (int i = 0; i < o; i++) sum = (uint8_t)(sum + buf[i] * 31);
    buf[o++] = sum;
    return o;
}

static inline int picco_sc_unpack(picco_sc_t *g, const uint8_t *buf,
                                  int len)
{
    int need = 4 + 4 * 12 + PICCO_SC_PANELS + 10 + 1;
    if (len != need) return 0;
    if (buf[0] != 'S' || buf[1] != 'C' || buf[2] != 1) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++)
        sum = (uint8_t)(sum + buf[i] * 31);
    if (sum != buf[len - 1]) return 0;
    picco_sc_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.bankroll = bj_get32(buf, &o);
    t.price = bj_get32(buf, &o);
    t.last_prize = bj_get32(buf, &o);
    t.last_net = bj_get32(buf, &o);
    t.tickets = bj_get32(buf, &o);
    t.wins = bj_get32(buf, &o);
    t.refills = bj_get32(buf, &o);
    t.biggest_prize = bj_get32(buf, &o);
    t.rng = (uint32_t)bj_get32(buf, &o);
    uint32_t wlo = (uint32_t)bj_get32(buf, &o);
    uint32_t whi = (uint32_t)bj_get32(buf, &o);
    uint32_t rlo = (uint32_t)bj_get32(buf, &o);
    t.wagered = (int64_t)(((uint64_t)whi << 32) | wlo);
    for (int i = 0; i < PICCO_SC_PANELS; i++)
        t.panels[i] = buf[o++];
    t.state = (int8_t)buf[o++];
    t.tier = (int8_t)buf[o++];
    t.win_sym = (int8_t)buf[o++];
    t.near_miss = (int8_t)buf[o++];
    t.price_idx = (int8_t)buf[o++];
    t.revealed = (uint16_t)(buf[o] | (buf[o + 1] << 8));
    o += 2;
    uint64_t rhi = (uint64_t)buf[o] | ((uint64_t)buf[o + 1] << 8) |
                   ((uint64_t)buf[o + 2] << 16);
    o += 3;
    t.returned = (int64_t)((rhi << 32) | rlo);
    if (t.bankroll < 0 || t.state < 0 || t.state > 2 ||
        t.tier < 0 || t.tier >= PICCO_SC_TIERS ||
        t.win_sym < -1 || t.win_sym >= PICCO_SC_SYMBOLS ||
        t.near_miss < 0 || t.near_miss > 1 ||
        t.price_idx < 0 || t.price_idx > 3 ||
        (t.revealed & (uint16_t)~((1u << PICCO_SC_PANELS) - 1u)) ||
        t.wagered < 0 || t.returned < 0)
        return 0;
    if (t.state != PICCO_SC_IDLE && !picco_sc_price_ok(t.price))
        return 0;
    if (t.state == PICCO_SC_IDLE && t.price != 0 &&
        !picco_sc_price_ok(t.price))
        return 0;
    for (int i = 0; i < PICCO_SC_PANELS; i++)
        if (t.panels[i] >= PICCO_SC_SYMBOLS) return 0;
    /* Panels must agree with the tier (no forged winners). */
    if (t.state != PICCO_SC_IDLE) {
        int cnt[PICCO_SC_SYMBOLS] = {0};
        for (int i = 0; i < PICCO_SC_PANELS; i++)
            cnt[t.panels[i]]++;
        int best = 0;
        for (int i = 0; i < PICCO_SC_SYMBOLS; i++)
            if (cnt[i] > best) best = cnt[i];
        if (t.tier == 0) {
            if (best > 2 || t.win_sym != -1) return 0;
            if (t.near_miss != (best == 2)) return 0;
        } else {
            if (t.win_sym < 0 || cnt[t.win_sym] != 3) return 0;
            if (best != 3) return 0;
        }
        /* A fully revealed ticket must already be settled. */
        if (t.state == PICCO_SC_SCRATCHING &&
            t.revealed == (uint16_t)((1u << PICCO_SC_PANELS) - 1u))
            return 0;
    }
    *g = t;
    return 1;
}
