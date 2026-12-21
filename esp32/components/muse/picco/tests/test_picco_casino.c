/* Host tests for picco_casino.h: Blackjack hand values (soft/hard),
 * dealer stands soft 17, payouts (3:2 BJ, double, split), split
 * aces one card, bankroll math + refill, save roundtrip. */
#include <stdio.h>
#include <string.h>
#include "../picco_casino.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* Card id: suit*13 + rank-1 (rank 1=A .. 13=K), like picco_sol.h. */
#define C(r) ((r) - 1)            /* spades */
#define CD(r) (13 + (r) - 1)      /* diamonds */
#define CH(r) (26 + (r) - 1)      /* hearts */
#define CC(r) (39 + (r) - 1)      /* clubs */

/* Rig the shoe: deal() draws deck[pos++]; player, dealer, player,
 * dealer, then hits in order. */
static void rig(picco_bj_t *g, const uint8_t *cards, int n)
{
    for (int i = 0; i < 52; i++) g->deck[i] = (uint8_t)i;
    memcpy(g->deck, cards, (size_t)n);
    g->pos = 0;
}

static picco_bj_t fresh(int32_t bankroll)
{
    picco_bj_t g;
    picco_bj_init(&g, 12345);
    g.bankroll = bankroll;
    return g;
}

int main(void)
{
    /* Hand values: soft/hard aces, faces, bust. */
    { uint8_t h[] = {C(1), C(13)}; CHECK(picco_bj_value(h, 2) == 21);
      CHECK(picco_bj_soft(h, 2)); CHECK(picco_bj_is_bj(h, 2)); }
    { uint8_t h[] = {C(1), C(6)}; CHECK(picco_bj_value(h, 2) == 17);
      CHECK(picco_bj_soft(h, 2)); }
    { uint8_t h[] = {C(1), C(6), C(10)}; CHECK(picco_bj_value(h, 3) == 17);
      CHECK(!picco_bj_soft(h, 3)); }
    { uint8_t h[] = {C(1), CD(1), C(9)}; CHECK(picco_bj_value(h, 3) == 21);
      CHECK(picco_bj_soft(h, 3)); }
    { uint8_t h[] = {C(10), C(11), C(5)}; CHECK(picco_bj_value(h, 3) == 25); }
    { uint8_t h[] = {C(1), C(1), CD(1), C(8)}; CHECK(picco_bj_value(h, 4) == 21); }
    { uint8_t h[] = {C(7), C(7), C(7)}; CHECK(picco_bj_value(h, 3) == 21);
      CHECK(!picco_bj_is_bj(h, 3)); }

    /* Betting: chips stack, cannot exceed bankroll, clear, deal
     * deducts. */
    {
        picco_bj_t g = fresh(100);
        CHECK(!picco_bj_deal(&g));              /* no bet yet */
        CHECK(picco_bj_add_chip(&g, 25));
        CHECK(picco_bj_add_chip(&g, 50));
        CHECK(g.bet == 75);
        CHECK(!picco_bj_add_chip(&g, 50));      /* 125 > 100 */
        CHECK(picco_bj_add_chip(&g, 25));
        CHECK(g.bet == 100);
        picco_bj_clear_bet(&g);
        CHECK(g.bet == 0);
        CHECK(picco_bj_add_chip(&g, 10));
        uint8_t cards[] = {C(10), C(9), C(8), C(7), C(2)}; /* 18 vs 16+2 */
        rig(&g, cards, 5);
        CHECK(picco_bj_deal(&g));
        CHECK(g.bankroll == 90);                /* bet deducted */
        CHECK(g.state == PICCO_BJ_PLAYING);
        CHECK(!picco_bj_add_chip(&g, 10));      /* no betting mid-hand */
        CHECK(picco_bj_stand(&g));              /* dealer 16 draws rigged 2 */
        CHECK(g.state == PICCO_BJ_DONE);
        CHECK(g.bankroll == 100);               /* dealer 18, push: stake back */
        CHECK(g.last_net == 0);
        CHECK(g.hands == 1 && g.pushes == 1);
    }

    /* Blackjack pays 3:2 immediately; dealer BJ pushes it. */
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 100);
        uint8_t cards[] = {C(1), C(9), C(13), C(7)};
        rig(&g, cards, 4);
        CHECK(picco_bj_deal(&g));
        CHECK(g.state == PICCO_BJ_DONE);
        CHECK(g.bankroll == 1150);              /* +150 */
        CHECK(g.last_net == 150 && g.blackjacks == 1 && g.wins == 1);
    }
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 100);
        uint8_t cards[] = {C(1), CD(1), C(13), CD(13)};
        rig(&g, cards, 4);
        CHECK(picco_bj_deal(&g));
        CHECK(g.state == PICCO_BJ_DONE);
        CHECK(g.bankroll == 1000);              /* both BJ: push */
        CHECK(g.pushes == 1);
    }
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 100);
        uint8_t cards[] = {C(10), CD(1), C(9), CD(13)};
        rig(&g, cards, 4);
        CHECK(picco_bj_deal(&g));
        CHECK(g.state == PICCO_BJ_DONE);        /* dealer BJ ends it */
        CHECK(g.bankroll == 900 && g.losses == 1);
    }

    /* Dealer stands on soft 17, hits soft 16 / hard 16. */
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(10), C(1), C(8), C(6), C(5)}; /* 18 vs A6 */
        rig(&g, cards, 5);
        picco_bj_deal(&g);
        picco_bj_stand(&g);
        CHECK(g.dn == 2);                       /* stood on soft 17 */
        CHECK(g.bankroll == 1050);              /* 18 beats 17 */
    }
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(10), C(1), C(8), C(5), C(5)}; /* 18 vs A5+5 */
        rig(&g, cards, 5);
        picco_bj_deal(&g);
        picco_bj_stand(&g);
        CHECK(g.dn == 3);                       /* hit soft 16 -> 21 */
        CHECK(g.bankroll == 950);
    }

    /* Hit to 21 auto-stands; bust loses at once, dealer no draw. */
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(5), C(10), C(6), C(7), C(10)}; /* 11+10 */
        rig(&g, cards, 5);
        picco_bj_deal(&g);
        CHECK(picco_bj_hit(&g));
        CHECK(g.state == PICCO_BJ_DONE);        /* 21 vs 17 */
        CHECK(g.bankroll == 1050);
    }
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(10), C(6), C(9), C(10), C(5)}; /* 19+5 bust */
        rig(&g, cards, 5);
        picco_bj_deal(&g);
        CHECK(picco_bj_hit(&g));
        CHECK(g.state == PICCO_BJ_DONE);
        CHECK(g.dn == 2 && g.bankroll == 950 && g.losses == 1);
    }

    /* Double: extra bet deducted, exactly one card, pays double. */
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(5), C(10), C(6), C(7), C(10)}; /* 11 dbl -> 21 */
        rig(&g, cards, 5);
        picco_bj_deal(&g);
        CHECK(g.bankroll == 950);
        CHECK(picco_bj_can_double(&g));
        CHECK(picco_bj_double(&g));
        CHECK(g.state == PICCO_BJ_DONE);
        CHECK(g.bankroll == 1100);              /* -50 -50 +200 */
        CHECK(g.last_net == 100);
    }
    {
        picco_bj_t g = fresh(60);               /* cannot cover double */
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(5), C(10), C(6), C(7)};
        rig(&g, cards, 4);
        picco_bj_deal(&g);
        CHECK(!picco_bj_can_double(&g));
        CHECK(!picco_bj_double(&g));
        CHECK(g.state == PICCO_BJ_PLAYING);
    }
    {
        picco_bj_t g = fresh(1000);             /* no double after hit */
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(2), C(10), C(3), C(7), C(2)};
        rig(&g, cards, 5);
        picco_bj_deal(&g);
        picco_bj_hit(&g);
        CHECK(!picco_bj_can_double(&g));
    }

    /* Split 8s: second bet, play both hands, settle both. */
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 50);
        /* P 8, D 10, P 8, D 7 | split draws 3 (11), 10 (18);
         * double hand1 draws 10 -> 21. Dealer 17 stands. */
        uint8_t cards[] = {C(8), C(10), CD(8), C(7), C(3), C(10), C(10)};
        rig(&g, cards, 7);
        picco_bj_deal(&g);
        CHECK(picco_bj_can_split(&g));
        CHECK(picco_bj_split(&g));
        CHECK(g.bankroll == 900);               /* two bets down */
        CHECK(g.nhands == 2 && g.active == 0);
        CHECK(picco_bj_value(g.hand[0], g.n[0]) == 11);
        CHECK(picco_bj_value(g.hand[1], g.n[1]) == 18);
        CHECK(picco_bj_double(&g));             /* DAS allowed */
        CHECK(g.active == 1 && g.state == PICCO_BJ_PLAYING);
        CHECK(picco_bj_stand(&g));
        CHECK(g.state == PICCO_BJ_DONE);
        /* hand1 doubled 100 win +200 back, hand2 50 win +100 back */
        CHECK(g.bankroll == 1150);
        CHECK(g.last_net == 150 && g.wins == 2 && g.hands == 1);
    }
    {
        picco_bj_t g = fresh(1000);             /* split 21 is not BJ */
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(1), C(10), CD(1), C(7), C(13), C(9)};
        rig(&g, cards, 6);
        picco_bj_deal(&g);
        CHECK(picco_bj_split(&g));
        /* Split aces: one card each, both auto-stand, hand done. */
        CHECK(g.state == PICCO_BJ_DONE);
        CHECK(g.n[0] == 2 && g.n[1] == 2);
        CHECK(!picco_bj_hit(&g));
        /* 21 and 20 vs 17: each pays 1:1, no 3:2 */
        CHECK(g.bankroll == 1100);
        CHECK(g.blackjacks == 0 && g.wins == 2);
    }
    {
        picco_bj_t g = fresh(1000);             /* no split non-pair */
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(8), C(10), C(9), C(7)};
        rig(&g, cards, 4);
        picco_bj_deal(&g);
        CHECK(!picco_bj_can_split(&g));
        CHECK(!picco_bj_split(&g));
    }
    {
        picco_bj_t g = fresh(60);               /* cannot cover split */
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(8), C(10), CD(8), C(7)};
        rig(&g, cards, 4);
        picco_bj_deal(&g);
        CHECK(!picco_bj_can_split(&g));
    }

    /* Refill only when broke (< min chip) and not mid-hand. */
    {
        picco_bj_t g = fresh(5);
        CHECK(picco_bj_can_refill(&g));
        CHECK(picco_bj_refill(&g));
        CHECK(g.bankroll == PICCO_CASINO_START && g.refills == 1);
        CHECK(!picco_bj_can_refill(&g));
        CHECK(!picco_bj_refill(&g));
    }

    /* Again: same bet re-dealt from DONE when affordable. */
    {
        picco_bj_t g = fresh(1000);
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(10), C(10), C(9), C(7)};
        rig(&g, cards, 4);
        picco_bj_deal(&g);
        picco_bj_stand(&g);                     /* 19 vs 17 win */
        CHECK(g.bankroll == 1050);
        rig(&g, cards, 4);
        CHECK(picco_bj_again(&g));
        CHECK(g.state == PICCO_BJ_PLAYING && g.bankroll == 1000);
        CHECK(g.hand_bet[0] == 50 && g.last_bet == 50);
    }

    /* Save roundtrip mid-hand (split, doubled) + corruption. */
    {
        picco_bj_t g = fresh(777);
        picco_bj_add_chip(&g, 50);
        uint8_t cards[] = {C(8), C(10), CD(8), C(7), C(3), C(10), C(10)};
        rig(&g, cards, 7);
        picco_bj_deal(&g);
        picco_bj_split(&g);
        picco_bj_double(&g);                    /* now on hand 2 */
        uint8_t buf[PICCO_BJ_SAVE_MAX];
        int len = picco_bj_pack(&g, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_BJ_SAVE_MAX);
        picco_bj_t h;
        memset(&h, 0xAA, sizeof(h));
        CHECK(picco_bj_unpack(&h, buf, len));
        CHECK(h.bankroll == g.bankroll && h.state == PICCO_BJ_PLAYING);
        CHECK(h.nhands == 2 && h.active == 1);
        CHECK(h.n[0] == 3 && h.n[1] == 2 && h.dn == 2);
        CHECK(h.hand_bet[0] == 100 && h.hand_bet[1] == 50);
        CHECK(h.pos == g.pos && h.rng == g.rng);
        CHECK(memcmp(h.deck, g.deck, 52) == 0);
        CHECK(h.hands == g.hands);
        /* Resumed hand finishes identically. */
        CHECK(picco_bj_stand(&h));
        CHECK(h.bankroll == 777 - 150 + 300);
        buf[10] ^= 0xFF;                        /* corrupt */
        CHECK(!picco_bj_unpack(&h, buf, len));
        CHECK(!picco_bj_unpack(&h, buf, len - 1));
        CHECK(!picco_bj_unpack(&h, buf, 0));
    }

    /* Shoe sanity over many auto hands: cards unique per deck,
     * bankroll never negative, stats add up. */
    {
        picco_bj_t g;
        picco_bj_init(&g, 999);
        for (int i = 0; i < 300; i++) {
            if (picco_bj_can_refill(&g)) picco_bj_refill(&g);
            if (!picco_bj_add_chip(&g, 10)) break;
            if (!picco_bj_deal(&g)) break;
            int guard = 0;
            while (g.state == PICCO_BJ_PLAYING && guard++ < 30) {
                if (picco_bj_value(g.hand[g.active], g.n[g.active]) < 17)
                    picco_bj_hit(&g);
                else
                    picco_bj_stand(&g);
            }
            CHECK(g.state == PICCO_BJ_DONE);
            CHECK(g.bankroll >= 0);
            picco_bj_new_bet(&g);
        }
        CHECK(g.hands >= 250);
        CHECK(g.wins + g.losses + g.pushes >= g.hands);
    }

    /* ─── Video Poker: Jacks or Better ───────────────────────── */
    /* Hand evaluation: every category, wheel, low pair pays nil. */
    { uint8_t h[] = {C(10),C(11),C(12),C(13),C(1)};
      CHECK(picco_vp_eval(h) == PICCO_VP_ROYAL); }
    { uint8_t h[] = {C(9),C(10),C(11),C(12),C(13)};
      CHECK(picco_vp_eval(h) == PICCO_VP_STRAIGHT_FLUSH); }
    { uint8_t h[] = {C(1),C(2),C(3),C(4),C(5)};   /* wheel SF */
      CHECK(picco_vp_eval(h) == PICCO_VP_STRAIGHT_FLUSH); }
    { uint8_t h[] = {C(7),CD(7),CH(7),CC(7),C(2)};
      CHECK(picco_vp_eval(h) == PICCO_VP_QUADS); }
    { uint8_t h[] = {C(7),CD(7),CH(7),C(2),CD(2)};
      CHECK(picco_vp_eval(h) == PICCO_VP_FULL_HOUSE); }
    { uint8_t h[] = {C(2),C(5),C(7),C(9),C(13)};
      CHECK(picco_vp_eval(h) == PICCO_VP_FLUSH); }
    { uint8_t h[] = {C(5),CD(6),CH(7),CC(8),C(9)};
      CHECK(picco_vp_eval(h) == PICCO_VP_STRAIGHT); }
    { uint8_t h[] = {C(1),CD(2),CH(3),CC(4),C(5)}; /* wheel */
      CHECK(picco_vp_eval(h) == PICCO_VP_STRAIGHT); }
    { uint8_t h[] = {C(10),CD(11),CH(12),CC(13),C(1)};
      CHECK(picco_vp_eval(h) == PICCO_VP_STRAIGHT); }
    { uint8_t h[] = {C(7),CD(7),CH(7),C(2),CD(9)};
      CHECK(picco_vp_eval(h) == PICCO_VP_TRIPS); }
    { uint8_t h[] = {C(7),CD(7),CH(2),CC(2),C(9)};
      CHECK(picco_vp_eval(h) == PICCO_VP_TWO_PAIR); }
    { uint8_t h[] = {C(11),CD(11),CH(2),CC(5),C(9)};
      CHECK(picco_vp_eval(h) == PICCO_VP_JACKS); }
    { uint8_t h[] = {C(1),CD(1),CH(2),CC(5),C(9)};
      CHECK(picco_vp_eval(h) == PICCO_VP_JACKS); }
    { uint8_t h[] = {C(10),CD(10),CH(2),CC(5),C(9)};
      CHECK(picco_vp_eval(h) == PICCO_VP_NONE); }  /* tens don't pay */
    { uint8_t h[] = {C(2),CD(5),CH(7),CC(9),C(13)};
      CHECK(picco_vp_eval(h) == PICCO_VP_NONE); }

    /* Paytable multipliers, royal bonus only at max bet. */
    CHECK(picco_vp_mult(PICCO_VP_NONE, 0) == 0);
    CHECK(picco_vp_mult(PICCO_VP_JACKS, 0) == 1);
    CHECK(picco_vp_mult(PICCO_VP_TWO_PAIR, 0) == 2);
    CHECK(picco_vp_mult(PICCO_VP_TRIPS, 0) == 3);
    CHECK(picco_vp_mult(PICCO_VP_STRAIGHT, 0) == 4);
    CHECK(picco_vp_mult(PICCO_VP_FLUSH, 0) == 6);
    CHECK(picco_vp_mult(PICCO_VP_FULL_HOUSE, 0) == 9);
    CHECK(picco_vp_mult(PICCO_VP_QUADS, 0) == 25);
    CHECK(picco_vp_mult(PICCO_VP_STRAIGHT_FLUSH, 0) == 50);
    CHECK(picco_vp_mult(PICCO_VP_ROYAL, 0) == 250);
    CHECK(picco_vp_mult(PICCO_VP_ROYAL, 1) == 800);
    CHECK(picco_vp_mult(PICCO_VP_QUADS, 1) == 25);

    /* Betting: chips stack to the 500 cap, max bet, clear. */
    {
        picco_vp_t g; picco_vp_init(&g, 4242); g.bankroll = 1000;
        CHECK(!picco_vp_deal(&g));               /* no bet yet */
        CHECK(picco_vp_add_chip(&g, 100));
        CHECK(picco_vp_add_chip(&g, 100));
        CHECK(picco_vp_add_chip(&g, 100));
        CHECK(picco_vp_add_chip(&g, 100));
        CHECK(picco_vp_add_chip(&g, 100));
        CHECK(g.bet == PICCO_VP_MAX_BET);
        CHECK(!picco_vp_add_chip(&g, 10));       /* cap */
        picco_vp_clear_bet(&g);
        CHECK(g.bet == 0 && !g.max_bet);
        CHECK(picco_vp_set_max_bet(&g));
        CHECK(g.bet == PICCO_VP_MAX_BET && g.max_bet);
        picco_vp_clear_bet(&g);
        g.bankroll = 120;                        /* all-in max */
        CHECK(picco_vp_set_max_bet(&g));
        CHECK(g.bet == 120 && g.max_bet);
        CHECK(!picco_vp_add_chip(&g, 10));       /* nothing left */
    }

    /* Deal/hold/draw: held cards stay, drawn cards come from the
     * same deck (no duplicates), payout credited, net tracked. */
    {
        picco_vp_t g; picco_vp_init(&g, 777); g.bankroll = 1000;
        picco_vp_add_chip(&g, 50);
        /* deal() shuffles a fresh deck every hand (machine style). */
        CHECK(picco_vp_deal(&g));
        CHECK(g.bankroll == 950 && g.stake == 50);
        CHECK(g.state == PICCO_VP_HOLD && g.hold_mask == 0);
        CHECK(!picco_vp_add_chip(&g, 10));       /* no betting mid-hand */
        uint8_t dealt[5]; memcpy(dealt, g.hand, 5);
        CHECK(picco_vp_toggle_hold(&g, 0));
        CHECK(picco_vp_toggle_hold(&g, 2));
        CHECK(g.hold_mask == 0x05);
        CHECK(picco_vp_toggle_hold(&g, 2));      /* un-hold */
        CHECK(g.hold_mask == 0x01);
        CHECK(!picco_vp_toggle_hold(&g, 5));
        CHECK(!picco_vp_toggle_hold(&g, -1));
        CHECK(picco_vp_draw(&g));
        CHECK(g.state == PICCO_VP_DONE);
        CHECK(g.hand[0] == dealt[0]);            /* held card kept */
        for (int i = 0; i < 5; i++)
            for (int j = i + 1; j < 5; j++)
                CHECK(g.hand[i] != g.hand[j]);   /* no duplicates */
        int cat = picco_vp_eval(g.hand);
        CHECK(g.last_cat == cat);
        CHECK(g.last_payout == 50 * picco_vp_mult(cat, 0));
        CHECK(g.bankroll == 950 + g.last_payout);
        CHECK(g.last_net == g.last_payout - 50);
        CHECK(g.hands == 1);
        CHECK(!picco_vp_draw(&g));               /* no second draw */
        CHECK(!picco_vp_toggle_hold(&g, 0));
    }

    /* Deterministic payout: hold all five of a dealt royal. The
     * deal shuffles, so force the hand + state directly. */
    {
        picco_vp_t g; picco_vp_init(&g, 31337); g.bankroll = 500;
        CHECK(picco_vp_set_max_bet(&g));
        CHECK(picco_vp_deal(&g));
        CHECK(g.bankroll == 0 && g.max_bet);
        uint8_t royal[] = {C(10),C(11),C(12),C(13),C(1)};
        memcpy(g.hand, royal, 5);
        for (int i = 0; i < 5; i++) picco_vp_toggle_hold(&g, i);
        CHECK(picco_vp_draw(&g));
        CHECK(g.last_cat == PICCO_VP_ROYAL);
        CHECK(g.last_payout == 500 * 800);       /* max-bet royal */
        CHECK(g.bankroll == 400000);
        CHECK(g.royals == 1 && g.wins == 1);
        CHECK(g.best_win == 500 * 800 - 500);
    }
    {
        picco_vp_t g; picco_vp_init(&g, 222); g.bankroll = 1000;
        picco_vp_add_chip(&g, 25);
        picco_vp_deal(&g);
        uint8_t jacks[] = {C(12),CD(12),CH(2),CC(5),C(9)};
        memcpy(g.hand, jacks, 5);
        for (int i = 0; i < 5; i++) picco_vp_toggle_hold(&g, i);
        picco_vp_draw(&g);
        CHECK(g.last_payout == 25);              /* pair pays 1x: stake back */
        CHECK(g.bankroll == 1000 && g.last_net == 0);
        CHECK(g.wins == 1);                      /* paid hand counts a win */
    }

    {   /* Bankroll saturates instead of overflowing on a royal. */
        picco_vp_t g; picco_vp_init(&g, 606); g.bankroll = 2147483000;
        picco_vp_set_max_bet(&g);
        picco_vp_deal(&g);
        uint8_t royal[] = {C(10),C(11),C(12),C(13),C(1)};
        memcpy(g.hand, royal, 5);
        for (int i = 0; i < 5; i++) picco_vp_toggle_hold(&g, i);
        picco_vp_draw(&g);
        CHECK(g.bankroll == 2147483647);
    }

    /* Again repeats bet (+max flag); refill only when broke. */
    {
        picco_vp_t g; picco_vp_init(&g, 99); g.bankroll = 1000;
        picco_vp_add_chip(&g, 50);
        picco_vp_deal(&g);
        picco_vp_draw(&g);                       /* draw all five */
        int32_t bank = g.bankroll;
        CHECK(picco_vp_again(&g));
        CHECK(g.state == PICCO_VP_HOLD && g.stake == 50);
        CHECK(g.bankroll == bank - 50);
        picco_vp_draw(&g);
        picco_vp_new_bet(&g);
        CHECK(g.state == PICCO_VP_BETTING && g.bet == 0);
        CHECK(!picco_vp_can_refill(&g));
        g.bankroll = 5;
        CHECK(picco_vp_can_refill(&g));
        CHECK(picco_vp_refill(&g));
        CHECK(g.bankroll == PICCO_CASINO_START && g.refills == 1);
    }

    /* Save roundtrip mid-hold + corruption; resumed draw matches. */
    {
        picco_vp_t g; picco_vp_init(&g, 5150); g.bankroll = 800;
        picco_vp_add_chip(&g, 100);
        picco_vp_deal(&g);
        picco_vp_toggle_hold(&g, 1);
        picco_vp_toggle_hold(&g, 3);
        uint8_t buf[PICCO_VP_SAVE_MAX];
        int len = picco_vp_pack(&g, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_VP_SAVE_MAX);
        picco_vp_t h; memset(&h, 0xAA, sizeof(h));
        CHECK(picco_vp_unpack(&h, buf, len));
        CHECK(h.bankroll == 700 && h.stake == 100);
        CHECK(h.state == PICCO_VP_HOLD && h.hold_mask == 0x0A);
        CHECK(memcmp(h.hand, g.hand, 5) == 0);
        CHECK(memcmp(h.deck, g.deck, 52) == 0 && h.pos == g.pos);
        CHECK(picco_vp_draw(&g) && picco_vp_draw(&h));
        CHECK(memcmp(h.hand, g.hand, 5) == 0);
        CHECK(h.bankroll == g.bankroll);
        buf[12] ^= 0xFF;
        CHECK(!picco_vp_unpack(&h, buf, len));
        CHECK(!picco_vp_unpack(&h, buf, len - 1));
        CHECK(!picco_vp_unpack(&h, buf, 0));
    }

    /* Many auto hands: bankroll never negative, stats add up,
     * every final hand has five distinct cards. */
    {
        picco_vp_t g; picco_vp_init(&g, 2026);
        for (int i = 0; i < 400; i++) {
            if (picco_vp_can_refill(&g)) picco_vp_refill(&g);
            if (!picco_vp_add_chip(&g, 10)) break;
            if (!picco_vp_deal(&g)) break;
            /* Hold any pair-or-better cards crudely: hold all if
             * already paying, else hold high cards. */
            if (picco_vp_eval(g.hand) != PICCO_VP_NONE) {
                for (int k = 0; k < 5; k++) picco_vp_toggle_hold(&g, k);
            } else {
                for (int k = 0; k < 5; k++)
                    if (picco_bj_rank(g.hand[k]) == 1 ||
                        picco_bj_rank(g.hand[k]) >= 11)
                        picco_vp_toggle_hold(&g, k);
            }
            CHECK(picco_vp_draw(&g));
            for (int a = 0; a < 5; a++)
                for (int b = a + 1; b < 5; b++)
                    CHECK(g.hand[a] != g.hand[b]);
            CHECK(g.bankroll >= 0);
            picco_vp_new_bet(&g);
        }
        CHECK(g.hands >= 350);
        CHECK(g.wins + g.losses == g.hands);
    }

    /* ─── Texas Hold'em ─────────────────────────────────────────── */
    /* 7-card evaluation: categories and kickers. */
    {
        uint8_t sf[] = {C(10), C(11), C(12), C(13), C(1), CD(2), CH(3)};
        uint8_t quads[] = {C(1), CD(1), CH(1), CC(1), C(13), CD(2), CH(3)};
        uint8_t fh[] = {C(13), CD(13), CH(13), C(2), CD(2), CH(5), CC(7)};
        uint8_t fh2[] = {C(12), CD(12), CH(12), C(1), CD(1), CH(5), CC(7)};
        uint8_t flush[] = {C(1), C(11), C(8), C(5), C(3), CD(13), CH(2)};
        uint8_t flush2[] = {CD(13), CD(11), CD(8), CD(5), CD(3), C(1), CH(2)};
        uint8_t straight[] = {C(9), CD(10), CH(11), CC(12), C(13), CD(2), CH(3)};
        uint8_t wheel[] = {C(1), CD(2), CH(3), CC(4), C(5), CD(13), CH(12)};
        uint8_t six[] = {C(2), CD(3), CH(4), CC(5), C(6), CD(13), CH(12)};
        uint8_t trips[] = {C(9), CD(9), CH(9), C(13), CD(5), CH(3), CC(2)};
        uint8_t twop[] = {C(13), CD(13), C(9), CD(9), CH(5), CC(3), CD(2)};
        uint8_t twop2[] = {C(13), CD(13), C(9), CD(9), CH(4), CC(3), CD(2)};
        uint8_t pairk[] = {C(1), CD(1), C(13), CD(9), CH(5), CC(3), CD(2)};
        uint8_t pairq[] = {C(1), CD(1), C(12), CD(9), CH(5), CC(3), CD(2)};
        uint8_t high[] = {C(1), CD(13), CH(9), CC(7), C(5), CD(3), CH(2)};
        CHECK(picco_he_eval_cat(picco_he_eval(sf, 7)) == 8);
        CHECK(picco_he_eval_cat(picco_he_eval(quads, 7)) == 7);
        CHECK(picco_he_eval_cat(picco_he_eval(fh, 7)) == 6);
        CHECK(picco_he_eval(fh, 7) > picco_he_eval(fh2, 7)); /* trip rank first */
        CHECK(picco_he_eval_cat(picco_he_eval(flush, 7)) == 5);
        CHECK(picco_he_eval(flush, 7) > picco_he_eval(flush2, 7));
        CHECK(picco_he_eval_cat(picco_he_eval(straight, 7)) == 4);
        CHECK(picco_he_eval(wheel, 7) < picco_he_eval(six, 7));
        CHECK(picco_he_eval_cat(picco_he_eval(trips, 7)) == 3);
        CHECK(picco_he_eval_cat(picco_he_eval(twop, 7)) == 2);
        CHECK(picco_he_eval(twop, 7) > picco_he_eval(twop2, 7)); /* kicker */
        CHECK(picco_he_eval_cat(picco_he_eval(pairk, 7)) == 1);
        CHECK(picco_he_eval(pairk, 7) > picco_he_eval(pairq, 7)); /* kicker */
        CHECK(picco_he_eval_cat(picco_he_eval(high, 7)) == 0);
        CHECK(picco_he_eval(sf, 7) > picco_he_eval(quads, 7));
        CHECK(picco_he_eval(quads, 7) > picco_he_eval(fh, 7));
    }

    /* Buy-in from shared bankroll, blinds, BB option, streets. */
    {
        picco_he_t g; picco_he_init(&g, 777);
        CHECK(g.bankroll == 1000 && g.stack[0] == 0);
        CHECK(!picco_he_deal(&g));               /* no stack yet */
        CHECK(picco_he_buyin(&g));
        CHECK(g.bankroll == 500 && g.stack[0] == 500);
        CHECK(picco_he_deal(&g));
        CHECK(g.button == 0 && g.bet[1] == 5 && g.bet[2] == 10);
        CHECK(g.to_act == 3 && picco_he_pot(&g) == 15);
        CHECK(picco_he_to_call(&g, 3) == 10);
        CHECK(!picco_he_act(&g, 0, PICCO_HE_CALL, 0));   /* not your turn */
        CHECK(picco_he_act(&g, 3, PICCO_HE_CALL, 0));
        CHECK(picco_he_act(&g, 0, PICCO_HE_CALL, 0));
        CHECK(picco_he_act(&g, 1, PICCO_HE_CALL, 0));    /* completes SB */
        CHECK(g.street == 0 && g.to_act == 2);           /* BB option */
        CHECK(picco_he_act(&g, 2, PICCO_HE_CHECK, 0));
        CHECK(g.street == 1 && g.nboard == 3 && g.to_act == 1);
        CHECK(picco_he_pot(&g) == 40);
        for (int s = 0; s < 3; s++) {                    /* check it down */
            for (int i = 0; i < 4; i++)
                CHECK(picco_he_act(&g, g.to_act, PICCO_HE_CHECK, 0));
        }
        CHECK(g.state == PICCO_HE_DONE && g.nboard == 5);
        int32_t won = 0, stacks = 0;
        for (int i = 0; i < 4; i++) { won += g.winnings[i]; stacks += g.stack[i]; }
        CHECK(won == 40);                                /* whole pot paid */
        CHECK(stacks == 2000);                           /* chips conserved */
        CHECK(g.hands == 1);
        /* Cash out returns the stack to the shared bankroll. */
        int32_t bank = g.bankroll, st = g.stack[0];
        CHECK(picco_he_cashout(&g));
        CHECK(g.stack[0] == 0 && g.bankroll == bank + st);
    }

    /* Raise reopens action; min-raise enforced. */
    {
        picco_he_t g; picco_he_init(&g, 31); picco_he_buyin(&g);
        picco_he_deal(&g);
        CHECK(!picco_he_act(&g, 3, PICCO_HE_RAISE, 15));  /* below min raise */
        CHECK(picco_he_act(&g, 3, PICCO_HE_RAISE, 30));
        CHECK(g.current_bet == 30 && g.min_raise == 20);
        CHECK(picco_he_min_raise_to(&g) == 50);
        CHECK(picco_he_act(&g, 0, PICCO_HE_CALL, 0));
        CHECK(picco_he_act(&g, 1, PICCO_HE_FOLD, 0));
        CHECK(g.street == 0 && g.to_act == 2);            /* still to act */
        CHECK(picco_he_act(&g, 2, PICCO_HE_CALL, 0));
        CHECK(g.street == 1 && g.nboard == 3);            /* round closed */
        CHECK(picco_he_pot(&g) == 95);
    }

    /* Side pots: short all-in wins main only, next best takes side. */
    {
        picco_he_t g; picco_he_init(&g, 9); picco_he_buyin(&g);
        g.stack[0] = 50;
        picco_he_deal(&g);
        g.hole[0][0] = C(1); g.hole[0][1] = CD(1);       /* AA */
        g.hole[1][0] = C(13); g.hole[1][1] = CD(13);     /* KK */
        g.hole[3][0] = C(12); g.hole[3][1] = CD(12);     /* QQ */
        uint8_t board[] = {C(2), CD(7), CH(9), CC(11), C(3)};
        memcpy(&g.deck[g.pos], board, 5);
        CHECK(picco_he_act(&g, 3, PICCO_HE_RAISE, 200));
        CHECK(picco_he_act(&g, 0, PICCO_HE_CALL, 0));    /* all-in for 50 */
        CHECK(g.stack[0] == 0 && g.committed[0] == 50);
        CHECK(picco_he_act(&g, 1, PICCO_HE_CALL, 0));
        CHECK(picco_he_act(&g, 2, PICCO_HE_FOLD, 0));
        CHECK(g.street == 1);
        for (int s = 0; s < 3; s++) {
            CHECK(picco_he_act(&g, 1, PICCO_HE_CHECK, 0));
            CHECK(picco_he_act(&g, 3, PICCO_HE_CHECK, 0));
        }
        CHECK(g.state == PICCO_HE_DONE && g.showdown);
        CHECK(g.winnings[0] == 160);   /* 40 + 120 main pot slices */
        CHECK(g.winnings[1] == 300);   /* side pot */
        CHECK(g.winnings[3] == 0 && g.winnings[2] == 0);
        CHECK(g.last_net == 110);
    }

    /* All-in runout: board deals itself to the river. */
    {
        picco_he_t g; picco_he_init(&g, 4); picco_he_buyin(&g);
        g.stack[0] = 30;
        picco_he_deal(&g);
        CHECK(picco_he_act(&g, 3, PICCO_HE_RAISE, 500)); /* AI all-in */
        CHECK(picco_he_act(&g, 0, PICCO_HE_CALL, 0));    /* human all-in */
        CHECK(picco_he_act(&g, 1, PICCO_HE_FOLD, 0));
        CHECK(picco_he_act(&g, 2, PICCO_HE_FOLD, 0));
        CHECK(g.state == PICCO_HE_DONE && g.nboard == 5);
        int32_t won = 0;
        for (int i = 0; i < 4; i++) won += g.winnings[i];
        CHECK(won == 30 + 500 + 5 + 10);
    }

    /* Split pot with odd chip to first winner left of button. */
    {
        picco_he_t g; picco_he_init(&g, 2); picco_he_buyin(&g);
        picco_he_deal(&g);
        uint8_t board[] = {C(9), CD(10), CH(11), CC(12), C(13)};
        memcpy(g.board, board, 5); g.nboard = 5;
        g.hole[0][0] = C(2); g.hole[0][1] = CD(3);
        g.hole[1][0] = CH(2); g.hole[1][1] = CC(3);
        g.folded[2] = 1; g.folded[3] = 1;
        g.committed[0] = 25; g.committed[1] = 25;
        g.committed[2] = 5; g.committed[3] = 0;
        picco_he_award(&g);
        CHECK(g.winnings[0] + g.winnings[1] == 55);
        CHECK(g.winnings[1] == 28 && g.winnings[0] == 27); /* SB first */
    }

    /* AI: trash folds to a big raise, aces never fold (all seats). */
    for (int p = 1; p <= 3; p++) {
        for (uint32_t seed = 1; seed <= 20; seed++) {
            picco_he_t g; picco_he_init(&g, seed * 131 + (uint32_t)p);
            picco_he_buyin(&g); picco_he_deal(&g);
            g.to_act = (int8_t)p; g.current_bet = 100;
            g.bet[p] = 0; g.committed[0] = 100;
            g.hole[p][0] = C(7); g.hole[p][1] = CD(2);   /* 7-2 offsuit */
            int a = picco_he_ai_act(&g);
            if (p < 3) CHECK(a == PICCO_HE_FOLD);
            else CHECK(a == PICCO_HE_FOLD || a == PICCO_HE_CALL);
            picco_he_t h; picco_he_init(&h, seed * 977 + (uint32_t)p);
            picco_he_buyin(&h); picco_he_deal(&h);
            h.to_act = (int8_t)p; h.current_bet = 100;
            h.bet[p] = 0; h.committed[0] = 100;
            h.hole[p][0] = C(1); h.hole[p][1] = CD(1);   /* AA */
            a = picco_he_ai_act(&h);
            CHECK(a == PICCO_HE_CALL || a == PICCO_HE_RAISE);
        }
    }

    /* Save roundtrip mid-hand; resumed hand plays identically. */
    {
        picco_he_t g; picco_he_init(&g, 4242); picco_he_buyin(&g);
        picco_he_deal(&g);
        picco_he_act(&g, 3, PICCO_HE_RAISE, 40);
        uint8_t buf[PICCO_HE_SAVE_MAX];
        int len = picco_he_pack(&g, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_HE_SAVE_MAX);
        picco_he_t h; memset(&h, 0xAA, sizeof(h));
        CHECK(picco_he_unpack(&h, buf, len));
        CHECK(h.bankroll == g.bankroll && h.stack[0] == g.stack[0]);
        CHECK(h.to_act == 0 && h.current_bet == 40 && h.button == 0);
        CHECK(memcmp(h.hole, g.hole, sizeof(g.hole)) == 0);
        CHECK(memcmp(h.deck, g.deck, 52) == 0 && h.pos == g.pos);
        CHECK(picco_he_act(&g, 0, PICCO_HE_CALL, 0));
        CHECK(picco_he_act(&h, 0, PICCO_HE_CALL, 0));
        CHECK(h.stack[0] == g.stack[0] && h.to_act == g.to_act);
        buf[20] ^= 0xFF;
        CHECK(!picco_he_unpack(&h, buf, len));
        CHECK(!picco_he_unpack(&h, buf, len - 1));
    }

    /* Many auto hands: conservation, no negative stacks, terminates. */
    {
        picco_he_t g; picco_he_init(&g, 20261221);
        picco_he_buyin(&g);
        for (int hand = 0; hand < 200; hand++) {
            if (g.stack[0] < 10) {
                if (!picco_he_buyin(&g)) {
                    if (picco_he_can_refill(&g)) picco_he_refill(&g);
                    picco_he_buyin(&g);
                }
            }
            if (!picco_he_deal(&g)) break;
            int32_t total = 0;
            for (int i = 0; i < 4; i++) total += g.stack[i] + g.committed[i];
            int guard = 0;
            while (g.state == PICCO_HE_BETTING && guard++ < 300) {
                if (g.to_act == 0) {
                    int32_t tc = picco_he_to_call(&g, 0);
                    if (tc == 0) picco_he_act(&g, 0, PICCO_HE_CHECK, 0);
                    else if (tc <= 30) picco_he_act(&g, 0, PICCO_HE_CALL, 0);
                    else picco_he_act(&g, 0, PICCO_HE_FOLD, 0);
                } else {
                    CHECK(picco_he_ai_act(&g) >= 0);
                }
            }
            CHECK(g.state == PICCO_HE_DONE);
            int32_t after = 0;
            for (int i = 0; i < 4; i++) {
                CHECK(g.stack[i] >= 0);
                after += g.stack[i];
            }
            CHECK(after == total);
        }
        CHECK(g.hands >= 190);
    }

    /* ─── Slots ─── */
    {
        /* Paytable combos (x stake, stake included). */
        CHECK(picco_sl_mult(0,0,0) == 5);      /* 3 cherry */
        CHECK(picco_sl_mult(1,1,1) == 8);      /* 3 ink */
        CHECK(picco_sl_mult(2,2,2) == 12);     /* 3 book */
        CHECK(picco_sl_mult(3,3,3) == 20);     /* 3 manga */
        CHECK(picco_sl_mult(4,4,4) == 50);     /* 3 star */
        CHECK(picco_sl_mult(5,5,5) == 250);    /* 3 bell */
        CHECK(picco_sl_mult(6,6,6) == 2500);   /* 3 dash jackpot */
        CHECK(picco_sl_mult(0,0,1) == 1);      /* any pair pushes */
        CHECK(picco_sl_mult(0,1,0) == 1);
        CHECK(picco_sl_mult(1,0,0) == 1);
        CHECK(picco_sl_mult(0,1,2) == 0);
        CHECK(picco_sl_mult(6,6,0) == 1);      /* pair of dash: push */
        CHECK(picco_sl_near_miss(6,6,0));
        CHECK(picco_sl_near_miss(5,0,5));
        CHECK(!picco_sl_near_miss(0,0,1));
        CHECK(!picco_sl_near_miss(6,6,6));

        /* Exact RTP from weights must sit in 92..96%. */
        {
            double rtp = 0;
            for (int a = 0; a < 7; a++)
            for (int b = 0; b < 7; b++)
            for (int c = 0; c < 7; c++)
                rtp += (double)picco_sl_weight(a) * picco_sl_weight(b) *
                       picco_sl_weight(c) / 32768.0 *
                       picco_sl_mult(a, b, c);
            CHECK(rtp > 0.92 && rtp < 0.96);
        }

        /* Bet / spin / settle math. */
        picco_sl_t g; picco_sl_init(&g, 777);
        CHECK(g.bankroll == PICCO_CASINO_START);
        CHECK(!picco_sl_spin(&g));             /* no bet yet */
        CHECK(picco_sl_add_chip(&g, 25));
        CHECK(picco_sl_add_chip(&g, 25));
        CHECK(g.bet == 50);
        CHECK(picco_sl_spin(&g));
        CHECK(g.bankroll == PICCO_CASINO_START - 50);
        CHECK(g.state == PICCO_SL_SPINNING);
        CHECK(!picco_sl_spin(&g));             /* busy */
        int32_t expect = 50 * picco_sl_mult(g.reel[0], g.reel[1],
                                             g.reel[2]);
        CHECK(picco_sl_settle(&g));
        CHECK(g.last_payout == expect);
        CHECK(g.last_net == expect - 50);
        CHECK(g.bankroll == PICCO_CASINO_START - 50 + expect);
        CHECK(g.spins == 1 && g.wagered == 50 && g.returned == expect);
        CHECK(!picco_sl_settle(&g));           /* settle once */
        /* Again re-bets the same stake. */
        if (g.bankroll >= 50) {
            int32_t before = g.bankroll;
            CHECK(picco_sl_again(&g));
            CHECK(g.bankroll == before - 50 && g.stake == 50);
            CHECK(picco_sl_settle(&g));
        }
        /* Max bet cap + clear. */
        picco_sl_t m; picco_sl_init(&m, 5);
        CHECK(picco_sl_add_chip(&m, 100));
        CHECK(!picco_sl_add_chip(&m, 10));
        picco_sl_clear_bet(&m);
        CHECK(m.bet == 0);
        CHECK(picco_sl_set_max_bet(&m) && m.bet == PICCO_SL_MAX_BET);
        /* Refill only when broke. */
        CHECK(!picco_sl_refill(&m));
        m.bankroll = 5; m.bet = 0;
        CHECK(picco_sl_can_refill(&m) && picco_sl_refill(&m));
        CHECK(m.bankroll == PICCO_CASINO_START && m.refills == 1);

        /* Save roundtrip mid-spin: settle after resume pays once. */
        picco_sl_t s2; picco_sl_init(&s2, 31337);
        picco_sl_add_chip(&s2, 100);
        CHECK(picco_sl_spin(&s2));
        uint8_t buf[PICCO_SL_SAVE_MAX];
        int len = picco_sl_pack(&s2, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_SL_SAVE_MAX);
        picco_sl_t h; memset(&h, 0xAA, sizeof(h));
        CHECK(picco_sl_unpack(&h, buf, len));
        CHECK(h.state == PICCO_SL_SPINNING && h.stake == 100);
        CHECK(memcmp(h.reel, s2.reel, 3) == 0);
        CHECK(picco_sl_settle(&h));
        CHECK(h.bankroll == s2.bankroll + h.last_payout);
        buf[10] ^= 0xFF;
        CHECK(!picco_sl_unpack(&h, buf, len));
        CHECK(!picco_sl_unpack(&h, buf, len - 1));

        /* Simulation: 200k spins, RTP + symbol distribution sane. */
        picco_sl_t sim; picco_sl_init(&sim, 20261221);
        sim.bankroll = 2000000000;
        long counts[7] = {0};
        for (int i = 0; i < 200000; i++) {
            sim.bet = 10;
            if (!picco_sl_spin(&sim)) { CHECK(0); break; }
            for (int r = 0; r < 3; r++) counts[sim.reel[r]]++;
            picco_sl_settle(&sim);
        }
        double sim_rtp = (double)sim.returned / (double)sim.wagered;
        CHECK(sim_rtp > 0.88 && sim_rtp < 0.99);
        for (int s3 = 0; s3 < 7; s3++) {
            double want = picco_sl_weight(s3) / 32.0;
            double got = counts[s3] / 600000.0;
            CHECK(got > want - 0.01 && got < want + 0.01);
        }
    }


    /* ─── Roulette: European single-zero ─── */
    {
        /* Wheel order + colours: 37 pockets, 18 red / 18 black / 0. */
        static const int WHEEL[37] = {0,32,15,19,4,21,2,25,17,34,6,27,
            13,36,11,30,8,23,10,5,24,16,33,1,20,14,31,9,22,18,29,7,
            28,12,35,3,26};
        int reds = 0, blacks = 0, seen[37] = {0};
        for (int i = 0; i < 37; i++) {
            CHECK(picco_ro_wheel(i) == WHEEL[i]);
            CHECK(!seen[WHEEL[i]]); seen[WHEEL[i]] = 1;
            if (picco_ro_is_red(WHEEL[i])) reds++;
            else if (WHEEL[i] != 0) blacks++;
        }
        CHECK(reds == 18 && blacks == 18);
        CHECK(!picco_ro_is_red(0));
        CHECK(picco_ro_is_red(1) && picco_ro_is_red(36));
        CHECK(!picco_ro_is_red(2) && !picco_ro_is_red(35));
        CHECK(picco_ro_wheel(-1) == -1 && picco_ro_wheel(37) == -1);

        /* Settlement, return incl. stake: straight 36, dozen/col 3,
         * even-money 2. Zero kills every outside bet. */
        CHECK(picco_ro_bet_return(PICCO_RO_STRAIGHT, 17, 10, 17) == 360);
        CHECK(picco_ro_bet_return(PICCO_RO_STRAIGHT, 0, 10, 0) == 360);
        CHECK(picco_ro_bet_return(PICCO_RO_STRAIGHT, 17, 10, 18) == 0);
        CHECK(picco_ro_bet_return(PICCO_RO_RED, 0, 25, 1) == 50);
        CHECK(picco_ro_bet_return(PICCO_RO_RED, 0, 25, 2) == 0);
        CHECK(picco_ro_bet_return(PICCO_RO_BLACK, 0, 25, 2) == 50);
        CHECK(picco_ro_bet_return(PICCO_RO_EVEN, 0, 25, 36) == 50);
        CHECK(picco_ro_bet_return(PICCO_RO_ODD, 0, 25, 35) == 50);
        CHECK(picco_ro_bet_return(PICCO_RO_LOW, 0, 25, 18) == 50);
        CHECK(picco_ro_bet_return(PICCO_RO_HIGH, 0, 25, 19) == 50);
        CHECK(picco_ro_bet_return(PICCO_RO_DOZEN1, 0, 10, 12) == 30);
        CHECK(picco_ro_bet_return(PICCO_RO_DOZEN2, 0, 10, 24) == 30);
        CHECK(picco_ro_bet_return(PICCO_RO_DOZEN3, 0, 10, 25) == 30);
        CHECK(picco_ro_bet_return(PICCO_RO_DOZEN3, 0, 10, 24) == 0);
        CHECK(picco_ro_bet_return(PICCO_RO_COL1, 0, 10, 34) == 30);
        CHECK(picco_ro_bet_return(PICCO_RO_COL2, 0, 10, 35) == 30);
        CHECK(picco_ro_bet_return(PICCO_RO_COL3, 0, 10, 36) == 30);
        CHECK(picco_ro_bet_return(PICCO_RO_COL3, 0, 10, 35) == 0);
        for (int t = PICCO_RO_RED; t <= PICCO_RO_COL3; t++)
            CHECK(picco_ro_bet_return(t, 0, 10, 0) == 0);

        /* Multiple bets merge, total, undo, clear, bankroll gate. */
        picco_ro_t g; picco_ro_init(&g, 4242);
        CHECK(g.bankroll == PICCO_CASINO_START);
        CHECK(!picco_ro_spin(&g));              /* no bets */
        CHECK(picco_ro_add_bet(&g, PICCO_RO_RED, 0, 25));
        CHECK(picco_ro_add_bet(&g, PICCO_RO_RED, 0, 25));
        CHECK(g.nbets == 1 && picco_ro_total(&g) == 50);
        CHECK(picco_ro_add_bet(&g, PICCO_RO_STRAIGHT, 17, 10));
        CHECK(g.nbets == 2 && picco_ro_total(&g) == 60);
        CHECK(!picco_ro_add_bet(&g, PICCO_RO_STRAIGHT, 37, 10));
        CHECK(!picco_ro_add_bet(&g, PICCO_RO_RED, 0, 0));
        CHECK(picco_ro_undo(&g));               /* straight bet off */
        CHECK(g.nbets == 1 && picco_ro_total(&g) == 50);
        CHECK(picco_ro_add_bet(&g, PICCO_RO_DOZEN2, 0, 10));
        picco_ro_clear(&g);
        CHECK(g.nbets == 0 && picco_ro_total(&g) == 0);
        CHECK(!picco_ro_undo(&g));
        g.bankroll = 30;
        CHECK(!picco_ro_add_bet(&g, PICCO_RO_RED, 0, 50));
        CHECK(picco_ro_add_bet(&g, PICCO_RO_RED, 0, 25));
        CHECK(!picco_ro_add_bet(&g, PICCO_RO_BLACK, 0, 10));

        /* Spin deducts once, settle pays once, repeat re-bets. */
        picco_ro_init(&g, 99);
        picco_ro_add_bet(&g, PICCO_RO_RED, 0, 50);
        picco_ro_add_bet(&g, PICCO_RO_STRAIGHT, 7, 10);
        CHECK(picco_ro_spin(&g));
        CHECK(g.bankroll == PICCO_CASINO_START - 60);
        CHECK(g.state == PICCO_RO_SPINNING && g.result >= 0 &&
              g.result <= 36);
        CHECK(!picco_ro_spin(&g));
        CHECK(!picco_ro_add_bet(&g, PICCO_RO_BLACK, 0, 10));
        int32_t expect = picco_ro_bet_return(PICCO_RO_RED, 0, 50,
                                             g.result) +
                         picco_ro_bet_return(PICCO_RO_STRAIGHT, 7, 10,
                                             g.result);
        int32_t first_result = g.result;
        CHECK(picco_ro_settle(&g));
        CHECK(g.last_payout == expect);
        CHECK(g.last_net == expect - 60);
        CHECK(g.bankroll == PICCO_CASINO_START - 60 + expect);
        CHECK(g.spins == 1 && g.wagered == 60 &&
              g.returned == expect);
        CHECK(g.nhist == 1 && g.history[0] == first_result);
        CHECK(!picco_ro_settle(&g));            /* settle once */
        CHECK(g.nbets == 2);                    /* kept for repeat */
        if (g.bankroll >= 60) {
            int32_t before = g.bankroll;
            CHECK(picco_ro_spin(&g));           /* repeat */
            CHECK(g.bankroll == before - 60);
            CHECK(picco_ro_settle(&g));
            CHECK(g.nhist == 2 && g.history[1] == first_result);
        }
        /* Refill only when broke. */
        CHECK(!picco_ro_refill(&g));
        picco_ro_clear(&g);
        g.bankroll = 5;
        CHECK(picco_ro_can_refill(&g) && picco_ro_refill(&g));
        CHECK(g.bankroll == PICCO_CASINO_START && g.refills == 1);

        /* Save roundtrip mid-spin + staged bets; corrupt rejected. */
        picco_ro_t s2; picco_ro_init(&s2, 31337);
        s2.chip_idx = 3;
        picco_ro_add_bet(&s2, PICCO_RO_BLACK, 0, 50);
        picco_ro_add_bet(&s2, PICCO_RO_STRAIGHT, 0, 10);
        CHECK(picco_ro_spin(&s2));
        uint8_t buf[PICCO_RO_SAVE_MAX];
        int len = picco_ro_pack(&s2, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_RO_SAVE_MAX);
        picco_ro_t h; memset(&h, 0xAA, sizeof(h));
        CHECK(picco_ro_unpack(&h, buf, len));
        CHECK(h.state == PICCO_RO_SPINNING && h.nbets == 2 &&
              h.chip_idx == 3 && h.result == s2.result);
        CHECK(picco_ro_total(&h) == 60);
        CHECK(picco_ro_settle(&h));
        CHECK(h.bankroll == s2.bankroll + h.last_payout);
        buf[12] ^= 0xFF;
        CHECK(!picco_ro_unpack(&h, buf, len));
        CHECK(!picco_ro_unpack(&h, buf, len - 1));

        /* Simulation: 100k spins, red return ~ 36/37 of stake. */
        picco_ro_t sim; picco_ro_init(&sim, 20261221);
        sim.bankroll = 2000000000;
        picco_ro_add_bet(&sim, PICCO_RO_RED, 0, 10);
        for (int i = 0; i < 100000; i++) {
            if (!picco_ro_spin(&sim)) { CHECK(0); break; }
            picco_ro_settle(&sim);
        }
        double rtp = (double)sim.returned / (double)sim.wagered;
        CHECK(rtp > 0.94 && rtp < 1.0);
        CHECK(sim.nhist == PICCO_RO_HIST);
    }



    /* ─── Baccarat ─── */
    {
        /* Card values: ace 1, 2-9 face, 10/J/Q/K zero, mod 10. */
        CHECK(picco_ba_card_value(C(1)) == 1);
        CHECK(picco_ba_card_value(C(9)) == 9);
        CHECK(picco_ba_card_value(C(10)) == 0);
        CHECK(picco_ba_card_value(C(11)) == 0);
        CHECK(picco_ba_card_value(C(13)) == 0);
        { uint8_t h[] = {C(9), C(8)}; CHECK(picco_ba_value(h, 2) == 7); }
        { uint8_t h[] = {C(13), C(8)}; CHECK(picco_ba_value(h, 2) == 8); }
        { uint8_t h[] = {C(5), C(5), C(5)}; CHECK(picco_ba_value(h, 3) == 5); }
        { uint8_t h[] = {C(1), C(1)}; CHECK(picco_ba_value(h, 2) == 2); }

        /* Player tableau: draw 0-5, stand 6-7 (8/9 natural handled
         * before any draw). */
        for (int t = 0; t <= 5; t++) CHECK(picco_ba_player_draws(t));
        CHECK(!picco_ba_player_draws(6));
        CHECK(!picco_ba_player_draws(7));

        /* Banker tableau when Player stands: draw 0-5, stand 6-7. */
        for (int t = 0; t <= 5; t++)
            CHECK(picco_ba_banker_draws(t, 0, -1));
        CHECK(!picco_ba_banker_draws(6, 0, -1));
        CHECK(!picco_ba_banker_draws(7, 0, -1));

        /* Banker tableau vs Player third card value v:
         * 0,1,2 always draw; 3 draws unless v=8; 4 draws v 2-7;
         * 5 draws v 4-7; 6 draws v 6-7; 7 stands. */
        for (int v = 0; v <= 9; v++) {
            CHECK(picco_ba_banker_draws(0, 1, v));
            CHECK(picco_ba_banker_draws(1, 1, v));
            CHECK(picco_ba_banker_draws(2, 1, v));
            CHECK(picco_ba_banker_draws(3, 1, v) == (v != 8));
            CHECK(picco_ba_banker_draws(4, 1, v) == (v >= 2 && v <= 7));
            CHECK(picco_ba_banker_draws(5, 1, v) == (v >= 4 && v <= 7));
            CHECK(picco_ba_banker_draws(6, 1, v) == (v == 6 || v == 7));
            CHECK(!picco_ba_banker_draws(7, 1, v));
        }

        /* Outcomes + payouts. */
        CHECK(picco_ba_outcome(9, 8) == PICCO_BA_PLAYER);
        CHECK(picco_ba_outcome(8, 9) == PICCO_BA_BANKER);
        CHECK(picco_ba_outcome(7, 7) == PICCO_BA_TIE);
        { int carry = 0;
          CHECK(picco_ba_bet_return(PICCO_BA_PLAYER, 50,
                                    PICCO_BA_PLAYER, &carry) == 100);
          CHECK(picco_ba_bet_return(PICCO_BA_PLAYER, 50,
                                    PICCO_BA_BANKER, &carry) == 0);
          CHECK(picco_ba_bet_return(PICCO_BA_PLAYER, 50,
                                    PICCO_BA_TIE, &carry) == 50);
          CHECK(picco_ba_bet_return(PICCO_BA_BANKER, 50,
                                    PICCO_BA_TIE, &carry) == 50);
          CHECK(picco_ba_bet_return(PICCO_BA_TIE, 10,
                                    PICCO_BA_TIE, &carry) == 90);
          CHECK(picco_ba_bet_return(PICCO_BA_TIE, 10,
                                    PICCO_BA_PLAYER, &carry) == 0);
          CHECK(carry == 0); }
        /* Banker commission 5%, exact via twentieths carry:
         * bet 10 wins -> 0.5 due, charged 0, carry 10/20;
         * next bet 10 wins -> 1.0 due total, charged 1. */
        { int carry = 0;
          CHECK(picco_ba_bet_return(PICCO_BA_BANKER, 10,
                                    PICCO_BA_BANKER, &carry) == 20);
          CHECK(carry == 10);
          CHECK(picco_ba_bet_return(PICCO_BA_BANKER, 10,
                                    PICCO_BA_BANKER, &carry) == 19);
          CHECK(carry == 0); }
        { int carry = 0;   /* bet 100: commission exactly 5 */
          CHECK(picco_ba_bet_return(PICCO_BA_BANKER, 100,
                                    PICCO_BA_BANKER, &carry) == 195);
          CHECK(carry == 0); }
        { int carry = 0;   /* bet 25: 1.25 due, charged 1 */
          CHECK(picco_ba_bet_return(PICCO_BA_BANKER, 25,
                                    PICCO_BA_BANKER, &carry) == 49);
          CHECK(carry == 5); }

        /* Betting flow: stage, undo, clear, min bet, deal deducts. */
        picco_ba_t g; picco_ba_init(&g, 777);
        g.bankroll = 200;
        CHECK(!picco_ba_deal(&g));                 /* no bet */
        CHECK(picco_ba_add_bet(&g, PICCO_BA_PLAYER, 5));
        CHECK(!picco_ba_deal(&g));                 /* under min 10 */
        CHECK(picco_ba_add_bet(&g, PICCO_BA_BANKER, 25));
        CHECK(picco_ba_total(&g) == 30);
        CHECK(!picco_ba_add_bet(&g, PICCO_BA_TIE, 1000));
        CHECK(picco_ba_undo(&g));                  /* banker 25 off */
        CHECK(picco_ba_total(&g) == 5);
        CHECK(picco_ba_add_bet(&g, PICCO_BA_TIE, 10));
        CHECK(picco_ba_deal(&g));
        CHECK(g.state == PICCO_BA_DEALING);
        CHECK(g.bankroll == 185);
        CHECK(g.pn >= 2 && g.pn <= 3 && g.bn >= 2 && g.bn <= 3);
        CHECK(!picco_ba_deal(&g));                 /* already dealing */
        CHECK(!picco_ba_add_bet(&g, PICCO_BA_PLAYER, 10));
        int32_t before = g.bankroll;
        CHECK(picco_ba_settle(&g));
        CHECK(g.state == PICCO_BA_DONE);
        CHECK(g.bankroll == before + g.last_payout);
        CHECK(g.last_net == g.last_payout - 15);
        CHECK(g.nhist == 1 && g.history[0] == g.outcome);
        CHECK(!picco_ba_settle(&g));               /* settles once */
        /* Bets stay for AGAIN; deal repeats same felt. */
        CHECK(picco_ba_total(&g) == 15);
        CHECK(picco_ba_deal(&g));
        CHECK(picco_ba_settle(&g));
        CHECK(g.hands == 2 && g.nhist == 2);
        picco_ba_clear(&g);
        CHECK(picco_ba_total(&g) == 0);

        /* Rigged shoe: naturals stop all drawing.
         * Deal order P,B,P,B: P 9+K=9 natural, B 5+2=7. */
        picco_ba_t n; picco_ba_init(&n, 42);
        n.bankroll = 500;
        { uint8_t rigged[] = {C(9), C(5), C(13), C(2), C(3), C(3)};
          memcpy(n.deck, rigged, sizeof(rigged)); n.pos = 0; }
        picco_ba_add_bet(&n, PICCO_BA_PLAYER, 50);
        CHECK(picco_ba_deal(&n));
        CHECK(n.pn == 2 && n.bn == 2);             /* natural: no draws */
        CHECK(n.outcome == PICCO_BA_PLAYER);
        CHECK(picco_ba_settle(&n));
        CHECK(n.bankroll == 550 && n.last_net == 50);

        /* Rigged tableau: P 2+3=5 draws 8 (total 3); B 3+K=3 vs
         * third-card 8 stands. Player 3 beats Banker 3? tie. */
        picco_ba_t tb; picco_ba_init(&tb, 43);
        tb.bankroll = 500;
        { uint8_t rigged[] = {C(2), C(3), C(3), C(13), C(8), C(9)};
          memcpy(tb.deck, rigged, sizeof(rigged)); tb.pos = 0; }
        picco_ba_add_bet(&tb, PICCO_BA_TIE, 10);
        CHECK(picco_ba_deal(&tb));
        CHECK(tb.pn == 3 && tb.bn == 2);
        CHECK(tb.outcome == PICCO_BA_TIE);
        CHECK(picco_ba_settle(&tb));
        CHECK(tb.bankroll == 580);                 /* 500-10+90 */

        /* Banker third card: P 6+K=6 stands; B 2+3=5 draws 4 -> 9. */
        picco_ba_t bk; picco_ba_init(&bk, 44);
        bk.bankroll = 500;
        { uint8_t rigged[] = {C(6), C(2), C(13), C(3), C(4)};
          memcpy(bk.deck, rigged, sizeof(rigged)); bk.pos = 0; }
        picco_ba_add_bet(&bk, PICCO_BA_BANKER, 100);
        CHECK(picco_ba_deal(&bk));
        CHECK(bk.pn == 2 && bk.bn == 3);
        CHECK(bk.outcome == PICCO_BA_BANKER);
        CHECK(picco_ba_settle(&bk));
        CHECK(bk.bankroll == 595);                 /* 500-100+195 */

        /* Refill only when broke. */
        picco_ba_t r; picco_ba_init(&r, 45);
        CHECK(!picco_ba_refill(&r));
        r.bankroll = 5;
        CHECK(picco_ba_can_refill(&r));
        CHECK(picco_ba_refill(&r));
        CHECK(r.bankroll == PICCO_CASINO_START && r.refills == 1);

        /* Save roundtrip mid-deal: shoe regenerates, settles once. */
        picco_ba_t s2; picco_ba_init(&s2, 31337);
        s2.chip_idx = 2;
        picco_ba_add_bet(&s2, PICCO_BA_BANKER, 25);
        picco_ba_add_bet(&s2, PICCO_BA_TIE, 10);
        CHECK(picco_ba_deal(&s2));
        uint8_t buf[PICCO_BA_SAVE_MAX];
        int len = picco_ba_pack(&s2, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_BA_SAVE_MAX);
        picco_ba_t h; memset(&h, 0xAA, sizeof(h));
        CHECK(picco_ba_unpack(&h, buf, len));
        CHECK(h.state == PICCO_BA_DEALING && h.chip_idx == 2);
        CHECK(h.pos == s2.pos && h.outcome == s2.outcome);
        CHECK(memcmp(h.deck, s2.deck, sizeof(h.deck)) == 0);
        CHECK(picco_ba_total(&h) == 35);
        CHECK(picco_ba_settle(&h));
        CHECK(h.bankroll == s2.bankroll + h.last_payout);
        buf[12] ^= 0xFF;
        CHECK(!picco_ba_unpack(&h, buf, len));
        CHECK(!picco_ba_unpack(&h, buf, len - 1));

        /* Simulation: 100k hands betting Banker 10; return ratio
         * near published ~98.94% (commission carry exact). */
        picco_ba_t sim; picco_ba_init(&sim, 20261221);
        sim.bankroll = 2000000000;
        picco_ba_add_bet(&sim, PICCO_BA_BANKER, 10);
        for (int i = 0; i < 100000; i++) {
            if (!picco_ba_deal(&sim)) { CHECK(0); break; }
            picco_ba_settle(&sim);
        }
        double rtp = (double)sim.returned / (double)sim.wagered;
        CHECK(rtp > 0.975 && rtp < 1.0);
        CHECK(sim.nhist == PICCO_BA_HIST);
        /* Outcome mix sanity: banker > player > tie. */
        CHECK(sim.banker_wins > sim.player_wins);
        CHECK(sim.player_wins > sim.ties);
        CHECK(sim.player_wins + sim.banker_wins + sim.ties == 100000);
    }



    /* ─── Craps ──────────────────────────────────────────────── */
    {
        /* Pure helpers: points, odds, field. */
        CHECK(picco_cr_is_point(4) && picco_cr_is_point(5) &&
              picco_cr_is_point(6) && picco_cr_is_point(8) &&
              picco_cr_is_point(9) && picco_cr_is_point(10));
        CHECK(!picco_cr_is_point(2) && !picco_cr_is_point(7) &&
              !picco_cr_is_point(11) && !picco_cr_is_point(12));
        CHECK(picco_cr_max_odds_mult(4) == 3 &&
              picco_cr_max_odds_mult(10) == 3);
        CHECK(picco_cr_max_odds_mult(5) == 4 &&
              picco_cr_max_odds_mult(9) == 4);
        CHECK(picco_cr_max_odds_mult(6) == 5 &&
              picco_cr_max_odds_mult(8) == 5);
        { int n, d; picco_cr_true_odds(4, &n, &d);
          CHECK(n == 2 && d == 1); }
        { int n, d; picco_cr_true_odds(5, &n, &d);
          CHECK(n == 3 && d == 2); }
        { int n, d; picco_cr_true_odds(6, &n, &d);
          CHECK(n == 6 && d == 5); }
        { int n, d; picco_cr_true_odds(8, &n, &d);
          CHECK(n == 6 && d == 5); }
        { int n, d; picco_cr_true_odds(9, &n, &d);
          CHECK(n == 3 && d == 2); }
        { int n, d; picco_cr_true_odds(10, &n, &d);
          CHECK(n == 2 && d == 1); }
        CHECK(picco_cr_field_mult(2) == 2);
        CHECK(picco_cr_field_mult(12) == 3);
        CHECK(picco_cr_field_mult(3) == 1 &&
              picco_cr_field_mult(4) == 1 &&
              picco_cr_field_mult(9) == 1 &&
              picco_cr_field_mult(10) == 1 &&
              picco_cr_field_mult(11) == 1);
        CHECK(picco_cr_field_mult(5) == -1 &&
              picco_cr_field_mult(6) == -1 &&
              picco_cr_field_mult(7) == -1 &&
              picco_cr_field_mult(8) == -1);

        /* Come-out natural: pass wins, don't loses, field loses. */
        picco_cr_t g; picco_cr_init(&g, 777);
        CHECK(g.bankroll == PICCO_CASINO_START && g.point == 0);
        CHECK(!picco_cr_roll(&g));               /* no bets */
        CHECK(picco_cr_add_bet(&g, PICCO_CR_PASS, 25));
        CHECK(picco_cr_add_bet(&g, PICCO_CR_DONT, 10));
        CHECK(picco_cr_add_bet(&g, PICCO_CR_FIELD, 10));
        CHECK(g.bankroll == 955 && picco_cr_total(&g) == 45);
        CHECK(!picco_cr_add_bet(&g, PICCO_CR_ODDS, 10)); /* no point */
        g.dice[0] = 3; g.dice[1] = 4; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));
        CHECK(g.bankroll == 1005);   /* 955 + 50 pass return */
        CHECK(picco_cr_total(&g) == 0 && g.point == 0);
        CHECK(g.last_net == 5);      /* +25 -10 -10 */
        CHECK(g.naturals == 1 && g.rolls == 1);

        /* Come-out craps 2: pass loses, don't wins, field 2:1. */
        picco_cr_init(&g, 778);
        picco_cr_add_bet(&g, PICCO_CR_PASS, 10);
        picco_cr_add_bet(&g, PICCO_CR_DONT, 10);
        picco_cr_add_bet(&g, PICCO_CR_FIELD, 10);
        g.dice[0] = 1; g.dice[1] = 1; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));
        CHECK(g.bankroll == 1020);   /* 970 + 20 + 30 */
        CHECK(g.last_net == 20 && g.craps == 1);

        /* Bar 12: pass loses, don't pushes (stake back), field 3:1. */
        picco_cr_init(&g, 779);
        picco_cr_add_bet(&g, PICCO_CR_PASS, 10);
        picco_cr_add_bet(&g, PICCO_CR_DONT, 10);
        picco_cr_add_bet(&g, PICCO_CR_FIELD, 10);
        g.dice[0] = 6; g.dice[1] = 6; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));
        CHECK(g.bankroll == 1020);   /* 970 + 10 push + 40 field */
        CHECK(g.last_net == 20);

        /* Point established, odds capped 3-4-5x, point made. */
        picco_cr_init(&g, 780);
        picco_cr_add_bet(&g, PICCO_CR_PASS, 10);
        g.dice[0] = 2; g.dice[1] = 2; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));
        CHECK(g.point == 4 && g.pass == 10);
        CHECK(!picco_cr_add_bet(&g, PICCO_CR_PASS, 10)); /* contract */
        CHECK(!picco_cr_add_bet(&g, PICCO_CR_DONT, 10));
        CHECK(picco_cr_add_bet(&g, PICCO_CR_ODDS, 25));
        CHECK(!picco_cr_add_bet(&g, PICCO_CR_ODDS, 10)); /* 35 > 3x10 */
        CHECK(picco_cr_add_bet(&g, PICCO_CR_ODDS, 5));   /* exactly 30 */
        g.dice[0] = 1; g.dice[1] = 3; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));
        /* 1000-10-30 + pass 20 + odds stake 30 + profit 60 */
        CHECK(g.bankroll == 1070 && g.point == 0);
        CHECK(g.points_made == 1 && g.last_net == 70);

        /* Seven-out: pass+odds+place lose, don't+lay win. */
        picco_cr_init(&g, 781);
        picco_cr_add_bet(&g, PICCO_CR_PASS, 10);
        picco_cr_add_bet(&g, PICCO_CR_DONT, 10);
        g.dice[0] = 3; g.dice[1] = 3; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));
        CHECK(g.point == 6);
        CHECK(picco_cr_add_bet(&g, PICCO_CR_ODDS, 50));  /* 5x */
        CHECK(picco_cr_add_bet(&g, PICCO_CR_LAY, 50));
        CHECK(picco_cr_add_bet(&g, PICCO_CR_PLACE6, 12));
        CHECK(picco_cr_add_bet(&g, PICCO_CR_PLACE8, 12));
        g.dice[0] = 3; g.dice[1] = 4; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));
        /* staked 144; back: don't 20 + lay 50 + lay profit 50*5/6
         * = 41 (carry 40/60) => 1000-144+111 = 967 */
        CHECK(g.bankroll == 967 && g.point == 0);
        CHECK(g.seven_outs == 1);
        CHECK(picco_cr_total(&g) == 0);

        /* Place 6 wins 7:6 and stays up; off on come-out. */
        picco_cr_init(&g, 782);
        picco_cr_add_bet(&g, PICCO_CR_PLACE6, 12);
        picco_cr_add_bet(&g, PICCO_CR_PASS, 10);
        g.dice[0] = 3; g.dice[1] = 3; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));       /* come-out 6: place off */
        CHECK(g.point == 6 && g.bankroll == 978);
        g.dice[0] = 2; g.dice[1] = 4; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));       /* point made + place wins */
        /* 978 + pass 20 + place profit 14; place stake stays */
        CHECK(g.bankroll == 1012 && g.place6 == 12);
        CHECK(g.last_net == 24);
        /* Come-out seven: place off, survives. */
        picco_cr_add_bet(&g, PICCO_CR_PASS, 10);
        g.dice[0] = 3; g.dice[1] = 4; g.state = PICCO_CR_ROLLING;
        CHECK(picco_cr_settle(&g));
        CHECK(g.place6 == 12 && g.bankroll == 1022);

        /* Odds profit exact per point (via settle, pass 10). */
        { static const int pts[6] = {4, 5, 6, 8, 9, 10};
          static const int prof[6] = {20, 15, 12, 12, 15, 20};
          for (int i = 0; i < 6; i++) {
              picco_cr_t o; picco_cr_init(&o, 900 + i);
              picco_cr_add_bet(&o, PICCO_CR_PASS, 10);
              o.point = (int8_t)pts[i];
              CHECK(picco_cr_add_bet(&o, PICCO_CR_ODDS, 10));
              o.dice[0] = (uint8_t)(pts[i] / 2);
              o.dice[1] = (uint8_t)(pts[i] - pts[i] / 2);
              o.state = PICCO_CR_ROLLING;
              CHECK(picco_cr_settle(&o));
              CHECK(o.last_net == 10 + prof[i]);
          } }

        /* Undo / clear respect the pass contract. */
        picco_cr_init(&g, 783);
        picco_cr_add_bet(&g, PICCO_CR_PASS, 25);
        picco_cr_add_bet(&g, PICCO_CR_FIELD, 10);
        CHECK(picco_cr_undo(&g));
        CHECK(g.field == 0 && g.bankroll == 975);
        g.point = 8;
        picco_cr_add_bet(&g, PICCO_CR_PLACE8, 12);
        picco_cr_clear(&g);               /* place off, pass stays */
        CHECK(g.pass == 25 && g.place8 == 0);
        CHECK(g.bankroll == 975);
        g.point = 0;
        picco_cr_clear(&g);
        CHECK(g.pass == 0 && g.bankroll == 1000);

        /* Refill only when broke with nothing on the felt. */
        picco_cr_init(&g, 784);
        CHECK(!picco_cr_refill(&g));
        g.bankroll = 5;
        CHECK(picco_cr_can_refill(&g));
        CHECK(picco_cr_refill(&g));
        CHECK(g.bankroll == PICCO_CASINO_START && g.refills == 1);

        /* Save roundtrip mid-point + mid-roll. */
        picco_cr_t s2; picco_cr_init(&s2, 4242);
        s2.chip_idx = 3;
        picco_cr_add_bet(&s2, PICCO_CR_PASS, 25);
        s2.point = 9;
        picco_cr_add_bet(&s2, PICCO_CR_ODDS, 50);
        picco_cr_add_bet(&s2, PICCO_CR_PLACE6, 12);
        CHECK(picco_cr_roll(&s2));
        CHECK(s2.state == PICCO_CR_ROLLING);
        uint8_t buf[PICCO_CR_SAVE_MAX];
        int len = picco_cr_pack(&s2, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_CR_SAVE_MAX);
        picco_cr_t h; memset(&h, 0xAA, sizeof(h));
        CHECK(picco_cr_unpack(&h, buf, len));
        CHECK(h.point == 9 && h.pass == 25 && h.odds == 50 &&
              h.place6 == 12 && h.chip_idx == 3);
        CHECK(h.state == PICCO_CR_ROLLING &&
              h.dice[0] == s2.dice[0] && h.dice[1] == s2.dice[1]);
        CHECK(h.bankroll == s2.bankroll);
        CHECK(picco_cr_settle(&h));
        buf[10] ^= 0xFF;
        CHECK(!picco_cr_unpack(&h, buf, len));
        CHECK(!picco_cr_unpack(&h, buf, len - 1));

        /* Simulation: pass 10 every come-out, RTP ~98.6%. */
        picco_cr_t sim; picco_cr_init(&sim, 20261221);
        sim.bankroll = 2000000000;
        for (int i = 0; i < 200000; i++) {
            if (sim.point == 0 && sim.pass == 0)
                picco_cr_add_bet(&sim, PICCO_CR_PASS, 10);
            if (!picco_cr_roll(&sim)) { CHECK(0); break; }
            picco_cr_settle(&sim);
        }
        double rtp = (double)sim.returned / (double)sim.wagered;
        CHECK(rtp > 0.975 && rtp < 0.995);
        CHECK(sim.nhist == PICCO_CR_HIST);
        CHECK(sim.points_made > 0 && sim.seven_outs > 0);
    }


    /* Keno: picks, draw, paytable, bet math, save, RTP. */
    {
        picco_kn_t g; picco_kn_init(&g, 777);
        CHECK(g.bankroll == PICCO_CASINO_START && g.npicks == 0);
        CHECK(picco_kn_toggle(&g, 7) == 1 && g.npicks == 1);
        CHECK(picco_kn_toggle(&g, 7) == 0 && g.npicks == 0);
        CHECK(picco_kn_toggle(&g, 0) < 0);
        CHECK(picco_kn_toggle(&g, 81) < 0);
        for (int n = 1; n <= 10; n++)
            CHECK(picco_kn_toggle(&g, n) == 1);
        CHECK(g.npicks == 10);
        CHECK(picco_kn_toggle(&g, 11) < 0);      /* full */
        CHECK(picco_kn_is_picked(&g, 5));
        picco_kn_clear_picks(&g);
        CHECK(g.npicks == 0 && !picco_kn_is_picked(&g, 5));
        CHECK(picco_kn_quick(&g, 6));
        CHECK(g.npicks == 6);
        for (int i = 0; i < g.npicks; i++) {
            CHECK(g.picks[i] >= 1 && g.picks[i] <= 80);
            for (int j = i + 1; j < g.npicks; j++)
                CHECK(g.picks[i] != g.picks[j]);
        }
        CHECK(!picco_kn_quick(&g, 0));
        CHECK(!picco_kn_quick(&g, 11));

        /* Paytable: twice-return multiples, RTP 85-92% exact via
         * hypergeometric weights C(spots,h)*C(80-spots,20-h). */
        CHECK(picco_kn_pay2(1, 1) == 7);         /* 3.5x */
        CHECK(picco_kn_pay2(10, 10) == 100000);  /* 50000x */
        CHECK(picco_kn_pay2(10, 4) == 0);
        CHECK(picco_kn_pay2(0, 0) == 0);
        CHECK(picco_kn_pay2(5, 6) == 0);
        for (int spots = 1; spots <= 10; spots++) {
            /* exact RTP with long double combinations */
            long double rtp = 0;
            for (int h = 0; h <= spots; h++) {
                long double ways = 1;
                for (int i = 0; i < h; i++)
                    ways = ways * (spots - i) / (i + 1);
                long double rest = 1;
                for (int i = 0; i < 20 - h; i++)
                    rest = rest * (80 - spots - i) / (i + 1);
                long double total = 1;
                for (int i = 0; i < 20; i++)
                    total = total * (80 - i) / (i + 1);
                rtp += ways * rest / total *
                       picco_kn_pay2(spots, h) / 2.0L;
            }
            CHECK(rtp > 0.85L && rtp < 0.92L);
        }

        /* Bet math: staged bet capped by bankroll, draw deducts,
         * settle credits bet*pay (half-chip carry exact). */
        picco_kn_init(&g, 4242);
        g.bankroll = 100;
        CHECK(!picco_kn_draw(&g));               /* no picks/bet */
        picco_kn_toggle(&g, 3);
        CHECK(!picco_kn_draw(&g));               /* no bet */
        CHECK(picco_kn_add_bet(&g, 25));
        CHECK(g.bet == 25 && g.bankroll == 100); /* staged */
        CHECK(!picco_kn_add_bet(&g, 100));       /* over bankroll */
        CHECK(picco_kn_add_bet(&g, 75));
        CHECK(g.bet == 100);
        picco_kn_clear_bet(&g);
        CHECK(g.bet == 0);
        CHECK(picco_kn_add_bet(&g, 10));
        CHECK(picco_kn_draw(&g));
        CHECK(g.state == PICCO_KN_DRAWING);
        CHECK(g.bankroll == 90 && g.wagered == 10);
        CHECK(!picco_kn_draw(&g));               /* already drawing */
        CHECK(picco_kn_toggle(&g, 4) < 0);       /* locked */
        int seen[81] = {0};
        for (int i = 0; i < 20; i++) {
            CHECK(g.drawn[i] >= 1 && g.drawn[i] <= 80);
            CHECK(!seen[g.drawn[i]]);
            seen[g.drawn[i]] = 1;
        }
        int hits = picco_kn_hits(&g);
        CHECK(hits == (seen[3] ? 1 : 0));
        CHECK(picco_kn_settle(&g));
        CHECK(g.state == PICCO_KN_DONE);
        CHECK(g.last_hits == hits);
        int32_t expect = hits ? 35 : 0;         /* 10 * 3.5x */
        CHECK(g.bankroll == 90 + expect);
        CHECK(g.last_net == expect - 10);
        CHECK(!picco_kn_settle(&g));             /* settles once */
        /* Repeat: same picks + bet draw again from DONE. */
        g.bankroll = 100;
        CHECK(picco_kn_draw(&g));
        CHECK(g.bankroll == 90);
        CHECK(picco_kn_settle(&g));
        /* Editing picks from DONE clears the draw. */
        CHECK(picco_kn_toggle(&g, 9) == 1);
        CHECK(g.state == PICCO_KN_BETTING && g.ndrawn == 0);

        /* Half-chip carry: 15-chip 1-spot hit pays 52 + carry,
         * next identical win pays 53. */
        picco_kn_init(&g, 99);
        g.bankroll = 1000;
        picco_kn_toggle(&g, 1);
        picco_kn_add_bet(&g, 15);
        int wins = 0;
        for (int i = 0; i < 400 && wins < 2; i++) {
            int32_t before = g.bankroll;
            if (!picco_kn_draw(&g)) break;
            picco_kn_settle(&g);
            if (g.last_hits == 1) {
                wins++;
                CHECK(g.bankroll - before ==
                      (wins == 1 ? 37 : 38));   /* -15 +52 / -15 +53 */
            }
        }
        CHECK(wins == 2);

        /* Refill only when broke. */
        picco_kn_init(&g, 5);
        CHECK(!picco_kn_refill(&g));
        g.bankroll = 5; g.bet = 0;
        CHECK(picco_kn_can_refill(&g));
        CHECK(picco_kn_refill(&g));
        CHECK(g.bankroll == PICCO_CASINO_START && g.refills == 1);

        /* Save roundtrip mid-draw + picks/bet resume. */
        picco_kn_t s2; picco_kn_init(&s2, 31337);
        s2.chip_idx = 2;
        picco_kn_quick(&s2, 8);
        picco_kn_add_bet(&s2, 50);
        CHECK(picco_kn_draw(&s2));
        uint8_t buf[PICCO_KN_SAVE_MAX];
        int len = picco_kn_pack(&s2, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_KN_SAVE_MAX);
        picco_kn_t h; memset(&h, 0xAA, sizeof(h));
        CHECK(picco_kn_unpack(&h, buf, len));
        CHECK(h.state == PICCO_KN_DRAWING && h.npicks == 8 &&
              h.bet == 50 && h.chip_idx == 2);
        CHECK(memcmp(h.picks, s2.picks, 8) == 0);
        CHECK(memcmp(h.drawn, s2.drawn, 20) == 0);
        CHECK(h.bankroll == s2.bankroll);
        CHECK(picco_kn_settle(&h));
        buf[10] ^= 0xFF;
        CHECK(!picco_kn_unpack(&h, buf, len));
        CHECK(!picco_kn_unpack(&h, buf, len - 1));

        /* Simulation: 10 spots, RTP in band. */
        picco_kn_t sim; picco_kn_init(&sim, 20261221);
        sim.bankroll = 2000000000;
        picco_kn_quick(&sim, 10);
        picco_kn_add_bet(&sim, 10);
        for (int i = 0; i < 200000; i++) {
            if (!picco_kn_draw(&sim)) { CHECK(0); break; }
            picco_kn_settle(&sim);
        }
        double rtp = (double)sim.returned / (double)sim.wagered;
        CHECK(rtp > 0.80 && rtp < 0.99);
        CHECK(sim.draws == 200000);
    }


    /* Bingo: cards, caller, patterns, payout, save, RTP. */
    {
        picco_bg_t g; picco_bg_init(&g, 20261221);
        CHECK(g.bankroll == PICCO_CASINO_START);
        CHECK(g.ncards >= 1 && g.ncards <= 4);
        CHECK(g.auto_daub == 1);          /* auto default */
        /* Card generation: column ranges, unique, free centre. */
        for (int seed = 1; seed <= 200; seed++) {
            picco_bg_t t; picco_bg_init(&t, (uint32_t)seed * 7919);
            for (int c = 0; c < 4; c++) {
                CHECK(picco_bg_card_valid(t.cards[c]));
                CHECK(t.cards[c][12] == 0);
                for (int cell = 0; cell < 25; cell++) {
                    int col = cell % 5, n = t.cards[c][cell];
                    if (cell == 12) continue;
                    CHECK(n >= col * 15 + 1 && n <= col * 15 + 15);
                }
            }
        }
        CHECK(picco_bg_ball_letter(1) == 'B');
        CHECK(picco_bg_ball_letter(15) == 'B');
        CHECK(picco_bg_ball_letter(16) == 'I');
        CHECK(picco_bg_ball_letter(31) == 'N');
        CHECK(picco_bg_ball_letter(46) == 'G');
        CHECK(picco_bg_ball_letter(61) == 'O');
        CHECK(picco_bg_ball_letter(75) == 'O');
        CHECK(picco_bg_ball_letter(0) == '?');
        CHECK(picco_bg_ball_letter(76) == '?');

        /* Pattern detection on daub masks. */
        uint32_t row0 = 0x1Fu;                       /* cells 0-4 */
        uint32_t col0 = (1u<<0)|(1u<<5)|(1u<<10)|(1u<<15)|(1u<<20);
        uint32_t diag = (1u<<0)|(1u<<6)|(1u<<12)|(1u<<18)|(1u<<24);
        uint32_t corners = (1u<<0)|(1u<<4)|(1u<<20)|(1u<<24);
        uint32_t full = (25 == 32 ? 0u : ((1u << 25) - 1u));
        CHECK(picco_bg_pattern_complete(row0, PICCO_BG_LINE));
        CHECK(picco_bg_pattern_complete(col0, PICCO_BG_LINE));
        CHECK(picco_bg_pattern_complete(diag, PICCO_BG_LINE));
        CHECK(!picco_bg_pattern_complete(row0 & ~1u, PICCO_BG_LINE));
        CHECK(picco_bg_pattern_complete(corners, PICCO_BG_CORNERS));
        CHECK(!picco_bg_pattern_complete(corners & ~1u,
                                         PICCO_BG_CORNERS));
        CHECK(!picco_bg_pattern_complete(row0, PICCO_BG_CORNERS));
        CHECK(picco_bg_pattern_complete(full, PICCO_BG_FULL));
        CHECK(!picco_bg_pattern_complete(full & ~(1u << 7),
                                         PICCO_BG_FULL));
        CHECK(picco_bg_pattern_complete(full, PICCO_BG_LINE));

        /* Payout: earlier + harder pattern pays more; more cards
         * raises per-winning-card return (total wager scales). */
        CHECK(picco_bg_pay100(PICCO_BG_LINE, 20, 1) == 700);
        CHECK(picco_bg_pay100(PICCO_BG_LINE, 42, 1) == 52);
        CHECK(picco_bg_pay100(PICCO_BG_LINE, 42, 4) == 93);
        CHECK(picco_bg_pay100(PICCO_BG_CORNERS, 35, 1) == 560);
        CHECK(picco_bg_pay100(PICCO_BG_FULL, 62, 1) == 1750);
        CHECK(picco_bg_pay100(PICCO_BG_FULL, 75, 1) == 35);
        CHECK(picco_bg_pay100(PICCO_BG_LINE, 10, 2) >
              picco_bg_pay100(PICCO_BG_LINE, 10, 1));
        CHECK(picco_bg_pay100(PICCO_BG_LINE, 10, 1) >
              picco_bg_pay100(PICCO_BG_LINE, 60, 1));
        CHECK(picco_bg_pay100(9, 10, 1) == 0);
        CHECK(picco_bg_pay100(PICCO_BG_LINE, 0, 1) == 0);
        CHECK(picco_bg_pay100(PICCO_BG_LINE, 76, 1) == 0);

        /* Betting: bet per card, total capped by bankroll. */
        picco_bg_init(&g, 4242);
        g.bankroll = 100;
        CHECK(picco_bg_set_cards(&g, 4));
        CHECK(!picco_bg_set_cards(&g, 0));
        CHECK(!picco_bg_set_cards(&g, 5));
        CHECK(picco_bg_add_bet(&g, 25));
        CHECK(g.bet == 25 && picco_bg_total_bet(&g) == 100);
        CHECK(!picco_bg_add_bet(&g, 5));    /* total over bankroll */
        CHECK(picco_bg_set_cards(&g, 2));
        CHECK(picco_bg_total_bet(&g) == 50);
        picco_bg_clear_bet(&g);
        CHECK(g.bet == 0);
        CHECK(!picco_bg_start(&g));         /* no bet */
        CHECK(picco_bg_add_bet(&g, 10));
        CHECK(picco_bg_start(&g));
        CHECK(g.state == PICCO_BG_CALLING);
        CHECK(g.bankroll == 80 && g.wagered == 20);
        CHECK(!picco_bg_start(&g));         /* already calling */
        CHECK(!picco_bg_set_cards(&g, 3));  /* locked mid-game */
        /* Caller: unique balls 1..75, auto-daub marks them. */
        int seen[76] = {0};
        for (int i = 0; i < 75; i++) CHECK(!seen[g.balls[i]] &&
            g.balls[i] >= 1 && g.balls[i] <= 75 &&
            (seen[g.balls[i]] = 1));
        int guard = 0;
        while (g.state == PICCO_BG_CALLING && guard++ < 80)
            CHECK(picco_bg_call_next(&g) >= 1);
        CHECK(g.state == PICCO_BG_DONE);
        CHECK(g.ncalled >= 4 && g.ncalled <= 75);
        CHECK(g.win_mask != 0);
        CHECK(g.games == 1);
        CHECK(g.last_credit >= 0);
        CHECK(g.bankroll == 80 + g.last_credit);
        CHECK(g.last_net == g.last_credit - 20);
        CHECK(!picco_bg_call_next(&g));     /* settles once */

        /* Manual daub: only called numbers, toggle fixes misclick,
         * win only when daubed. Rig a line on card 0. */
        picco_bg_init(&g, 99);
        g.bankroll = 1000;
        picco_bg_set_cards(&g, 1);
        g.pattern = PICCO_BG_LINE;
        picco_bg_add_bet(&g, 10);
        CHECK(picco_bg_toggle_auto(&g) == 0);
        CHECK(picco_bg_start(&g));
        /* Force first five balls = top row of card 0. */
        for (int i = 0; i < 5; i++) {
            int want = g.cards[0][i];
            for (int j = i; j < 75; j++)
                if (g.balls[j] == want) {
                    uint8_t tmp = g.balls[i];
                    g.balls[i] = g.balls[j]; g.balls[j] = tmp;
                    break;
                }
        }
        CHECK(picco_bg_daub(&g, 0, 0) < 0);  /* not called yet */
        for (int i = 0; i < 5; i++) picco_bg_call_next(&g);
        CHECK(g.state == PICCO_BG_CALLING);  /* undaubed: no win */
        CHECK(picco_bg_daub(&g, 0, 0) == 1);
        CHECK(picco_bg_daub(&g, 0, 0) == 0); /* undaub misclick */
        CHECK(picco_bg_daub(&g, 0, 0) == 1);
        for (int i = 1; i < 4; i++)
            CHECK(picco_bg_daub(&g, 0, i) == 1);
        CHECK(g.state == PICCO_BG_CALLING);
        CHECK(picco_bg_daub(&g, 0, 4) == 2); /* winning daub */
        CHECK(g.state == PICCO_BG_DONE);
        CHECK(g.win_balls == 5 && (g.win_mask & 1));
        /* 10 bet, line in 5, 1 card: 700% = 70 credit. */
        CHECK(g.last_credit == 70 && g.last_net == 60);
        CHECK(g.bankroll == 1000 - 10 + 70);
        CHECK(g.fastest_win == 5);

        /* Auto toggle mid-game daubs everything called. */
        picco_bg_init(&g, 7);
        g.bankroll = 1000;
        picco_bg_set_cards(&g, 2);
        picco_bg_add_bet(&g, 10);
        picco_bg_toggle_auto(&g);           /* manual */
        CHECK(picco_bg_start(&g));
        for (int i = 0; i < 10; i++) picco_bg_call_next(&g);
        CHECK(picco_bg_toggle_auto(&g) == 1);
        for (int c = 0; c < 2; c++)
            for (int cell = 0; cell < 25; cell++) {
                int n = g.cards[c][cell];
                int called = 0;
                for (int i = 0; i < g.ncalled; i++)
                    if (g.balls[i] == n) called = 1;
                if (called || cell == 12)
                    CHECK(g.daub_mask[c] & (1u << cell));
            }

        /* Refill only when broke and not calling. */
        picco_bg_init(&g, 5);
        CHECK(!picco_bg_refill(&g));
        g.bankroll = 5; g.bet = 0;
        CHECK(picco_bg_can_refill(&g));
        CHECK(picco_bg_refill(&g));
        CHECK(g.bankroll == PICCO_CASINO_START && g.refills == 1);

        /* Save roundtrip mid-game: cards/balls/daubs resume. */
        picco_bg_t s2; picco_bg_init(&s2, 31337);
        s2.bankroll = 1000;
        picco_bg_set_cards(&s2, 3);
        s2.pattern = PICCO_BG_CORNERS;
        picco_bg_add_bet(&s2, 25);
        CHECK(picco_bg_start(&s2));
        for (int i = 0; i < 12; i++) picco_bg_call_next(&s2);
        uint8_t buf[PICCO_BG_SAVE_MAX];
        int len = picco_bg_pack(&s2, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_BG_SAVE_MAX);
        picco_bg_t h; memset(&h, 0xAA, sizeof(h));
        CHECK(picco_bg_unpack(&h, buf, len));
        CHECK(h.state == s2.state && h.ncards == 3 &&
              h.pattern == PICCO_BG_CORNERS && h.bet == 25 &&
              h.ncalled == s2.ncalled);
        CHECK(memcmp(h.cards, s2.cards, sizeof(h.cards)) == 0);
        CHECK(memcmp(h.balls, s2.balls, sizeof(h.balls)) == 0);
        CHECK(memcmp(h.daub_mask, s2.daub_mask,
                     sizeof(h.daub_mask)) == 0);
        CHECK(h.bankroll == s2.bankroll);
        guard = 0;
        while (h.state == PICCO_BG_CALLING && guard++ < 80)
            picco_bg_call_next(&h);
        CHECK(h.state == PICCO_BG_DONE && h.games == 1);
        buf[10] ^= 0xFF;
        CHECK(!picco_bg_unpack(&h, buf, len));
        CHECK(!picco_bg_unpack(&h, buf, len - 1));

        /* Simulation: RTP in band for each pattern, 1 and 4 cards. */
        for (int pat = 0; pat < 3; pat++) {
            for (int nc = 1; nc <= 4; nc += 3) {
                picco_bg_t sim; picco_bg_init(&sim, 1000 + pat * 17 + nc);
                sim.bankroll = 2000000000;
                picco_bg_set_cards(&sim, nc);
                sim.pattern = (int8_t)pat;
                picco_bg_add_bet(&sim, 10);
                for (int i = 0; i < 20000; i++) {
                    if (!picco_bg_start(&sim)) { CHECK(0); break; }
                    guard = 0;
                    while (sim.state == PICCO_BG_CALLING &&
                           guard++ < 80)
                        picco_bg_call_next(&sim);
                    picco_bg_new_cards(&sim);
                }
                double rtp = (double)sim.returned /
                             (double)sim.wagered;
                CHECK(rtp > 0.70 && rtp < 1.05);
                CHECK(sim.games == 20000);
            }
        }
    }


    /* ─── Scratch cards: match-3 ticket, exact RTP table ─── */
    {
        /* Prize table: weights per 10000, RTP exactly 87.5%. */
        int wsum = 0; long rsum = 0;
        for (int i = 0; i < PICCO_SC_TIERS; i++) {
            wsum += picco_sc_tier_weight(i);
            rsum += (long)picco_sc_tier_weight(i) *
                    picco_sc_tier_mult(i);
        }
        CHECK(wsum == 10000);
        CHECK(rsum == 8750);          /* 87.5% RTP exact */
        CHECK(picco_sc_tier_mult(0) == 0);
        CHECK(picco_sc_tier_mult(PICCO_SC_TIERS - 1) == 500);
        CHECK(picco_sc_tier_weight(-1) == 0);
        CHECK(picco_sc_tier_mult(99) == 0);
        /* Roll boundaries map to tiers. */
        CHECK(picco_sc_tier_for_roll(0) == 0);
        CHECK(picco_sc_tier_for_roll(7947) == 0);
        CHECK(picco_sc_tier_for_roll(7948) == 1);   /* 1x */
        CHECK(picco_sc_tier_for_roll(9999) == PICCO_SC_TIERS - 1);
        CHECK(picco_sc_tier_for_roll(10000) == -1);
        CHECK(picco_sc_tier_for_roll(-1) == -1);

        picco_sc_t g; picco_sc_init(&g, 777);
        CHECK(g.state == PICCO_SC_IDLE);
        CHECK(g.bankroll == PICCO_CASINO_START);
        CHECK(!picco_sc_buy(&g, 15));        /* not a price */
        CHECK(!picco_sc_buy(&g, 0));
        g.bankroll = 90;
        CHECK(!picco_sc_buy(&g, 100));       /* cant afford */
        CHECK(g.bankroll == 90 && g.tickets == 0);
        CHECK(picco_sc_buy(&g, 50));
        CHECK(g.state == PICCO_SC_SCRATCHING);
        CHECK(g.bankroll == 40 && g.wagered == 50);
        CHECK(g.price == 50 && g.revealed == 0);
        CHECK(!picco_sc_buy(&g, 10));        /* finish this first */
        /* Ticket panels consistent with its tier. */
        int cnt[PICCO_SC_SYMBOLS] = {0};
        for (int i = 0; i < 9; i++) {
            CHECK(g.panels[i] < PICCO_SC_SYMBOLS);
            cnt[g.panels[i]]++;
        }
        int best = 0, best_sym = -1;
        for (int i = 0; i < PICCO_SC_SYMBOLS; i++)
            if (cnt[i] > best) { best = cnt[i]; best_sym = i; }
        if (g.tier == 0) {
            CHECK(best <= 2);
            CHECK(g.near_miss == (best == 2));
        } else {
            CHECK(best == 3 && best_sym == g.win_sym);
        }
        /* Reveal one by one; settle exactly once at the end. */
        int32_t bank0 = g.bankroll;
        for (int i = 0; i < 8; i++) {
            CHECK(picco_sc_reveal(&g, i) == 1);
            CHECK(g.state == PICCO_SC_SCRATCHING);
            CHECK(g.bankroll == bank0);       /* no early credit */
        }
        CHECK(picco_sc_reveal(&g, 0) == 0);   /* already open */
        CHECK(picco_sc_reveal(&g, 9) == -1);
        CHECK(picco_sc_reveal(&g, -1) == -1);
        CHECK(picco_sc_reveal(&g, 8) == 2);   /* settles */
        CHECK(g.state == PICCO_SC_DONE);
        int32_t prize = 50 * picco_sc_tier_mult(g.tier);
        CHECK(g.last_prize == prize);
        CHECK(g.last_net == prize - 50);
        CHECK(g.bankroll == bank0 + prize);
        CHECK(g.returned == prize && g.tickets == 1);
        CHECK(g.wins == (g.tier > 0));
        /* No double settle. */
        CHECK(picco_sc_reveal(&g, 8) == 0);
        CHECK(picco_sc_reveal_all(&g) == 0);
        CHECK(g.bankroll == bank0 + prize && g.tickets == 1);

        /* Reveal-all settles a fresh ticket in one tap. */
        g.bankroll = 1000;
        CHECK(picco_sc_buy(&g, 10));
        CHECK(picco_sc_reveal(&g, 4) == 1);
        CHECK(picco_sc_reveal_all(&g) == 2);
        CHECK(g.revealed == 0x1FF && g.state == PICCO_SC_DONE);
        CHECK(g.tickets == 2);

        /* Generation over many tickets: winners match 3, losers
         * never do, near-miss flag honest, sim RTP near table. */
        picco_sc_t sim; picco_sc_init(&sim, 20261221);
        sim.bankroll = 2000000000;
        int near = 0, losses = 0;
        for (int t = 0; t < 40000; t++) {
            CHECK(picco_sc_buy(&sim, 10));
            int c2[PICCO_SC_SYMBOLS] = {0};
            for (int i = 0; i < 9; i++) c2[sim.panels[i]]++;
            int b2 = 0;
            for (int i = 0; i < PICCO_SC_SYMBOLS; i++)
                if (c2[i] > b2) b2 = c2[i];
            if (sim.tier == 0) {
                CHECK(b2 <= 2);
                losses++;
                if (sim.near_miss) { CHECK(b2 == 2); near++; }
            } else {
                CHECK(b2 == 3 && c2[sim.win_sym] == 3);
            }
            CHECK(picco_sc_reveal_all(&sim) == 2);
        }
        double rtp = (double)sim.returned / (double)sim.wagered;
        CHECK(rtp > 0.80 && rtp < 0.95);
        CHECK(losses > 0 && near > losses / 3); /* near-miss common */
        CHECK(sim.tickets == 40000);

        /* Refill only when broke and no live ticket. */
        picco_sc_t r; picco_sc_init(&r, 5);
        CHECK(!picco_sc_refill(&r));
        r.bankroll = 5;
        CHECK(picco_sc_can_refill(&r));
        CHECK(picco_sc_refill(&r));
        CHECK(r.bankroll == PICCO_CASINO_START && r.refills == 1);
        CHECK(picco_sc_buy(&r, 100));
        r.bankroll = 0;
        CHECK(!picco_sc_can_refill(&r));      /* live ticket first */
        CHECK(!picco_sc_refill(&r));

        /* Save roundtrip mid-scratch resumes exactly, settles once. */
        picco_sc_t s2; picco_sc_init(&s2, 999);
        s2.bankroll = 500;
        CHECK(picco_sc_buy(&s2, 25));
        picco_sc_reveal(&s2, 0);
        picco_sc_reveal(&s2, 4);
        uint8_t buf[PICCO_SC_SAVE_MAX];
        int len = picco_sc_pack(&s2, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_SC_SAVE_MAX);
        picco_sc_t h; memset(&h, 0xAA, sizeof(h));
        CHECK(picco_sc_unpack(&h, buf, len));
        CHECK(h.state == PICCO_SC_SCRATCHING && h.price == 25);
        CHECK(h.revealed == s2.revealed && h.tier == s2.tier);
        CHECK(memcmp(h.panels, s2.panels, 9) == 0);
        CHECK(h.bankroll == s2.bankroll);
        int32_t hb = h.bankroll;
        CHECK(picco_sc_reveal_all(&h) == 2);
        CHECK(h.bankroll == hb + h.last_prize);
        CHECK(picco_sc_reveal_all(&h) == 0);
        buf[10] ^= 0xFF;
        CHECK(!picco_sc_unpack(&h, buf, len));
        CHECK(!picco_sc_unpack(&h, buf, len - 1));
    }


    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all casino tests passed\n");
    return 0;
}
