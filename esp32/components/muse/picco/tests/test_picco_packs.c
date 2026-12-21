#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_packs.h"

static void rich(picco_packs_t *g) { g->coins = 100000; }

int main(void)
{
    /* Collection shape: 40 cards, 20/12/6/2 by rarity, all named. */
    assert(PICCO_PK_CARDS == 40);
    int counts[4] = {0, 0, 0, 0};
    for (int i = 0; i < PICCO_PK_CARDS; i++) {
        assert(PICCO_PK_NAMES[i][0]);
        assert(strlen(PICCO_PK_NAMES[i]) <= 14);
        int r = picco_packs_rarity(i);
        assert(r >= 0 && r < 4);
        counts[r]++;
        if (i) assert(picco_packs_rarity(i) >= picco_packs_rarity(i - 1));
    }
    assert(counts[0] == 20 && counts[1] == 12);
    assert(counts[2] == 6 && counts[3] == 2);
    assert(picco_packs_rarity(-1) == -1);
    assert(picco_packs_rarity(40) == -1);

    /* Exact rarity table per mille: 700/220/65/15, last slot
     * rare-or-better renormalised over 300. */
    assert(picco_packs_roll_rarity(0, false) == PICCO_PK_COMMON);
    assert(picco_packs_roll_rarity(699, false) == PICCO_PK_COMMON);
    assert(picco_packs_roll_rarity(700, false) == PICCO_PK_RARE);
    assert(picco_packs_roll_rarity(919, false) == PICCO_PK_RARE);
    assert(picco_packs_roll_rarity(920, false) == PICCO_PK_EPIC);
    assert(picco_packs_roll_rarity(984, false) == PICCO_PK_EPIC);
    assert(picco_packs_roll_rarity(985, false) == PICCO_PK_LEGENDARY);
    assert(picco_packs_roll_rarity(999, false) == PICCO_PK_LEGENDARY);
    assert(picco_packs_roll_rarity(0, true) == PICCO_PK_RARE);
    assert(picco_packs_roll_rarity(219, true) == PICCO_PK_RARE);
    assert(picco_packs_roll_rarity(220, true) == PICCO_PK_EPIC);
    assert(picco_packs_roll_rarity(284, true) == PICCO_PK_EPIC);
    assert(picco_packs_roll_rarity(285, true) == PICCO_PK_LEGENDARY);
    assert(picco_packs_roll_rarity(299, true) == PICCO_PK_LEGENDARY);

    /* Economy constants are sane and ordered. */
    for (int r = 0; r < 4; r++) {
        assert(picco_packs_dup_dust(r) > 0);
        assert(picco_packs_dup_coins(r) > 0);
        assert(picco_packs_craft_cost(r) > picco_packs_dup_dust(r));
        if (r) {
            assert(picco_packs_dup_dust(r) > picco_packs_dup_dust(r - 1));
            assert(picco_packs_craft_cost(r) >
                   picco_packs_craft_cost(r - 1));
        }
    }

    /* New game: starter coins, empty album, daily claim once. */
    picco_packs_t g;
    picco_packs_init(&g, 12345);
    assert(g.phase == PICCO_PK_MENU);
    assert(g.coins == PICCO_PK_START_COINS);
    assert(g.dust == 0 && picco_packs_owned(&g) == 0);
    assert(!picco_packs_claim_daily(&g, 0));        /* clock unset */
    assert(picco_packs_claim_daily(&g, 20261221));
    assert(g.coins == PICCO_PK_START_COINS + PICCO_PK_DAILY_COINS);
    assert(!picco_packs_claim_daily(&g, 20261221)); /* once a day */
    assert(picco_packs_claim_daily(&g, 20261222));
    assert(g.claims == 2);

    /* Buy + reveal: cost deducted, 5 cards, last rare-or-better,
     * reveals apply once, finish returns to menu. */
    picco_packs_init(&g, 777);
    rich(&g);
    assert(picco_packs_buy(&g));
    assert(g.phase == PICCO_PK_PACK);
    assert(g.coins == 100000 - PICCO_PK_PACK_COST);
    assert(g.packs == 1);
    assert(picco_packs_rarity(g.pack[4]) >= PICCO_PK_RARE);
    assert(!picco_packs_buy(&g));                   /* mid-pack */
    assert(!picco_packs_finish(&g));                /* unrevealed */
    int owned_before = picco_packs_owned(&g);
    assert(owned_before == 0);                      /* not applied yet */
    int res = picco_packs_reveal(&g, 0);
    assert(res == PICCO_PK_NEW || res == PICCO_PK_DUP);
    assert(picco_packs_reveal(&g, 0) == PICCO_PK_NONE);  /* once only */
    assert(picco_packs_reveal(&g, 5) == PICCO_PK_NONE);
    assert(picco_packs_reveal_all(&g) == 4);
    assert(picco_packs_reveal_all(&g) == 0);
    assert(g.pulls == 5);
    assert(picco_packs_owned(&g) > 0);
    assert(picco_packs_finish(&g));
    assert(g.phase == PICCO_PK_MENU);

    /* Cannot afford: no pack, coins untouched. */
    picco_packs_init(&g, 42);
    g.coins = PICCO_PK_PACK_COST - 1;
    assert(!picco_packs_buy(&g));
    assert(g.coins == PICCO_PK_PACK_COST - 1 && g.packs == 0);

    /* Duplicate converts to dust + coins on reveal. */
    picco_packs_init(&g, 99);
    rich(&g);
    for (int i = 0; i < PICCO_PK_CARDS; i++) g.owned[i] = 1;
    g.complete_bonus = true;                        /* no bonus noise */
    int coins0 = g.coins, dust0 = g.dust;
    assert(picco_packs_buy(&g));
    int expect_coins = 0, expect_dust = 0;
    for (int i = 0; i < 5; i++) {
        int r = picco_packs_rarity(g.pack[i]);
        expect_coins += picco_packs_dup_coins(r);
        expect_dust += picco_packs_dup_dust(r);
    }
    assert(picco_packs_reveal_all(&g) == 5);
    assert(g.dupes == 5);
    assert(g.dust == dust0 + expect_dust);
    assert(g.coins == coins0 - PICCO_PK_PACK_COST + expect_coins);

    /* Pity: epic-or-better by pack 10, legendary by pack 40. */
    picco_packs_init(&g, 31337);
    rich(&g);
    g.pity_epic = PICCO_PK_PITY_EPIC - 1;
    assert(picco_packs_buy(&g));
    int best = 0;
    for (int i = 0; i < 5; i++) {
        int r = picco_packs_rarity(g.pack[i]);
        if (r > best) best = r;
    }
    assert(best >= PICCO_PK_EPIC);
    assert(g.pity_epic == 0);
    assert(picco_packs_reveal_all(&g) == 5);
    assert(picco_packs_finish(&g));
    g.pity_leg = PICCO_PK_PITY_LEG - 1;
    assert(picco_packs_buy(&g));
    best = 0;
    for (int i = 0; i < 5; i++) {
        int r = picco_packs_rarity(g.pack[i]);
        if (r > best) best = r;
    }
    assert(best == PICCO_PK_LEGENDARY);
    assert(g.pity_leg == 0 && g.pity_epic == 0);
    assert(g.best_rarity == PICCO_PK_LEGENDARY);

    /* Crafting: missing only, dust deducted, completion bonus once. */
    picco_packs_init(&g, 5);
    g.dust = 100000;
    assert(picco_packs_craft(&g, 0));
    assert(g.owned[0] == 1 && g.crafted == 1);
    assert(g.dust == 100000 - picco_packs_craft_cost(PICCO_PK_COMMON));
    assert(!picco_packs_craft(&g, 0));              /* already owned */
    assert(!picco_packs_craft(&g, 40));
    g.dust = 0;
    assert(!picco_packs_craft(&g, 1));              /* cannot afford */
    for (int i = 0; i < PICCO_PK_CARDS; i++) g.owned[i] = 1;
    g.owned[39] = 0;
    g.dust = picco_packs_craft_cost(PICCO_PK_LEGENDARY);
    int coins1 = g.coins;
    assert(picco_packs_craft(&g, 39));
    assert(picco_packs_owned(&g) == PICCO_PK_CARDS);
    assert(g.coins == coins1 + PICCO_PK_COMPLETE_COINS);
    assert(g.complete_bonus);
    /* Bonus does not pay twice. */
    g.owned[39] = 0;
    g.dust = picco_packs_craft_cost(PICCO_PK_LEGENDARY);
    coins1 = g.coins;
    assert(picco_packs_craft(&g, 39));
    assert(g.coins == coins1);

    /* Album/menu phase guards: no album mid-pack. */
    picco_packs_init(&g, 2024);
    rich(&g);
    assert(picco_packs_set_phase(&g, PICCO_PK_ALBUM));
    assert(picco_packs_set_phase(&g, PICCO_PK_MENU));
    assert(picco_packs_buy(&g));
    assert(!picco_packs_set_phase(&g, PICCO_PK_ALBUM));
    assert(g.phase == PICCO_PK_PACK);

    /* Determinism: same seed, same packs. */
    picco_packs_t a, b;
    picco_packs_init(&a, 4242);
    picco_packs_init(&b, 4242);
    rich(&a); rich(&b);
    for (int p = 0; p < 10; p++) {
        assert(picco_packs_buy(&a) && picco_packs_buy(&b));
        assert(memcmp(a.pack, b.pack, sizeof(a.pack)) == 0);
        assert(picco_packs_reveal_all(&a) == 5);
        assert(picco_packs_reveal_all(&b) == 5);
        assert(picco_packs_finish(&a) && picco_packs_finish(&b));
    }
    assert(a.coins == b.coins && a.dust == b.dust);
    assert(memcmp(a.owned, b.owned, sizeof(a.owned)) == 0);

    /* Long soak: pity bounds never exceeded, economy never negative,
     * collection eventually completes with crafting help. */
    picco_packs_init(&g, 8675309);
    rich(&g);
    for (int p = 0; p < 300; p++) {
        assert(g.pity_epic < PICCO_PK_PITY_EPIC);
        assert(g.pity_leg < PICCO_PK_PITY_LEG);
        assert(picco_packs_buy(&g));
        assert(picco_packs_reveal_all(&g) == 5);
        assert(picco_packs_finish(&g));
        assert(g.coins >= 0 && g.dust >= 0);
        /* Craft cheapest missing whenever affordable. */
        for (int i = 0; i < PICCO_PK_CARDS; i++)
            if (!g.owned[i] &&
                g.dust >= picco_packs_craft_cost(picco_packs_rarity(i)))
                assert(picco_packs_craft(&g, i));
        if (picco_packs_owned(&g) == PICCO_PK_CARDS) break;
    }
    assert(picco_packs_owned(&g) == PICCO_PK_CARDS);

    /* Save roundtrip mid-pack, corruption rejected. */
    picco_packs_init(&g, 60606);
    rich(&g);
    assert(picco_packs_claim_daily(&g, 20261221));
    assert(picco_packs_buy(&g));
    assert(picco_packs_reveal(&g, 2) != PICCO_PK_NONE);
    g.selected = 17;
    uint8_t buf[PICCO_PK_SAVE_MAX];
    int len = picco_packs_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_PK_SAVE_MAX);
    picco_packs_t h;
    memset(&h, 0xA5, sizeof(h));
    assert(picco_packs_unpack(&h, buf, len));
    assert(h.coins == g.coins && h.dust == g.dust);
    assert(h.phase == PICCO_PK_PACK && h.selected == 17);
    assert(memcmp(h.pack, g.pack, sizeof(g.pack)) == 0);
    assert(memcmp(h.owned, g.owned, sizeof(g.owned)) == 0);
    assert(h.revealed_mask == g.revealed_mask);
    assert(h.last_claim_ymd == 20261221);
    assert(h.pity_epic == g.pity_epic && h.pity_leg == g.pity_leg);
    /* Resumed pack finishes exactly once. */
    assert(picco_packs_reveal_all(&h) == 4);
    assert(picco_packs_finish(&h));
    buf[len / 2] ^= 0xFF;
    assert(!picco_packs_unpack(&h, buf, len));
    assert(!picco_packs_unpack(&h, buf, len - 1));
    assert(!picco_packs_unpack(&h, buf, 0));

    printf("all packs tests passed\n");
    return 0;
}
