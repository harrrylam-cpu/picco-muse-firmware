/* Host tests for Ink Spire deckbuilder logic (picco_spire.h). */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "../picco_spire.h"

static int total_cards(const picco_spire_t *g)
{
    return g->deck_n;
}

static void force_combat(picco_spire_t *g, int enemy)
{
    /* Put the run into a known combat for unit checks. */
    g->phase = PICCO_SPIRE_COMBAT;
    g->act = 1; g->floor = 1;
    picco_spire_start_combat(g, enemy, 0);
}

int main(void)
{
    picco_spire_t g;
    picco_spire_init(&g, 12345);
    assert(g.phase == PICCO_SPIRE_MENU);
    assert(g.best_floor == 0 && g.runs == 0 && g.wins == 0);

    /* New run: starter deck, full HP, map choices offered. */
    picco_spire_new_run(&g);
    assert(g.phase == PICCO_SPIRE_MAP);
    assert(g.hp == g.max_hp && g.max_hp >= 60);
    assert(total_cards(&g) == 10);
    assert(g.gold > 0);
    for (int i = 0; i < 3; i++)
        assert(g.nodes[i] >= PICCO_SPIRE_NODE_FIGHT &&
               g.nodes[i] <= PICCO_SPIRE_NODE_EVENT);
    assert(g.floor == 1 && g.act == 1);

    /* Combat basics: energy, hand, intent shown. */
    force_combat(&g, 0);
    assert(g.hand_n == 5);
    assert(g.energy == 3);
    assert(g.enemy_hp > 0 && g.enemy_max_hp >= g.enemy_hp);
    assert(g.intent_type >= 0 && g.intent_value > 0);

    /* Play a Strike from a rigged hand: damage + energy spent. */
    g.hand[0] = PICCO_SPIRE_CARD_STRIKE; g.hand_n = 1;
    g.energy = 3; g.enemy_hp = 50; g.enemy_block = 0;
    g.enemy_vuln = 0; g.strength = 0;
    assert(picco_spire_play_card(&g, 0));
    assert(g.enemy_hp == 44);
    assert(g.energy == 2);
    assert(g.hand_n == 0 && g.discard_n == 1);

    /* Cannot afford: refused, nothing changes. */
    g.hand[0] = PICCO_SPIRE_CARD_HEAVY; g.hand_n = 1; g.energy = 1;
    assert(!picco_spire_play_card(&g, 0));
    assert(g.hand_n == 1 && g.energy == 1 && g.enemy_hp == 44);

    /* Guard gives block; enemy attack is absorbed by block first. */
    g.hand[0] = PICCO_SPIRE_CARD_GUARD; g.hand_n = 1; g.energy = 3;
    g.block = 0;
    assert(picco_spire_play_card(&g, 0));
    assert(g.block == 5);
    g.intent_type = PICCO_SPIRE_INTENT_ATTACK; g.intent_value = 8;
    g.enemy_strength = 0; g.player_vuln = 0; g.hp = 50;
    picco_spire_end_turn(&g);
    assert(g.hp == 47);            /* 8 - 5 block */
    assert(g.block == 0);          /* block resets on new turn */
    assert(g.energy == 3);         /* refilled */
    assert(g.hand_n == 5);         /* drew a fresh hand */

    /* Vulnerable: +50% damage taken by enemy. */
    force_combat(&g, 0);
    g.hand[0] = PICCO_SPIRE_CARD_WEAKEN; g.hand[1] = PICCO_SPIRE_CARD_STRIKE;
    g.hand_n = 2; g.energy = 3; g.enemy_hp = 50; g.enemy_block = 0;
    g.enemy_vuln = 0; g.strength = 0;
    assert(picco_spire_play_card(&g, 0));
    assert(g.enemy_vuln > 0);
    assert(picco_spire_play_card(&g, 0));
    assert(g.enemy_hp == 50 - 9);  /* 6 * 1.5 */

    /* Poison ticks at enemy turn start and decays. */
    force_combat(&g, 0);
    g.enemy_hp = 50; g.enemy_poison = 4; g.block = 99; g.hp = 50;
    g.intent_type = PICCO_SPIRE_INTENT_ATTACK; g.intent_value = 1;
    picco_spire_end_turn(&g);
    assert(g.enemy_hp == 46);
    assert(g.enemy_poison == 3);

    /* Enemy block absorbs, strength adds. */
    force_combat(&g, 0);
    g.hand[0] = PICCO_SPIRE_CARD_STRIKE; g.hand_n = 1; g.energy = 3;
    g.enemy_hp = 50; g.enemy_block = 4; g.enemy_vuln = 0; g.strength = 2;
    assert(picco_spire_play_card(&g, 0));
    assert(g.enemy_hp == 50 - (6 + 2 - 4));

    /* Killing blow -> draft phase with 3 choices + gold reward. */
    force_combat(&g, 0);
    g.hand[0] = PICCO_SPIRE_CARD_HEAVY; g.hand_n = 1; g.energy = 3;
    g.enemy_hp = 5; g.enemy_block = 0; g.enemy_vuln = 0; g.strength = 0;
    int gold0 = g.gold, deck0 = g.deck_n;
    assert(picco_spire_play_card(&g, 0));
    assert(g.phase == PICCO_SPIRE_DRAFT);
    assert(g.gold > gold0);
    for (int i = 0; i < 3; i++)
        assert(g.draft[i] >= 0 && g.draft[i] < PICCO_SPIRE_CARD_COUNT);
    assert(picco_spire_draft_pick(&g, 1));
    assert(g.deck_n == deck0 + 1);
    assert(g.phase == PICCO_SPIRE_MAP);
    assert(g.floor == 2);

    /* Draft skip keeps deck size. */
    force_combat(&g, 0);
    g.hand[0] = PICCO_SPIRE_CARD_HEAVY; g.hand_n = 1; g.energy = 3;
    g.enemy_hp = 5; g.enemy_block = 0; g.enemy_vuln = 0; g.strength = 0;
    deck0 = g.deck_n;
    assert(picco_spire_play_card(&g, 0));
    assert(picco_spire_draft_pick(&g, 3));   /* skip */
    assert(g.deck_n == deck0);

    /* Death ends the run. */
    force_combat(&g, 0);
    g.hp = 3; g.block = 0; g.player_vuln = 0;
    g.intent_type = PICCO_SPIRE_INTENT_ATTACK; g.intent_value = 20;
    g.enemy_strength = 0; g.enemy_poison = 0;
    picco_spire_end_turn(&g);
    assert(g.phase == PICCO_SPIRE_OVER);
    assert(!g.won);
    assert(g.best_floor >= 1);

    /* Map progression: boss floor of act 3 wins the run. */
    picco_spire_new_run(&g);
    g.act = 3; g.floor = PICCO_SPIRE_FLOORS;
    picco_spire_roll_nodes(&g);
    assert(g.nodes[0] == PICCO_SPIRE_NODE_BOSS);
    assert(picco_spire_choose_node(&g, 0));
    assert(g.phase == PICCO_SPIRE_COMBAT && g.is_boss);
    g.hand[0] = PICCO_SPIRE_CARD_HEAVY; g.hand_n = 1; g.energy = 3;
    g.enemy_hp = 5; g.enemy_block = 0; g.enemy_vuln = 0; g.strength = 0;
    assert(picco_spire_play_card(&g, 0));
    assert(g.phase == PICCO_SPIRE_OVER && g.won);
    assert(g.wins == 1);
    assert(g.best_floor == 3 * PICCO_SPIRE_FLOORS);

    /* Rest: heal, and upgrade a card. */
    picco_spire_new_run(&g);
    g.phase = PICCO_SPIRE_REST; g.hp = 10;
    assert(picco_spire_rest_heal(&g));
    assert(g.hp > 10 && g.phase == PICCO_SPIRE_MAP);
    g.phase = PICCO_SPIRE_REST;
    assert(picco_spire_rest_upgrade(&g));
    assert(g.phase == PICCO_SPIRE_LIST);
    assert(picco_spire_list_pick(&g, 0));
    assert(g.deck[0] & PICCO_SPIRE_UPGRADED);
    assert(g.phase == PICCO_SPIRE_MAP);
    /* Upgraded Strike hits harder. */
    force_combat(&g, 0);
    g.hand[0] = PICCO_SPIRE_CARD_STRIKE | PICCO_SPIRE_UPGRADED;
    g.hand_n = 1; g.energy = 3; g.enemy_hp = 50; g.enemy_block = 0;
    g.enemy_vuln = 0; g.strength = 0;
    assert(picco_spire_play_card(&g, 0));
    assert(g.enemy_hp == 50 - 9);

    /* Shop: buy a card, cannot overspend, leave advances floor. */
    picco_spire_new_run(&g);
    picco_spire_enter_shop(&g);
    assert(g.phase == PICCO_SPIRE_SHOP);
    g.gold = 500; deck0 = g.deck_n;
    int price = picco_spire_shop_price(&g, 0);
    assert(price > 0);
    assert(picco_spire_shop_buy(&g, 0));
    assert(g.deck_n == deck0 + 1 && g.gold == 500 - price);
    assert(!picco_spire_shop_buy(&g, 0));    /* sold out */
    g.gold = 0;
    assert(!picco_spire_shop_buy(&g, 1));    /* cannot afford */
    int fl = g.floor;
    assert(picco_spire_shop_leave(&g));
    assert(g.phase == PICCO_SPIRE_MAP && g.floor == fl + 1);

    /* Event: two choices, picking one resolves and advances. */
    picco_spire_new_run(&g);
    picco_spire_enter_event(&g);
    assert(g.phase == PICCO_SPIRE_EVENT);
    fl = g.floor;
    assert(picco_spire_event_pick(&g, 0));
    assert(g.phase == PICCO_SPIRE_MAP && g.floor == fl + 1);

    /* Save roundtrip mid-combat + corruption rejection. */
    picco_spire_new_run(&g);
    force_combat(&g, 1);
    g.hp = 33; g.gold = 77; g.relics |= (1u << 2);
    uint8_t buf[PICCO_SPIRE_SAVE_MAX];
    int len = picco_spire_pack(&g, buf, sizeof(buf));
    assert(len > 0);
    picco_spire_t h;
    memset(&h, 0, sizeof(h));
    assert(picco_spire_unpack(&h, buf, len));
    assert(h.hp == 33 && h.gold == 77 && h.phase == PICCO_SPIRE_COMBAT);
    assert(h.deck_n == g.deck_n && h.hand_n == g.hand_n);
    assert(h.relics == g.relics && h.runs == g.runs);
    buf[len / 2] ^= 0xFF;
    assert(!picco_spire_unpack(&h, buf, len));
    assert(!picco_spire_unpack(&h, buf, len - 3));

    /* Deterministic full-run simulation with a greedy bot:
     * must terminate (win or lose), same seed same outcome. */
    for (int trial = 0; trial < 2; trial++) {
        picco_spire_init(&g, 999);
        picco_spire_new_run(&g);
        int steps = 0;
        while (g.phase != PICCO_SPIRE_OVER && steps < 5000) {
            steps++;
            switch (g.phase) {
            case PICCO_SPIRE_MAP: {
                int pick = 0;
                for (int i = 0; i < 3; i++) {
                    if (g.hp < g.max_hp / 3 &&
                        g.nodes[i] == PICCO_SPIRE_NODE_REST) pick = i;
                }
                assert(picco_spire_choose_node(&g, pick));
                break;
            }
            case PICCO_SPIRE_COMBAT: {
                bool played = true;
                while (played && g.phase == PICCO_SPIRE_COMBAT) {
                    played = false;
                    /* Guard first if a big hit is coming. */
                    for (int i = 0; i < g.hand_n; i++) {
                        const picco_spire_card_t *c =
                            picco_spire_card(g.hand[i] &
                                             ~PICCO_SPIRE_UPGRADED);
                        if (c->cost <= g.energy &&
                            (c->block > 0 || c->damage > 0 ||
                             c->poison > 0 || c->vuln > 0 ||
                             c->draw > 0 || c->strength > 0 ||
                             c->heal > 0)) {
                            if (picco_spire_play_card(&g, i)) {
                                played = true;
                                break;
                            }
                        }
                    }
                }
                if (g.phase == PICCO_SPIRE_COMBAT)
                    picco_spire_end_turn(&g);
                break;
            }
            case PICCO_SPIRE_DRAFT:
                assert(picco_spire_draft_pick(&g, 0));
                break;
            case PICCO_SPIRE_SHOP:
                if (g.gold >= picco_spire_shop_price(&g, 0) &&
                    picco_spire_shop_price(&g, 0) > 0)
                    picco_spire_shop_buy(&g, 0);
                assert(picco_spire_shop_leave(&g));
                break;
            case PICCO_SPIRE_REST:
                if (g.hp < g.max_hp * 2 / 3)
                    assert(picco_spire_rest_heal(&g));
                else {
                    assert(picco_spire_rest_upgrade(&g));
                    /* pick first unupgraded, else back out via heal */
                    bool done = false;
                    for (int p = 0; p < 4 && !done; p++) {
                        for (int i = 0; i < 7; i++) {
                            int idx = g.list_page * 7 + i;
                            if (idx < g.deck_n &&
                                !(g.deck[idx] & PICCO_SPIRE_UPGRADED)) {
                                assert(picco_spire_list_pick(&g, i));
                                done = true;
                                break;
                            }
                        }
                        if (!done) picco_spire_list_page(&g, 1);
                    }
                    if (!done) {
                        picco_spire_list_back(&g);
                        assert(picco_spire_rest_heal(&g));
                    }
                }
                break;
            case PICCO_SPIRE_EVENT:
                assert(picco_spire_event_pick(&g, 0));
                break;
            case PICCO_SPIRE_LIST:
                picco_spire_list_back(&g);
                break;
            default:
                assert(0);
            }
        }
        assert(g.phase == PICCO_SPIRE_OVER);
        if (trial == 0) {
            /* stash outcome in globals via static-ish locals */
            extern int spire_trial_won, spire_trial_floor, spire_trial_hp;
            spire_trial_won = g.won; spire_trial_floor = g.best_floor;
            spire_trial_hp = g.hp;
        } else {
            extern int spire_trial_won, spire_trial_floor, spire_trial_hp;
            assert(g.won == spire_trial_won);
            assert(g.best_floor == spire_trial_floor);
            assert(g.hp == spire_trial_hp);
        }
    }

    printf("all spire tests passed\n");
    return 0;
}
int spire_trial_won, spire_trial_floor, spire_trial_hp;
