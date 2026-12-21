/* Host test: Dash Estates pure logic. */
#include <stdio.h>
#include <string.h>
#include "../picco_estates.h"

static int fails;
#define CHECK(c) do { if (!(c)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void fresh(picco_est_t *g) { picco_est_new_game(g, 12345, 60); }

static void test_board_and_move(void)
{
    picco_est_t g; fresh(&g);
    CHECK(PICCO_EST_SPACES == 36);
    CHECK(picco_est_space(0)->kind == PICCO_EST_GO);
    CHECK(picco_est_space(35)->price == 400);
    CHECK(g.pl[0].cash == 1500 && g.phase == PICCO_EST_PH_ROLL);
    /* Pass GO: from 34 roll 2 lands GO, +200. */
    g.pl[0].pos = 34;
    CHECK(picco_est_roll_dice(&g, 1, 1) == PICCO_EST_OK); /* doubles */
    CHECK(g.pl[0].pos == 0 && g.pl[0].cash == 1700);
    CHECK(g.phase == PICCO_EST_PH_ROLL);   /* doubles roll again */
    /* Three doubles in a row: jail. */
    CHECK(picco_est_roll_dice(&g, 2, 2) == PICCO_EST_OK);
    CHECK(g.pl[0].pos == 4);               /* tax 100 */
    CHECK(g.pl[0].cash == 1600);
    CHECK(picco_est_roll_dice(&g, 3, 3) == PICCO_EST_OK);
    CHECK(g.pl[0].jailed && g.pl[0].pos == PICCO_EST_JAIL_POS);
    CHECK(g.phase == PICCO_EST_PH_END);
}

static void test_buy_rent_set_houses(void)
{
    picco_est_t g; fresh(&g);
    g.pl[0].pos = 0;
    CHECK(picco_est_roll_dice(&g, 1, 2) == PICCO_EST_OK); /* Birch 60 */
    CHECK(g.pl[0].pos == 3 && g.phase == PICCO_EST_PH_BUY);
    CHECK(picco_est_buy(&g) == PICCO_EST_OK);
    CHECK(g.owner[3] == 0 && g.pl[0].cash == 1440);
    CHECK(g.phase == PICCO_EST_PH_END);
    /* Rent: single brown 4, full set double 8, houses scale. */
    CHECK(picco_est_rent(&g, 3, 7) == 4);
    g.owner[1] = 0;
    CHECK(picco_est_rent(&g, 3, 7) == 8);
    CHECK(picco_est_build(&g, 0) >= 0);     /* cheapest set space */
    CHECK(g.pl[0].cash == 1440 - 50);
    int built = g.houses[1] + g.houses[3];
    CHECK(built == 1);
    int hs = g.houses[1] ? 1 : 3;
    CHECK(picco_est_rent(&g, hs, 7) == 20); /* 4 * 5 */
    /* Station rent by count; utility dice x4; mortgaged = 0. */
    g.owner[5] = 1; g.owner[14] = 1;
    CHECK(picco_est_rent(&g, 5, 7) == 50);
    g.owner[11] = 1;
    CHECK(picco_est_rent(&g, 11, 9) == 36);
    g.mort[5] = 1;
    CHECK(picco_est_rent(&g, 5, 7) == 0);
    /* Mortgage toggle: half price out, 110% back. */
    int cash = g.pl[0].cash;
    CHECK(picco_est_mortgage_toggle(&g, 0, 3) < 0); /* houses in group */
    g.houses[1] = g.houses[3] = 0;
    CHECK(picco_est_mortgage_toggle(&g, 0, 3) == PICCO_EST_OK);
    CHECK(g.mort[3] && g.pl[0].cash == cash + 30);
    CHECK(picco_est_mortgage_toggle(&g, 0, 3) == PICCO_EST_OK);
    CHECK(!g.mort[3] && g.pl[0].cash == cash + 30 - 33);
}

static void test_auction(void)
{
    picco_est_t g; fresh(&g);
    g.pl[0].pos = 0;
    picco_est_roll_dice(&g, 1, 2);          /* Birch */
    CHECK(picco_est_decline(&g) == PICCO_EST_OK);
    CHECK(g.phase == PICCO_EST_PH_AUCTION);
    /* Rotate: bidder after decliner first. AI bids, others pass. */
    int guard = 0;
    while (g.phase == PICCO_EST_PH_AUCTION && guard++ < 40) {
        if (g.auc_turn == 0) {
            if (g.auc_high < 0) CHECK(picco_est_auction_bid(&g, 10) == PICCO_EST_OK);
            else CHECK(picco_est_auction_pass(&g) == PICCO_EST_OK);
        } else {
            picco_est_auto_step(&g);
        }
    }
    CHECK(g.phase == PICCO_EST_PH_END);
    CHECK(g.owner[3] >= 0);                 /* somebody won it */
    int w = g.owner[3];
    CHECK(g.pl[w].cash < 1500);
}

static void test_jail(void)
{
    picco_est_t g; fresh(&g);
    g.pl[0].pos = 21;
    picco_est_roll_dice(&g, 3, 3);          /* 27 go to jail */
    CHECK(g.pl[0].jailed && g.phase == PICCO_EST_PH_END);
    picco_est_end_turn(&g);
    CHECK(g.turn == 1);
    /* Pay out on your turn. */
    g.turn = 0; g.phase = PICCO_EST_PH_ROLL;
    int cash = g.pl[0].cash;
    CHECK(picco_est_jail_pay(&g) == PICCO_EST_OK);
    CHECK(!g.pl[0].jailed && g.pl[0].cash == cash - 50);
    /* Doubles exit, no extra roll. */
    g.pl[0].jailed = 1; g.pl[0].pos = PICCO_EST_JAIL_POS;
    g.pl[0].jail_turns = 0; g.phase = PICCO_EST_PH_ROLL; g.turn = 0;
    picco_est_roll_dice(&g, 2, 2);
    CHECK(!g.pl[0].jailed && g.pl[0].pos == 13);
    CHECK(g.phase != PICCO_EST_PH_ROLL || g.owner[13] == 0);
    /* Three failed attempts: pay and move. */
    fresh(&g);
    g.pl[0].jailed = 1; g.pl[0].pos = PICCO_EST_JAIL_POS;
    for (int i = 0; i < 3; i++) {
        g.phase = PICCO_EST_PH_ROLL; g.turn = 0;
        picco_est_roll_dice(&g, 1, 2);
        if (g.phase == PICCO_EST_PH_BUY) picco_est_decline(&g);
        if (g.phase == PICCO_EST_PH_AUCTION) {
            int guard = 0;
            while (g.phase == PICCO_EST_PH_AUCTION && guard++ < 40) {
                if (g.auc_turn == 0) picco_est_auction_pass(&g);
                else picco_est_auto_step(&g);
            }
        }
    }
    CHECK(!g.pl[0].jailed);
    CHECK(g.pl[0].cash <= 1450);
    /* Get-out card. */
    fresh(&g);
    g.pl[0].jailed = 1; g.pl[0].gojail = 1;
    CHECK(picco_est_jail_card(&g) == PICCO_EST_OK);
    CHECK(!g.pl[0].jailed && g.pl[0].gojail == 0);
}

static void test_cards(void)
{
    picco_est_t g; fresh(&g);
    /* Force next Luck card = bank pays 150 (card 0). */
    g.luck[0] = 0; g.luck_ptr = 0;
    g.pl[0].pos = 4;
    picco_est_roll_dice(&g, 1, 2);          /* 7 Luck */
    CHECK(g.pl[0].cash == 1500 - 0 + 150 || g.pl[0].cash == 1650);
    /* Fund collect-from-each card: find its id via table scan. */
    int collect = -1;
    for (int i = 0; i < PICCO_EST_CARDS; i++)
        if (picco_est_card(1, i)->type == PICCO_EST_CARD_COLLECT_EACH)
            collect = i;
    CHECK(collect >= 0);
    fresh(&g);
    g.fund[0] = (uint8_t)collect; g.fund_ptr = 0;
    g.pl[0].pos = 0;
    picco_est_roll_dice(&g, 1, 1);          /* 2 Fund */
    int amt = picco_est_card(1, collect)->amount;
    CHECK(g.pl[0].cash == 1500 + 3 * amt);
    CHECK(g.pl[1].cash == 1500 - amt);
}

static void test_bankruptcy(void)
{
    picco_est_t g; fresh(&g);
    /* P0 broke, lands on P1 hotel navy. */
    g.owner[35] = 1; g.houses[35] = 5; g.owner[34] = 1;
    g.pl[0].cash = 10;
    g.owner[1] = 0;                          /* will transfer */
    g.pl[0].pos = 32;
    picco_est_roll_dice(&g, 1, 2);           /* 35 */
    CHECK(g.pl[0].bankrupt);
    CHECK(g.pl[0].cash == 0);
    CHECK(g.owner[1] == 1);                  /* assets to creditor */
    CHECK(g.phase == PICCO_EST_PH_END || g.phase == PICCO_EST_PH_OVER);
}

static void test_ai_full_game(void)
{
    picco_est_t g;
    picco_est_new_game(&g, 999, 60);
    int guard = 0;
    while (g.phase != PICCO_EST_PH_OVER && guard++ < 20000) {
        /* Human seat also auto for the sim. */
        if (g.phase == PICCO_EST_PH_BUY && g.turn == 0) {
            if (g.pl[0].cash > picco_est_space(g.pl[0].pos)->price + 100)
                picco_est_buy(&g);
            else
                picco_est_decline(&g);
        } else if (g.phase == PICCO_EST_PH_AUCTION && g.auc_turn == 0) {
            picco_est_auction_pass(&g);
        } else if (g.turn == 0 && g.phase == PICCO_EST_PH_ROLL) {
            if (g.pl[0].jailed && g.pl[0].cash > 400)
                picco_est_jail_pay(&g);
            else
                picco_est_roll(&g);
        } else if (g.turn == 0 && g.phase == PICCO_EST_PH_END) {
            picco_est_end_turn(&g);
        } else {
            picco_est_auto_step(&g);
        }
        for (int p = 0; p < 4; p++) CHECK(g.pl[p].cash >= 0);
        if (fails > 20) break;
    }
    CHECK(g.phase == PICCO_EST_PH_OVER);
    CHECK(g.winner >= 0 && g.winner < 4);
    CHECK(!g.pl[g.winner].bankrupt);
    /* Deterministic: same seed, same winner/cash. */
    picco_est_t h;
    picco_est_new_game(&h, 999, 60);
    guard = 0;
    while (h.phase != PICCO_EST_PH_OVER && guard++ < 20000) {
        if (h.phase == PICCO_EST_PH_BUY && h.turn == 0) {
            if (h.pl[0].cash > picco_est_space(h.pl[0].pos)->price + 100)
                picco_est_buy(&h);
            else picco_est_decline(&h);
        } else if (h.phase == PICCO_EST_PH_AUCTION && h.auc_turn == 0) {
            picco_est_auction_pass(&h);
        } else if (h.turn == 0 && h.phase == PICCO_EST_PH_ROLL) {
            if (h.pl[0].jailed && h.pl[0].cash > 400) picco_est_jail_pay(&h);
            else picco_est_roll(&h);
        } else if (h.turn == 0 && h.phase == PICCO_EST_PH_END) {
            picco_est_end_turn(&h);
        } else picco_est_auto_step(&h);
    }
    CHECK(h.winner == g.winner);
    CHECK(h.pl[h.winner].cash == g.pl[g.winner].cash);
}

static void test_save(void)
{
    picco_est_t g; fresh(&g);
    g.owner[1] = 0; g.owner[3] = 0; g.houses[1] = 2;
    g.pl[2].jailed = 1; g.pl[2].pos = PICCO_EST_JAIL_POS;
    g.turn_count = 17;
    uint8_t buf[PICCO_EST_SAVE_LEN];
    int len = picco_est_pack(&g, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_EST_SAVE_LEN);
    picco_est_t h;
    CHECK(picco_est_unpack(&h, buf, len));
    CHECK(h.owner[1] == 0 && h.houses[1] == 2 && h.pl[2].jailed);
    CHECK(h.turn_count == 17 && h.pl[0].cash == g.pl[0].cash);
    buf[10] ^= 0xFF;
    CHECK(!picco_est_unpack(&h, buf, len));
    CHECK(!picco_est_unpack(&h, buf, len - 3));
}

int main(void)
{
    test_board_and_move();
    test_buy_rent_set_houses();
    test_auction();
    test_jail();
    test_cards();
    test_bankruptcy();
    test_ai_full_game();
    test_save();
    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all estates tests passed\n");
    return 0;
}
