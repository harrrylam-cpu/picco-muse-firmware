/* Host tests for Block Corners logic (picco_corners.h). */
#include <stdio.h>
#include <string.h>
#include "../picco_corners.h"

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); fails++; } } while (0)

int main(void)
{
    /* Piece set: 21 pieces, 89 squares, sizes 1,1x2,2x3,3x4,12x5. */
    CHECK(PICCO_BC_PIECES == 21);
    int total = 0, by_size[6] = {0};
    for (int p = 0; p < PICCO_BC_PIECES; p++) {
        int n = picco_bc_piece_size(p);
        CHECK(n >= 1 && n <= 5);
        total += n;
        by_size[n]++;
        /* cells distinct and connected-ish (each cell has a neighbour
         * unless monomino) */
        int8_t cells[5][2];
        CHECK(picco_bc_piece_cells(p, 0, cells) == n);
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++)
                CHECK(cells[i][0] != cells[j][0] ||
                      cells[i][1] != cells[j][1]);
    }
    CHECK(total == 89);
    CHECK(by_size[1] == 1 && by_size[2] == 1 && by_size[3] == 2 &&
          by_size[4] == 5 && by_size[5] == 12);

    /* Orientations: 8 transforms, monomino always 1 cell at origin,
     * rotation cycles back after 4. */
    for (int o = 0; o < 8; o++) {
        int8_t cells[5][2];
        CHECK(picco_bc_piece_cells(0, o, cells) == 1);
        CHECK(cells[0][0] == 0 && cells[0][1] == 0);
    }
    {
        int8_t a[5][2], b[5][2];
        int n = picco_bc_piece_cells(20, 0, a);   /* P pentomino */
        CHECK(n == 5);
        picco_bc_piece_cells(20, 4, b);           /* flip only */
        int same = 1;
        for (int i = 0; i < n; i++) {
            int found = 0;
            for (int j = 0; j < n; j++)
                if (a[i][0] == b[j][0] && a[i][1] == b[j][1]) found = 1;
            if (!found) same = 0;
        }
        CHECK(!same);                             /* P is chiral-ish */
    }

    picco_bc_t g;
    picco_bc_init(&g, 12345);
    CHECK(g.turn == 0 && !g.over);
    for (int p = 0; p < 4; p++) {
        CHECK(picco_bc_squares_left(&g, p) == 89);
        CHECK(picco_bc_pieces_left(&g, p) == 21);
    }

    /* First move must cover own start corner (player 0 = 0,0). */
    int big = 11;   /* L pentomino, covers origin in orientation 0 */
    CHECK(big >= 0);
    CHECK(picco_bc_legal(&g, 0, big, 0, 5, 5) == 0);   /* not corner */
    CHECK(picco_bc_legal(&g, 0, big, 0, 0, 0) == 1);   /* covers 0,0 */
    CHECK(picco_bc_legal(&g, 0, big, 0, -1, 0) == 0);  /* off board */
    CHECK(picco_bc_place(&g, 0, big, 0, 5, 5) == 0);
    CHECK(g.turn == 0);                                  /* not consumed */
    CHECK(picco_bc_place(&g, 0, big, 0, 0, 0) == 1);
    CHECK(g.turn == 1);
    CHECK(picco_bc_squares_left(&g, 0) == 84);
    CHECK(g.board[0][0] == 1);

    /* Overlap + reuse refused. */
    CHECK(picco_bc_legal(&g, 1, big, 4, 18, 0) == 1);  /* flipped, covers 19,0 */
    CHECK(picco_bc_place(&g, 1, big, 4, 18, 0) == 1);
    /* AI turns for 2,3 then back to 0 via ai_move. */
    CHECK(picco_bc_ai_move(&g) == 1);
    CHECK(picco_bc_ai_move(&g) == 1);
    CHECK(g.turn == 0);
    CHECK(picco_bc_legal(&g, 0, big, 0, 3, 3) == 0);   /* piece used */

    /* Corner-touch rule: find a legal spot for some piece, then
     * verify an edge-adjacent-only spot is refused. Construct on a
     * fresh game with the monomino at corner. */
    picco_bc_t h;
    picco_bc_init(&h, 999);
    CHECK(picco_bc_place(&h, 0, 0, 0, 0, 0) == 1);     /* monomino */
    /* domino horizontal at (1,0): edge-touches own (0,0) -> illegal */
    int domino = -1, tromino_i = -1;
    for (int p = 0; p < PICCO_BC_PIECES; p++) {
        if (picco_bc_piece_size(p) == 2) domino = p;
    }
    CHECK(domino >= 0);
    CHECK(picco_bc_legal(&h, 0, domino, 0, 1, 0) == 0);
    /* domino at (1,1): diagonal touch only -> legal */
    CHECK(picco_bc_legal(&h, 0, domino, 0, 1, 1) == 1);
    /* domino far away: no corner touch -> illegal */
    CHECK(picco_bc_legal(&h, 0, domino, 0, 8, 8) == 0);
    /* overlap own cell -> illegal */
    CHECK(picco_bc_legal(&h, 0, domino, 0, 0, 0) == 0);
    (void)tromino_i;

    /* has_move / pass / end: empty-ish endgame by filling used. */
    picco_bc_t e;
    picco_bc_init(&e, 7);
    for (int p = 0; p < 4; p++)
        for (int i = 0; i < PICCO_BC_PIECES; i++) e.used[p][i] = 1;
    e.used[0][0] = 0;                     /* only monomino left */
    CHECK(picco_bc_has_move(&e, 0) == 1);
    CHECK(picco_bc_has_move(&e, 1) == 0);
    e.turn = 1;
    CHECK(picco_bc_pass(&e) == 1);        /* stuck player passes */
    CHECK(e.turn == 2 && !e.over);
    CHECK(picco_bc_pass(&e) == 1);
    CHECK(picco_bc_pass(&e) == 1);
    CHECK(e.turn == 0 && !e.over);        /* p0 still has a move */
    CHECK(picco_bc_pass(&e) == 0);        /* cannot pass with a move */
    CHECK(picco_bc_place(&e, 0, 0, 0, 0, 0) == 1);
    CHECK(e.over == 1);                   /* nobody can move */
    CHECK(picco_bc_squares_left(&e, 0) == 0);
    CHECK(picco_bc_winner(&e) == 0);

    /* Bonus: monomino last +15, all placed +15 more (classic). */
    CHECK(picco_bc_score(&e, 0) == 30);
    CHECK(picco_bc_score(&e, 1) == 15);   /* all placed, mono not last */

    /* Full AI game terminates, legal throughout, deterministic. */
    picco_bc_t a1, a2;
    picco_bc_init(&a1, 4242);
    picco_bc_init(&a2, 4242);
    int guard = 0;
    while (!a1.over && guard++ < 200) {
        int before = 0;
        for (int p = 0; p < 4; p++) before += picco_bc_squares_left(&a1, p);
        CHECK(picco_bc_ai_move(&a1) == 1);
        CHECK(picco_bc_ai_move(&a2) == 1);
        int after = 0;
        for (int p = 0; p < 4; p++) after += picco_bc_squares_left(&a1, p);
        CHECK(after <= before);
    }
    CHECK(a1.over);
    CHECK(guard < 200);
    CHECK(memcmp(a1.board, a2.board, sizeof(a1.board)) == 0);
    /* Every player placed a decent chunk (AI not degenerate). */
    for (int p = 0; p < 4; p++)
        CHECK(picco_bc_squares_left(&a1, p) < 45);
    int w = picco_bc_winner(&a1);
    CHECK(w >= 0 && w < 4);
    for (int p = 0; p < 4; p++)
        CHECK(picco_bc_score(&a1, w) >= picco_bc_score(&a1, p));

    /* Hint returns a legal human move. */
    {
        picco_bc_t hg;
        picco_bc_init(&hg, 555);
        int hp, ho, hx, hy;
        CHECK(picco_bc_hint(&hg, &hp, &ho, &hx, &hy) == 1);
        CHECK(picco_bc_legal(&hg, 0, hp, ho, hx, hy) == 1);
    }

    /* Save roundtrip mid-game + corruption rejected. */
    picco_bc_t s;
    picco_bc_init(&s, 31337);
    for (int i = 0; i < 9; i++) CHECK(picco_bc_ai_move(&s) == 1);
    s.wins = 3; s.played = 5;
    uint8_t buf[PICCO_BC_SAVE_MAX];
    int len = picco_bc_pack(&s, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_BC_SAVE_MAX);
    picco_bc_t r;
    memset(&r, 0xA5, sizeof(r));
    CHECK(picco_bc_unpack(&r, buf, len) == 1);
    CHECK(memcmp(r.board, s.board, sizeof(s.board)) == 0);
    CHECK(r.turn == s.turn && r.wins == 3 && r.played == 5);
    CHECK(r.rng == s.rng);
    buf[len / 2] ^= 0xFF;
    CHECK(picco_bc_unpack(&r, buf, len) == 0);
    CHECK(picco_bc_unpack(&r, buf, len - 3) == 0);
    CHECK(picco_bc_unpack(&r, buf, 4) == 0);

    if (fails) { printf("%d FAILS\n", fails); return 1; }
    printf("all corners tests passed\n");
    return 0;
}
