#include <stdio.h>
#include <string.h>
#include "../picco_c4.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void drop_seq(picco_c4_t *g, const int *cols, int n)
{
    for (int i = 0; i < n; i++) CHECK(picco_c4_drop(g, cols[i]) >= 0);
}

int main(void)
{
    picco_c4_t g;

    /* Gravity + alternation + full column refusal. */
    picco_c4_init(&g, 1, 1);
    CHECK(g.side == 1 && g.human == 1);
    CHECK(picco_c4_drop(&g, 3) == 0);
    CHECK(g.board[0 * 7 + 3] == 1 && g.side == -1);
    CHECK(picco_c4_drop(&g, 3) == 1);
    CHECK(g.board[1 * 7 + 3] == -1 && g.side == 1);
    CHECK(picco_c4_drop(&g, -1) == -1 && picco_c4_drop(&g, 7) == -1);
    for (int i = 0; i < 4; i++) CHECK(picco_c4_drop(&g, 3) >= 0);
    CHECK(picco_c4_drop(&g, 3) == -1);          /* column full */

    /* Wins: horizontal, vertical, both diagonals; win cells marked. */
    picco_c4_init(&g, 1, 1);
    { const int s[] = {0,0,1,1,2,2,3}; drop_seq(&g, s, 7); }
    CHECK(picco_c4_status(&g) == PICCO_C4_WON);
    CHECK(g.winner == 1);
    for (int c = 0; c < 4; c++) CHECK(g.win[0 * 7 + c] == 1);
    CHECK(picco_c4_drop(&g, 4) == -1);          /* no drops after win */

    picco_c4_init(&g, 1, 1);
    { const int s[] = {2,3,2,3,2,3,2}; drop_seq(&g, s, 7); }
    CHECK(picco_c4_status(&g) == PICCO_C4_WON && g.winner == 1);
    for (int r = 0; r < 4; r++) CHECK(g.win[r * 7 + 2] == 1);

    picco_c4_init(&g, 1, 1);                    /* rising diagonal */
    { const int s[] = {0,1,1,2,3,2,2,3,4,3,3}; drop_seq(&g, s, 11); }
    CHECK(picco_c4_status(&g) == PICCO_C4_WON && g.winner == 1);
    CHECK(g.win[0] && g.win[1 * 7 + 1] && g.win[2 * 7 + 2] &&
          g.win[3 * 7 + 3]);

    picco_c4_init(&g, 1, 1);                    /* falling diagonal */
    { const int s[] = {3,2,2,1,0,1,1,0,4,0,0}; drop_seq(&g, s, 11); }
    CHECK(picco_c4_status(&g) == PICCO_C4_WON && g.winner == 1);
    CHECK(g.win[3] && g.win[1 * 7 + 2] && g.win[2 * 7 + 1] &&
          g.win[3 * 7 + 0]);

    /* Draw: fill a known no-four pattern (pairs pattern). */
    picco_c4_init(&g, 1, 1);
    {
        static const int pat[6][7] = {
            {1,1,-1,-1,1,1,-1}, {-1,-1,1,1,-1,-1,1},
            {1,1,-1,-1,1,1,-1}, {-1,-1,1,1,-1,-1,1},
            {1,1,-1,-1,1,1,-1}, {-1,-1,1,1,-1,-1,1},
        };
        for (int r = 0; r < 6; r++)
            for (int c = 0; c < 7; c++) g.board[r * 7 + c] = (int8_t)pat[r][c];
        g.moves = 42;
        CHECK(picco_c4_status(&g) == PICCO_C4_DRAW);
        CHECK(g.winner == 0);
    }

    /* AI takes the win, and blocks an open three (medium+hard). */
    for (int diff = 1; diff <= 2; diff++) {
        picco_c4_init(&g, 1, diff);             /* dash (-1) to move */
        { const int s[] = {0,4,1,5,2,6}; drop_seq(&g, s, 6); }
        /* human threatens 0-1-2 + col3; dash has 4-5-6 + col3 too:
         * col3 wins for dash outright, so AI must take it. */
        CHECK(picco_c4_ai_col(&g) == 3);
        picco_c4_init(&g, 1, diff);
        { const int s[] = {0,6,1,6,2,5}; drop_seq(&g, s, 6); }
        CHECK(picco_c4_ai_col(&g) == 3);        /* block the three */
    }
    /* Easy still returns a legal column. */
    picco_c4_init(&g, 1, 0);
    { const int s[] = {3}; drop_seq(&g, s, 1); }
    { int c = picco_c4_ai_col(&g); CHECK(c >= 0 && c < 7); }

    /* Undo removes last disc, restores side, clears win. */
    picco_c4_init(&g, 1, 1);
    { const int s[] = {0,0,1,1,2,2,3}; drop_seq(&g, s, 7); }
    CHECK(picco_c4_status(&g) == PICCO_C4_WON);
    CHECK(picco_c4_undo(&g));
    CHECK(picco_c4_status(&g) == PICCO_C4_PLAYING && g.winner == 0);
    CHECK(g.side == 1 && g.board[3] == 0 && g.moves == 6);
    CHECK(picco_c4_undo(&g) && g.side == -1 && g.board[1 * 7 + 2] == 0);
    picco_c4_init(&g, 1, 1);
    CHECK(!picco_c4_undo(&g));

    /* First player: human=-1 means dash (+1) opens. */
    picco_c4_init(&g, -1, 2);
    CHECK(g.human == -1 && g.side == 1 && g.difficulty == 2);

    /* Pack/unpack round-trip incl. score; corrupt blob rejected. */
    picco_c4_init(&g, -1, 2);
    { const int s[] = {3,3,2,4,2}; drop_seq(&g, s, 5); }
    g.wins = 3; g.losses = 2; g.draws = 1;
    uint8_t buf[PICCO_C4_SAVE_MAX];
    int len = picco_c4_pack(&g, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_C4_SAVE_MAX);
    picco_c4_t h;
    CHECK(picco_c4_unpack(&h, buf, len));
    CHECK(memcmp(h.board, g.board, sizeof(g.board)) == 0);
    CHECK(h.side == g.side && h.human == -1 && h.difficulty == 2);
    CHECK(h.wins == 3 && h.losses == 2 && h.draws == 1);
    CHECK(h.moves == 5 && h.hist_n == 5);
    buf[len / 2] ^= 0xFF;
    CHECK(!picco_c4_unpack(&h, buf, len));
    CHECK(!picco_c4_unpack(&h, buf, 3));

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all c4 tests passed\n");
    return 0;
}
