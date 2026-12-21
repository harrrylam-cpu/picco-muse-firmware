/* Host tests for Tangram logic (picco_tangram.h). */
#include <stdio.h>
#include <string.h>
#include "../picco_tangram.h"

static int fails = 0;
#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); fails++; } \
} while (0)

int main(void)
{
    /* Piece areas: atoms are quarter unit squares; total must be the
     * classic tangram area (16 unit squares = 64 atoms). */
    static const int want_atoms[PICCO_TG_PIECES] = {16, 16, 8, 4, 4, 8, 8};
    int total = 0;
    for (int p = 0; p < PICCO_TG_PIECES; p++) {
        CHECK(picco_tg_piece_atoms(p) == want_atoms[p]);
        total += picco_tg_piece_atoms(p);
        /* Every orientation keeps the same atom count. */
        for (int o = 0; o < 8; o++) {
            int8_t atoms[16][3];
            int n = picco_tg_piece_atom_offsets(p, o, atoms);
            CHECK(n == want_atoms[p]);
        }
    }
    CHECK(total == 64);
    CHECK(PICCO_TG_PUZZLES >= 20);

    /* Every stored solution tiles its silhouette exactly: all pieces
     * in board, no overlaps, coverage == silhouette, win detected. */
    for (int z = 0; z < PICCO_TG_PUZZLES; z++) {
        picco_tg_t g;
        picco_tg_init(&g, z);
        CHECK(picco_tg_silhouette_atoms(&g) == 64);
        CHECK(!picco_tg_solved(&g));
        for (int p = 0; p < PICCO_TG_PIECES; p++) {
            int o, x, y;
            picco_tg_solution(&g, p, &o, &x, &y);
            CHECK(picco_tg_place(&g, p, o, x, y));
        }
        CHECK(picco_tg_solved(&g));
        CHECK(g.solved_mask & (1u << z));
        /* Lifting one piece un-solves; replacing it re-solves. */
        picco_tg_lift(&g, 3);
        CHECK(!picco_tg_solved(&g));
        int o, x, y;
        picco_tg_solution(&g, 3, &o, &x, &y);
        CHECK(picco_tg_place(&g, 3, o, x, y));
        CHECK(picco_tg_solved(&g));
    }

    /* Placement rules: out of board and overlap refused, a legal
     * spot outside the silhouette is allowed (staging area). */
    {
        picco_tg_t g;
        picco_tg_init(&g, 0);
        CHECK(!picco_tg_place(&g, 0, 0, -1, 0));
        CHECK(!picco_tg_place(&g, 0, 0, PICCO_TG_W - 2, 0));
        CHECK(!picco_tg_place(&g, 0, 0, 0, PICCO_TG_H - 1));
        CHECK(picco_tg_place(&g, 0, 0, 0, 0));
        CHECK(!picco_tg_place(&g, 1, 0, 0, 0));      /* overlap */
        CHECK(!picco_tg_place(&g, 0, 0, 5, 5));      /* already placed */
        picco_tg_lift(&g, 0);
        CHECK(picco_tg_place(&g, 0, 0, 0, 0));
        /* Preview validity agrees with place(). */
        CHECK(picco_tg_can_place(&g, 3, 0, 8, 8) ==
              picco_tg_place(&g, 3, 0, 8, 8));
    }

    /* Hint points at a piece that is not yet in a solution spot and
     * gives a placement that is part of the stored solution. */
    {
        picco_tg_t g;
        picco_tg_init(&g, 1);
        int p, o, x, y;
        CHECK(picco_tg_hint(&g, &p, &o, &x, &y));
        int so, sx, sy;
        picco_tg_solution(&g, p, &so, &sx, &sy);
        CHECK(o == so && x == sx && y == sy);
        /* Place everything by hint: must solve. */
        for (int i = 0; i < PICCO_TG_PIECES; i++) {
            CHECK(picco_tg_hint(&g, &p, &o, &x, &y));
            CHECK(picco_tg_place(&g, p, o, x, y));
        }
        CHECK(picco_tg_solved(&g));
        CHECK(!picco_tg_hint(&g, &p, &o, &x, &y));
    }

    /* Clear lifts everything but keeps solved progress. */
    {
        picco_tg_t g;
        picco_tg_init(&g, 2);
        for (int p = 0; p < PICCO_TG_PIECES; p++) {
            int o, x, y;
            picco_tg_solution(&g, p, &o, &x, &y);
            CHECK(picco_tg_place(&g, p, o, x, y));
        }
        CHECK(picco_tg_solved(&g));
        picco_tg_clear(&g);
        CHECK(!picco_tg_solved(&g));
        CHECK(g.solved_mask & (1u << 2));
        for (int p = 0; p < PICCO_TG_PIECES; p++)
            CHECK(!g.placed[p]);
    }

    /* Save roundtrip mid-puzzle + corruption rejection. */
    {
        picco_tg_t g, h;
        picco_tg_init(&g, 3);
        g.solved_mask = 0x5u;
        int o, x, y;
        picco_tg_solution(&g, 0, &o, &x, &y);
        CHECK(picco_tg_place(&g, 0, o, x, y));
        CHECK(picco_tg_place(&g, 6, 2, 0, PICCO_TG_H - 3));
        uint8_t buf[PICCO_TG_SAVE_MAX];
        int len = picco_tg_pack(&g, buf, sizeof(buf));
        CHECK(len > 0);
        memset(&h, 0, sizeof(h));
        CHECK(picco_tg_unpack(&h, buf, len));
        CHECK(h.puzzle == g.puzzle);
        CHECK(h.solved_mask == g.solved_mask);
        CHECK(memcmp(h.placed, g.placed, sizeof(g.placed)) == 0);
        CHECK(memcmp(h.orient, g.orient, sizeof(g.orient)) == 0);
        CHECK(memcmp(h.px, g.px, sizeof(g.px)) == 0);
        CHECK(memcmp(h.py, g.py, sizeof(g.py)) == 0);
        buf[len / 2] ^= 0x40;
        CHECK(!picco_tg_unpack(&h, buf, len));
        CHECK(!picco_tg_unpack(&h, buf, len - 1));
        CHECK(!picco_tg_unpack(&h, buf, 0));
    }

    if (fails) { printf("%d tangram failures\n", fails); return 1; }
    printf("all tangram tests passed\n");
    return 0;
}
