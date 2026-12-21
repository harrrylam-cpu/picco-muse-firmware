/* Host tests for picco_sol.h (Klondike solitaire logic).
 * Build: cc -Wall -Wextra -Werror -I.. test_picco_sol.c -o /tmp/t && /tmp/t */
#include <stdio.h>
#include <string.h>
#include "picco_sol.h"

static int fails = 0;
#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); \
                   fails++; } \
} while (0)

/* card helper: suit 0 spades 1 hearts 2 diamonds 3 clubs, rank 1..13 */
static int C(int suit, int rank) { return suit * 13 + (rank - 1); }

static void clear_game(picco_sol_t *g, int draw)
{
    memset(g, 0, sizeof(*g));
    g->draw = draw;
    g->rng = 12345;
}
static void put(picco_sol_t *g, int pile, int card)
{
    g->pile[pile][g->n[pile]++] = (uint8_t)card;
}

int main(void)
{
    picco_sol_t g;

    /* Deal: tableau 1..7, one face up each, 24 stock, all unique. */
    picco_sol_init(&g, 42, 1);
    CHECK(g.n[PICCO_SOL_STOCK] == 24);
    CHECK(g.n[PICCO_SOL_WASTE] == 0);
    int seen[52] = {0}, total = 0;
    for (int p = 0; p < PICCO_SOL_PILES; p++)
        for (int i = 0; i < g.n[p]; i++) {
            CHECK(g.pile[p][i] < 52 && !seen[g.pile[p][i]]);
            seen[g.pile[p][i]] = 1;
            total++;
        }
    CHECK(total == 52);
    for (int t = 0; t < 7; t++) {
        CHECK(g.n[PICCO_SOL_TAB(t)] == t + 1);
        CHECK(g.up[t] == 1);
        CHECK(g.n[PICCO_SOL_FOUND(t % 4)] == 0);
    }
    /* Same seed deals the same game. */
    picco_sol_t g2;
    picco_sol_init(&g2, 42, 1);
    CHECK(memcmp(g.pile, g2.pile, sizeof(g.pile)) == 0);

    /* Rank/suit/red helpers. */
    CHECK(picco_sol_rank(C(0, 1)) == 1 && picco_sol_suit(C(0, 1)) == 0);
    CHECK(picco_sol_rank(C(3, 13)) == 13 && picco_sol_suit(C(3, 13)) == 3);
    CHECK(!picco_sol_red(C(0, 5)) && picco_sol_red(C(1, 5)));
    CHECK(picco_sol_red(C(2, 5)) && !picco_sol_red(C(3, 5)));

    /* Tableau legality: alternating colours, descending. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_TAB(0), C(0, 8)); g.up[0] = 1;   /* 8S */
    put(&g, PICCO_SOL_WASTE, C(1, 7));                  /* 7H */
    CHECK(picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_TAB(0)));
    CHECK(g.n[PICCO_SOL_TAB(0)] == 2 && g.up[0] == 2);
    CHECK(g.moves == 1);
    clear_game(&g, 1);
    put(&g, PICCO_SOL_TAB(0), C(0, 8)); g.up[0] = 1;
    put(&g, PICCO_SOL_WASTE, C(3, 7));                  /* 7C black on black */
    CHECK(!picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_TAB(0)));
    CHECK(g.n[PICCO_SOL_WASTE] == 1 && g.moves == 0);
    /* Wrong rank rejected. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_TAB(0), C(0, 8)); g.up[0] = 1;
    put(&g, PICCO_SOL_WASTE, C(1, 6));
    CHECK(!picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_TAB(0)));

    /* Only a King fills an empty tableau column. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_WASTE, C(1, 12));
    CHECK(!picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_TAB(3)));
    clear_game(&g, 1);
    put(&g, PICCO_SOL_WASTE, C(1, 13));
    CHECK(picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_TAB(3)));
    CHECK(g.up[3] == 1);

    /* Foundations: Ace first, then same suit ascending. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_WASTE, C(1, 2));
    CHECK(!picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_FOUND(0)));
    clear_game(&g, 1);
    put(&g, PICCO_SOL_WASTE, C(1, 1));
    CHECK(picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_FOUND(0)));
    put(&g, PICCO_SOL_WASTE, C(2, 2));                  /* wrong suit */
    CHECK(!picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_FOUND(0)));
    g.n[PICCO_SOL_WASTE] = 0;
    put(&g, PICCO_SOL_WASTE, C(1, 2));
    CHECK(picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_FOUND(0)));
    CHECK(picco_sol_foundation_count(&g) == 2);

    /* Sequence move flips the exposed face-down card. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_TAB(0), C(2, 3));                  /* face down */
    put(&g, PICCO_SOL_TAB(0), C(0, 9));                  /* 9S up */
    put(&g, PICCO_SOL_TAB(0), C(1, 8));                  /* 8H up */
    g.up[0] = 2;
    put(&g, PICCO_SOL_TAB(1), C(1, 10)); g.up[1] = 1;   /* 10H */
    int ev = picco_sol_move(&g, PICCO_SOL_TAB(0), 1, PICCO_SOL_TAB(1));
    CHECK(ev & PICCO_SOL_EV_MOVED);
    CHECK(ev & PICCO_SOL_EV_FLIP);
    CHECK(g.n[PICCO_SOL_TAB(0)] == 1 && g.up[0] == 1);
    CHECK(g.n[PICCO_SOL_TAB(1)] == 3 && g.up[1] == 3);
    /* Face-down cards cannot move. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_TAB(0), C(0, 9));
    put(&g, PICCO_SOL_TAB(0), C(1, 8));
    g.up[0] = 1;
    put(&g, PICCO_SOL_TAB(1), C(3, 10)); g.up[1] = 1;
    CHECK(!picco_sol_move(&g, PICCO_SOL_TAB(0), 0, PICCO_SOL_TAB(1)));
    /* Waste: only the top card moves. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_WASTE, C(1, 7));
    put(&g, PICCO_SOL_WASTE, C(0, 4));
    put(&g, PICCO_SOL_TAB(0), C(0, 8)); g.up[0] = 1;
    CHECK(!picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_TAB(0)));
    /* Foundation top can come back to the tableau. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_FOUND(0), C(1, 1));
    put(&g, PICCO_SOL_FOUND(0), C(1, 2));
    put(&g, PICCO_SOL_TAB(0), C(0, 3)); g.up[0] = 1;
    CHECK(picco_sol_move(&g, PICCO_SOL_FOUND(0), 1, PICCO_SOL_TAB(0)));

    /* Stock: draw-1, draw-3, recycle keeps order. */
    clear_game(&g, 1);
    for (int i = 0; i < 5; i++) put(&g, PICCO_SOL_STOCK, C(0, i + 1));
    CHECK(picco_sol_draw(&g));
    CHECK(g.n[PICCO_SOL_STOCK] == 4 && g.n[PICCO_SOL_WASTE] == 1);
    CHECK(g.pile[PICCO_SOL_WASTE][0] == C(0, 5));       /* top first */
    clear_game(&g, 3);
    for (int i = 0; i < 5; i++) put(&g, PICCO_SOL_STOCK, C(0, i + 1));
    CHECK(picco_sol_draw(&g));
    CHECK(g.n[PICCO_SOL_STOCK] == 2 && g.n[PICCO_SOL_WASTE] == 3);
    CHECK(g.pile[PICCO_SOL_WASTE][2] == C(0, 3));       /* waste top */
    CHECK(picco_sol_draw(&g));                          /* last 2 */
    CHECK(g.n[PICCO_SOL_STOCK] == 0 && g.n[PICCO_SOL_WASTE] == 5);
    CHECK(picco_sol_draw(&g));                          /* recycle */
    CHECK(g.n[PICCO_SOL_STOCK] == 5 && g.n[PICCO_SOL_WASTE] == 0);
    CHECK(g.pile[PICCO_SOL_STOCK][4] == C(0, 5));       /* same order */
    clear_game(&g, 1);
    CHECK(!picco_sol_draw(&g));                         /* nothing anywhere */

    /* Undo restores moves and draws, repeatedly. */
    picco_sol_init(&g, 7, 1);
    int stock0 = g.n[PICCO_SOL_STOCK];
    CHECK(picco_sol_draw(&g));
    CHECK(picco_sol_draw(&g));
    CHECK(picco_sol_undo(&g));
    CHECK(g.n[PICCO_SOL_WASTE] == 1);
    CHECK(picco_sol_undo(&g));
    CHECK(g.n[PICCO_SOL_STOCK] == stock0 && g.n[PICCO_SOL_WASTE] == 0);
    CHECK(g.moves == 0);
    CHECK(!picco_sol_undo(&g));                         /* history empty */

    /* Auto-foundation sweeps every playable top card, one undo. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_WASTE, C(1, 1));                  /* AH */
    put(&g, PICCO_SOL_TAB(0), C(1, 2)); g.up[0] = 1;    /* 2H under? no: */
    put(&g, PICCO_SOL_TAB(1), C(0, 1)); g.up[1] = 1;    /* AS */
    put(&g, PICCO_SOL_TAB(2), C(3, 5)); g.up[2] = 1;    /* 5C stays */
    CHECK(picco_sol_auto(&g) == 3);
    CHECK(picco_sol_foundation_count(&g) == 3);
    CHECK(g.n[PICCO_SOL_TAB(2)] == 1);
    CHECK(picco_sol_undo(&g));
    CHECK(picco_sol_foundation_count(&g) == 0);
    CHECK(g.n[PICCO_SOL_WASTE] == 1);

    /* Hint: foundation move first, else draw, else none. */
    clear_game(&g, 1);
    put(&g, PICCO_SOL_WASTE, C(1, 1));
    put(&g, PICCO_SOL_STOCK, C(0, 9));
    picco_sol_hint_t h;
    CHECK(picco_sol_hint(&g, &h));
    CHECK(h.src == PICCO_SOL_WASTE && h.dst >= PICCO_SOL_FOUND(0) &&
          h.dst <= PICCO_SOL_FOUND(3));
    clear_game(&g, 1);
    put(&g, PICCO_SOL_STOCK, C(0, 9));
    put(&g, PICCO_SOL_TAB(0), C(3, 5)); g.up[0] = 1;
    CHECK(picco_sol_hint(&g, &h));
    CHECK(h.src == PICCO_SOL_STOCK);
    clear_game(&g, 1);
    put(&g, PICCO_SOL_TAB(0), C(3, 5)); g.up[0] = 1;
    CHECK(!picco_sol_hint(&g, &h));

    /* Win: last King home sets won. */
    clear_game(&g, 1);
    for (int s = 0; s < 4; s++)
        for (int r = 1; r <= 12; r++)
            put(&g, PICCO_SOL_FOUND(s), C(s, r));
    put(&g, PICCO_SOL_FOUND(1), C(1, 13));
    put(&g, PICCO_SOL_FOUND(2), C(2, 13));
    put(&g, PICCO_SOL_FOUND(3), C(3, 13));
    put(&g, PICCO_SOL_WASTE, C(0, 13));
    ev = picco_sol_move(&g, PICCO_SOL_WASTE, 0, PICCO_SOL_FOUND(0));
    CHECK(ev & PICCO_SOL_EV_WIN);
    CHECK(g.won && picco_sol_foundation_count(&g) == 52);

    /* Save roundtrip + corruption refusal. */
    picco_sol_init(&g, 99, 3);
    picco_sol_draw(&g);
    uint8_t buf[PICCO_SOL_SAVE_SIZE];
    CHECK(picco_sol_pack(&g, buf, sizeof(buf)) == PICCO_SOL_SAVE_SIZE);
    picco_sol_t r;
    CHECK(picco_sol_unpack(&r, buf, PICCO_SOL_SAVE_SIZE, 5));
    CHECK(r.draw == 3 && r.moves == g.moves);
    for (int p = 0; p < PICCO_SOL_PILES; p++)
        CHECK(memcmp(r.pile[p], g.pile[p], g.n[p]) == 0);
    CHECK(memcmp(r.n, g.n, sizeof(g.n)) == 0);
    CHECK(memcmp(r.up, g.up, sizeof(g.up)) == 0);
    buf[10] ^= 0xFF;                                    /* torn write */
    CHECK(!picco_sol_unpack(&r, buf, PICCO_SOL_SAVE_SIZE, 5));
    CHECK(picco_sol_pack(&g, buf, sizeof(buf)) == PICCO_SOL_SAVE_SIZE);
    buf[29] = buf[30];                                    /* duplicate card */
    /* fix checksum so only the duplicate is wrong */
    picco_sol_fix_checksum(buf);
    CHECK(!picco_sol_unpack(&r, buf, PICCO_SOL_SAVE_SIZE, 5));
    CHECK(!picco_sol_unpack(&r, buf, 10, 5));           /* short blob */

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all solitaire tests passed\n");
    return 0;
}
