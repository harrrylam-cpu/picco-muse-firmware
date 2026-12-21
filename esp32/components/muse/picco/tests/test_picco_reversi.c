/* Host tests for picco_reversi.h: rules, pass, AI, undo, save. */
#include <stdio.h>
#include <string.h>
#include "../picco_reversi.h"

static int fails;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); fails++; } } while (0)

static void clear_board(picco_rev_t *g)
{
    memset(g->board, 0, sizeof(g->board));
    g->moves = 0; g->hist_n = 0; g->side = 1; g->last = -1;
    g->passed = 0;
}

int main(void)
{
    picco_rev_t g;
    memset(&g, 0, sizeof(g));
    picco_rev_init(&g, 1, 1);

    /* Initial position: centre four, black (+1) to move, 4 legals. */
    CHECK(g.side == 1 && g.human == 1 && g.moves == 0);
    CHECK(picco_rev_count(&g, 1) == 2 && picco_rev_count(&g, -1) == 2);
    CHECK(g.board[3 * 8 + 3] == -1 && g.board[4 * 8 + 4] == -1);
    CHECK(g.board[3 * 8 + 4] == 1 && g.board[4 * 8 + 3] == 1);
    int legal[64];
    CHECK(picco_rev_legal(&g, 1, legal) == 4);
    CHECK(picco_rev_status(&g) == PICCO_REV_PLAYING);
    /* Illegal: occupied, and empty with no bracket. */
    CHECK(picco_rev_flips(&g, 1, 3 * 8 + 3, NULL) == 0);
    CHECK(picco_rev_flips(&g, 1, 0, NULL) == 0);
    CHECK(picco_rev_place(&g, 0) == -1);

    /* Place flips exactly the bracketed disc; turn passes. */
    int idx = 2 * 8 + 3;                    /* above centre column */
    CHECK(picco_rev_flips(&g, 1, idx, NULL) == 1);
    CHECK(picco_rev_place(&g, idx) == 1);
    CHECK(g.board[idx] == 1 && g.board[3 * 8 + 3] == 1);
    CHECK(picco_rev_count(&g, 1) == 4 && picco_rev_count(&g, -1) == 1);
    CHECK(g.side == -1 && g.last == idx && g.moves == 1);

    /* Flips in all 8 directions at once. */
    clear_board(&g);
    static const int dirs[8][2] = {{1,0},{-1,0},{0,1},{0,-1},
                                   {1,1},{1,-1},{-1,1},{-1,-1}};
    for (int d = 0; d < 8; d++) {
        g.board[(3 + dirs[d][1]) * 8 + 3 + dirs[d][0]] = -1;
        g.board[(3 + 2 * dirs[d][1]) * 8 + 3 + 2 * dirs[d][0]] = 1;
    }
    int fl[64];
    CHECK(picco_rev_flips(&g, 1, 3 * 8 + 3, fl) == 8);
    CHECK(picco_rev_place(&g, 3 * 8 + 3) == 8);
    CHECK(picco_rev_count(&g, -1) == 0);
    /* White wiped out: game over, black wins. */
    CHECK(picco_rev_status(&g) == PICCO_REV_OVER);
    CHECK(picco_rev_winner(&g) == 1);

    /* Long bracket flips the whole run; gap or edge stops it. */
    clear_board(&g);
    g.board[0 * 8 + 1] = -1; g.board[0 * 8 + 2] = -1;
    g.board[0 * 8 + 3] = -1; g.board[0 * 8 + 4] = 1;
    CHECK(picco_rev_flips(&g, 1, 0, NULL) == 3);
    g.board[0 * 8 + 2] = 0;
    CHECK(picco_rev_flips(&g, 1, 0, NULL) == 0);

    /* Pass: side with no move passes, other side plays again. */
    clear_board(&g);
    g.board[0] = 1; g.board[1] = -1;       /* black can play idx 2 */
    g.side = -1;                            /* white: no bracket */
    CHECK(picco_rev_legal(&g, -1, NULL) == 0);
    CHECK(picco_rev_legal(&g, 1, NULL) == 1);
    CHECK(picco_rev_status(&g) == PICCO_REV_PLAYING);
    CHECK(picco_rev_maybe_pass(&g) == 1);
    CHECK(g.side == 1 && g.passed == -1);
    CHECK(picco_rev_maybe_pass(&g) == 0);   /* black has a move */

    /* Corner play from that setup ends it: black flips the last. */
    clear_board(&g);
    g.board[1] = -1; g.board[2] = 1; g.side = 1;
    CHECK(picco_rev_place(&g, 0) == 1);
    CHECK(picco_rev_status(&g) == PICCO_REV_OVER);
    CHECK(picco_rev_winner(&g) == 1);

    /* Full board draw. */
    clear_board(&g);
    for (int i = 0; i < 64; i++) g.board[i] = i < 32 ? 1 : -1;
    g.moves = 60;
    CHECK(picco_rev_status(&g) == PICCO_REV_OVER);
    CHECK(picco_rev_winner(&g) == 0);

    /* Undo restores board, side, counts (full round in UI loops). */
    memset(&g, 0, sizeof(g));
    picco_rev_init(&g, 1, 2);
    CHECK(picco_rev_undo(&g) == 0);
    picco_rev_place(&g, 2 * 8 + 3);
    int ai = picco_rev_ai_move(&g);
    CHECK(ai >= 0 && picco_rev_place(&g, ai) > 0);
    CHECK(g.moves == 2 && g.side == 1);
    CHECK(picco_rev_undo(&g) == 1 && g.side == -1);
    CHECK(picco_rev_undo(&g) == 1 && g.side == 1);
    CHECK(picco_rev_count(&g, 1) == 2 && picco_rev_count(&g, -1) == 2);
    CHECK(g.last == -1 && g.moves == 0);

    /* AI always legal, all difficulties, full games terminate. */
    for (int diff = 0; diff < 3; diff++) {
        memset(&g, 0, sizeof(g));
        g.rng = 12345u + (uint32_t)diff;
        picco_rev_init(&g, diff == 1 ? -1 : 1, diff);
        int guard = 0;
        while (picco_rev_status(&g) == PICCO_REV_PLAYING && guard++ < 200) {
            if (picco_rev_maybe_pass(&g)) continue;
            int mv = picco_rev_ai_move(&g);
            CHECK(mv >= 0);
            CHECK(picco_rev_flips(&g, g.side, mv, NULL) > 0);
            CHECK(picco_rev_place(&g, mv) > 0);
        }
        CHECK(picco_rev_status(&g) == PICCO_REV_OVER);
        CHECK(picco_rev_count(&g, 1) + picco_rev_count(&g, -1) >= 4);
    }

    /* Hard AI takes the corner when offered. */
    clear_board(&g);
    g.difficulty = 2; g.human = 1; g.side = -1;
    g.board[1] = 1; g.board[2] = -1;       /* white can take corner 0 */
    g.board[4 * 8 + 4] = -1; g.board[4 * 8 + 5] = 1;
    g.board[4 * 8 + 6] = 1; g.board[4 * 8 + 7] = -1;
    CHECK(picco_rev_ai_move(&g) == 0);

    /* Hint = AI move for side to move, legal. */
    memset(&g, 0, sizeof(g));
    picco_rev_init(&g, 1, 1);
    int hint = picco_rev_ai_move(&g);
    CHECK(hint >= 0 && picco_rev_flips(&g, 1, hint, NULL) > 0);

    /* Save roundtrip mid-game + corruption rejection. */
    memset(&g, 0, sizeof(g));
    g.wins = 3; g.losses = 2; g.draws = 1;
    picco_rev_init(&g, -1, 2);
    picco_rev_place(&g, 2 * 8 + 3);
    picco_rev_place(&g, picco_rev_ai_move(&g));
    uint8_t buf[PICCO_REV_SAVE_MAX];
    int len = picco_rev_pack(&g, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_REV_SAVE_MAX);
    picco_rev_t h;
    memset(&h, 0, sizeof(h));
    CHECK(picco_rev_unpack(&h, buf, len) == 1);
    CHECK(memcmp(h.board, g.board, 64) == 0);
    CHECK(h.side == g.side && h.human == -1 && h.difficulty == 2);
    CHECK(h.wins == 3 && h.losses == 2 && h.draws == 1);
    CHECK(h.moves == g.moves && h.hist_n == g.hist_n);
    buf[10] ^= 0xFF;
    CHECK(picco_rev_unpack(&h, buf, len) == 0);
    CHECK(picco_rev_unpack(&h, buf, len - 1) == 0);

    /* Tally survives init (new game). */
    picco_rev_init(&h, 1, 0);
    CHECK(h.wins == 3 && h.moves == 0);

    if (fails) { printf("%d reversi failures\n", fails); return 1; }
    printf("all reversi tests passed\n");
    return 0;
}
