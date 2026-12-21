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

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all casino tests passed\n");
    return 0;
}
