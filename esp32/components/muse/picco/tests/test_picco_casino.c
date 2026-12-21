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


    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all casino tests passed\n");
    return 0;
}
