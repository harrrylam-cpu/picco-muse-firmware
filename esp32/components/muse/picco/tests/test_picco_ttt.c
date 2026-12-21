#include <stdio.h>
#include <string.h>
#include "../picco_ttt.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void seq(picco_ttt_t *g, const int *cells, int n)
{
    for (int i = 0; i < n; i++) CHECK(picco_ttt_place(g, cells[i]) == 1);
}

/* Exhaustive: hard AI (side -1) must never lose, either first player. */
static int hard_losses;
static void exhaustive(picco_ttt_t *g)
{
    int st = picco_ttt_status(g);
    if (st != PICCO_TTT_PLAYING) {
        if (g->winner == 1) hard_losses++;   /* human X won: bug */
        return;
    }
    if (g->side == -1) {
        int cell = picco_ttt_ai_cell(g);
        CHECK(cell >= 0 && cell < 9 && !g->board[cell]);
        picco_ttt_place(g, cell);
        exhaustive(g);
        picco_ttt_undo(g);
        return;
    }
    for (int c = 0; c < 9; c++) {
        if (g->board[c]) continue;
        picco_ttt_place(g, c);
        exhaustive(g);
        picco_ttt_undo(g);
    }
}

int main(void)
{
    picco_ttt_t g;
    memset(&g, 0, sizeof(g));

    /* Human is X (+1), dash O (-1); first player selectable. */
    picco_ttt_init(&g, 1, 1);
    CHECK(g.side == 1 && g.first == 1 && g.moves == 0);
    CHECK(picco_ttt_place(&g, 4) == 1);
    CHECK(g.board[4] == 1 && g.side == -1);
    CHECK(picco_ttt_place(&g, 4) == 0);          /* occupied */
    CHECK(picco_ttt_place(&g, -1) == 0 && picco_ttt_place(&g, 9) == 0);
    CHECK(picco_ttt_undo(&g) == 1);
    CHECK(g.board[4] == 0 && g.side == 1 && g.moves == 0);
    CHECK(picco_ttt_undo(&g) == 0);

    picco_ttt_init(&g, 0, 2);                    /* dash first */
    CHECK(g.side == -1 && g.first == -1);

    /* All 8 win lines for X, win cells marked, no play after. */
    static const int lines[8][3] = {
        {0,1,2},{3,4,5},{6,7,8},{0,3,6},
        {1,4,7},{2,5,8},{0,4,8},{2,4,6},
    };
    for (int L = 0; L < 8; L++) {
        picco_ttt_init(&g, 1, 1);
        /* O fillers: first two cells not on the line. */
        int fill[2], fn = 0;
        for (int c = 0; c < 9 && fn < 2; c++) {
            if (c == lines[L][0] || c == lines[L][1] ||
                c == lines[L][2]) continue;
            fill[fn++] = c;
        }
        const int s[5] = {lines[L][0], fill[0], lines[L][1], fill[1],
                          lines[L][2]};
        seq(&g, s, 5);
        CHECK(picco_ttt_status(&g) == PICCO_TTT_WON);
        CHECK(g.winner == 1);
        for (int k = 0; k < 3; k++) CHECK(g.win[lines[L][k]] == 1);
        int empty = -1;
        for (int c = 0; c < 9; c++) if (!g.board[c]) empty = c;
        CHECK(picco_ttt_place(&g, empty) == 0);
        /* Undo the winning move: game reopens, marks clear. */
        CHECK(picco_ttt_undo(&g) == 1);
        CHECK(picco_ttt_status(&g) == PICCO_TTT_PLAYING && !g.winner);
        for (int c = 0; c < 9; c++) CHECK(g.win[c] == 0);
    }

    /* O win. */
    picco_ttt_init(&g, 1, 1);
    { const int s[] = {0,3,1,4,8,5}; seq(&g, s, 6); }
    CHECK(picco_ttt_status(&g) == PICCO_TTT_WON && g.winner == -1);
    CHECK(g.win[3] && g.win[4] && g.win[5]);

    /* Draw: X O X / X O O / O X X */
    picco_ttt_init(&g, 1, 1);
    { const int s[] = {0,1,2,4,3,5,7,6,8}; seq(&g, s, 9); }
    CHECK(picco_ttt_status(&g) == PICCO_TTT_DRAW && !g.winner);
    CHECK(picco_ttt_ai_cell(&g) == -1);

    /* Medium + hard take the win, and block the loss. */
    for (int diff = 1; diff <= 2; diff++) {
        picco_ttt_init(&g, 1, diff);             /* O to move, wins at 5 */
        { const int s[] = {0,3,1,4,8}; seq(&g, s, 5); }
        CHECK(g.side == -1);
        CHECK(picco_ttt_ai_cell(&g) == 5);

        picco_ttt_init(&g, 1, diff);             /* X threatens 2 */
        { const int s[] = {0,4,1}; seq(&g, s, 3); }
        CHECK(picco_ttt_ai_cell(&g) == 2);
    }

    /* Easy returns a legal empty cell and varies with the seed. */
    {
        int seen[9] = {0};
        for (int i = 0; i < 60; i++) {
            memset(&g, 0, sizeof(g));
            g.rng = 12345u + (uint32_t)i * 977u;
            picco_ttt_init(&g, 0, 0);
            int c = picco_ttt_ai_cell(&g);
            CHECK(c >= 0 && c < 9 && !g.board[c]);
            if (c >= 0 && c < 9) seen[c]++;
        }
        int distinct = 0;
        for (int c = 0; c < 9; c++) if (seen[c]) distinct++;
        CHECK(distinct >= 4);                    /* random-ish */
    }

    /* Hard never loses: exhaustive both first players. */
    hard_losses = 0;
    picco_ttt_init(&g, 1, 2);
    exhaustive(&g);
    CHECK(hard_losses == 0);
    picco_ttt_init(&g, 0, 2);
    exhaustive(&g);
    CHECK(hard_losses == 0);
    CHECK(g.moves == 0);                         /* undo restored */

    /* Tally survives re-init. */
    memset(&g, 0, sizeof(g));
    g.wins = 3; g.losses = 2; g.draws = 1;
    picco_ttt_init(&g, 1, 1);
    CHECK(g.wins == 3 && g.losses == 2 && g.draws == 1);

    /* Save round-trip + corruption rejected. */
    picco_ttt_init(&g, 0, 2);
    { const int s[] = {4,0,8}; seq(&g, s, 3); }
    g.wins = 7; g.losses = 5; g.draws = 4;
    uint8_t buf[PICCO_TTT_SAVE_MAX];
    int len = picco_ttt_pack(&g, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_TTT_SAVE_MAX);
    picco_ttt_t back;
    memset(&back, 0, sizeof(back));
    CHECK(picco_ttt_unpack(&back, buf, len) == 1);
    CHECK(memcmp(back.board, g.board, 9) == 0);
    CHECK(back.side == g.side && back.first == -1);
    CHECK(back.difficulty == 2 && back.moves == 3);
    CHECK(back.wins == 7 && back.losses == 5 && back.draws == 4);
    CHECK(back.hist_n == 3 && back.hist[0] == 4);
    buf[6] ^= 0x40;
    CHECK(picco_ttt_unpack(&back, buf, len) == 0);
    CHECK(picco_ttt_unpack(&back, buf, len - 1) == 0);

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all ttt tests passed\n");
    return 0;
}
