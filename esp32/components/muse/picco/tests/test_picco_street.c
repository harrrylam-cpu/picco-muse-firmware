/* Host tests for Street RPG pure logic (picco_street.h).
 * Build: cc -std=c99 -Wall -Wextra -Werror test_picco_street.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_street.h"

int main(void)
{
    picco_street_t g, a, b;

    /* New hero: friendly start, day 1, full HP/energy, a quest. */
    picco_street_init(&g, 12345);
    assert(g.day == 1 && g.level == 1 && g.hp == g.maxhp);
    assert(g.energy == g.maxenergy && g.cash > 0);
    assert(g.loc >= 0 && g.loc < PICCO_ST_LOCS);
    assert(picco_street_quest_need(&g) > 0);
    assert(!g.in_combat && !g.in_shop);

    /* Deterministic: same seed + same actions = same state. */
    picco_street_init(&a, 777); picco_street_init(&b, 777);
    for (int i = 0; i < 20; i++) {
        picco_street_action(&a, i % 4);
        picco_street_action(&b, i % 4);
        if (a.in_combat) picco_street_combat(&a, 0);
        if (b.in_combat) picco_street_combat(&b, 0);
        if (a.energy <= 0) picco_street_sleep(&a);
        if (b.energy <= 0) picco_street_sleep(&b);
    }
    assert(a.cash == b.cash && a.xp == b.xp && a.day == b.day);
    assert(a.hp == b.hp && a.rng == b.rng);

    /* Travel is free and validates. */
    picco_street_init(&g, 42);
    int cash0 = g.cash, en0 = g.energy;
    assert(picco_street_travel(&g, PICCO_ST_GYM));
    assert(g.loc == PICCO_ST_GYM && g.cash == cash0 && g.energy == en0);
    assert(!picco_street_travel(&g, 99));
    assert(!picco_street_travel(&g, -1));

    /* Training costs energy and raises a stat or XP. */
    int str0 = g.str, xp0 = g.xp;
    assert(picco_street_action(&g, 0));          /* gym: train STR */
    assert(g.energy < en0);
    assert(g.str > str0 || g.xp > xp0);

    /* No energy: paid actions refuse, state unchanged. */
    picco_street_init(&g, 42);
    picco_street_travel(&g, PICCO_ST_GYM);
    g.energy = 0;
    str0 = g.str;
    assert(!picco_street_action(&g, 0));
    assert(g.str == str0 && g.energy == 0);

    /* Work pays cash; busking pays something or goodwill XP. */
    picco_street_init(&g, 9);
    picco_street_travel(&g, PICCO_ST_YARD);
    cash0 = g.cash;
    assert(picco_street_action(&g, 0));          /* yard: work */
    assert(g.cash > cash0);
    picco_street_travel(&g, PICCO_ST_MARKET);
    cash0 = g.cash; xp0 = g.xp;
    assert(picco_street_action(&g, 0));          /* market: busk */
    assert(g.cash > cash0 || g.xp > xp0);

    /* Clinic heal costs cash and restores HP; full HP refuses. */
    picco_street_init(&g, 9);
    picco_street_travel(&g, PICCO_ST_CLINIC);
    assert(!picco_street_action(&g, 0));         /* already full */
    g.hp = 5; cash0 = g.cash;
    assert(picco_street_action(&g, 0));
    assert(g.hp > 5 && g.cash < cash0);
    g.hp = 5; g.cash = 0;
    assert(!picco_street_action(&g, 0));         /* cannot pay */
    assert(g.hp == 5);

    /* Combat: start a fight, attacks trade damage, someone ends it. */
    picco_street_init(&g, 31337);
    picco_street_travel(&g, PICCO_ST_ALLEYS);
    assert(picco_street_action(&g, 1));          /* alleys: fight */
    assert(g.in_combat && g.foe_hp > 0);
    assert(!picco_street_travel(&g, PICCO_ST_GYM));  /* no leaving */
    int guard = 0;
    while (g.in_combat && guard++ < 100)
        assert(picco_street_combat(&g, 0));      /* jab */
    assert(!g.in_combat);
    assert(g.wins + g.losses == 1);
    assert(g.hp > 0);                            /* friendly: never dead */

    /* Guard reduces the next hit; flee can end a fight. */
    picco_street_init(&g, 2718);
    g.str = 1; g.def = 0;
    picco_street_travel(&g, PICCO_ST_YARD);
    assert(picco_street_action(&g, 1));
    int hp0 = g.hp;
    assert(picco_street_combat(&g, 2));          /* guard */
    int guarded_loss = hp0 - g.hp;
    picco_street_init(&g, 2718);
    g.str = 1; g.def = 0;
    picco_street_travel(&g, PICCO_ST_YARD);
    assert(picco_street_action(&g, 1));
    hp0 = g.hp;
    assert(picco_street_combat(&g, 0));          /* jab, take full hit */
    if (g.in_combat) assert(hp0 - g.hp >= guarded_loss);

    /* Level up: XP threshold raises level, stats, and heals. */
    picco_street_init(&g, 5);
    g.hp = 3;
    picco_street_gain_xp(&g, 10000);
    assert(g.level > 1 && g.maxhp > 30 && g.hp == g.maxhp);

    /* Shop: buy gear tiers in order, refuse repeats/overspend. */
    picco_street_init(&g, 5);
    picco_street_travel(&g, PICCO_ST_MARKET);
    assert(picco_street_action(&g, 3));          /* open shop */
    assert(g.in_shop);
    g.cash = 10000;
    int str_before = g.str;
    assert(picco_street_buy(&g, 0));             /* weapon tier 1 */
    assert(g.gear[0] == 1 && g.str > str_before);
    assert(picco_street_buy(&g, 0));             /* tier 2 next */
    assert(g.gear[0] == 2);
    g.cash = 0;
    assert(!picco_street_buy(&g, 1));            /* cannot pay */
    assert(picco_street_buy(&g, 4));             /* leave shop (free) */
    assert(!g.in_shop);

    /* Quest: progress completes, pays out, next quest starts. */
    picco_street_init(&g, 5);
    int need = picco_street_quest_need(&g);
    cash0 = g.cash;
    for (int i = 0; i < need; i++)
        picco_street_quest_progress(&g, g.quest_kind);
    assert(g.quests_done == 1 && g.quest_prog == 0);
    assert(g.cash > cash0);

    /* Sleep: next day, energy refilled, HP partly restored. */
    picco_street_init(&g, 5);
    g.energy = 1; g.hp = 10;
    assert(picco_street_sleep(&g));
    assert(g.day == 2 && g.energy == g.maxenergy && g.hp > 10);
    assert(g.hp <= g.maxhp);

    /* Save roundtrip mid-combat + corruption rejection. */
    picco_street_init(&g, 999);
    picco_street_travel(&g, PICCO_ST_ALLEYS);
    picco_street_action(&g, 1);
    assert(g.in_combat);
    uint8_t buf[PICCO_ST_SAVE_MAX];
    int len = picco_street_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_ST_SAVE_MAX);
    picco_street_t h;
    memset(&h, 0xA5, sizeof(h));
    assert(picco_street_unpack(&h, buf, len));
    assert(h.day == g.day && h.cash == g.cash && h.in_combat);
    assert(h.foe_hp == g.foe_hp && h.rng == g.rng);
    buf[len / 2] ^= 0xFF;
    assert(!picco_street_unpack(&h, buf, len));
    assert(!picco_street_unpack(&h, buf, len - 2));
    assert(!picco_street_unpack(&h, buf, 4));

    /* Soak: greedy hero survives 60 days, invariants hold. */
    for (int seed = 1; seed <= 8; seed++) {
        picco_street_init(&g, (uint32_t)(seed * 7919));
        for (int step = 0; step < 4000 && g.day <= 60; step++) {
            assert(g.hp > 0 && g.hp <= g.maxhp);
            assert(g.energy >= 0 && g.energy <= g.maxenergy);
            assert(g.cash >= 0 && g.level >= 1);
            if (g.in_combat) { picco_street_combat(&g, step % 3); continue; }
            if (g.in_shop) { picco_street_buy(&g, 4); continue; }
            if (g.energy <= 2 || g.hp < g.maxhp / 3) {
                picco_street_sleep(&g); continue;
            }
            picco_street_travel(&g, step % PICCO_ST_LOCS);
            if (!picco_street_action(&g, step % 4))
                picco_street_sleep(&g);
        }
        assert(g.day > 10);                      /* made progress */
        assert(g.level >= 2 || g.quests_done >= 1 || g.wins >= 1);
    }

    printf("all street tests passed\n");
    return 0;
}
