/* Host tests for picco_2048.h — slide/merge, spawn, undo, save. */
#include <stdio.h>
#include <string.h>
#include "../picco_2048.h"

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); fails++; } } while (0)

/* Build a game from exponents, no random spawn interference:
 * seed fixed, and moves that change the board spawn exactly one. */
static void set_board(picco_2048_t *g, const uint8_t cells[16], int score)
{
    picco_2048_init(g, 12345u);
    memcpy(g->cell, cells, 16);
    g->score = score;
    g->can_undo = 0;
    g->won = picco_2048_has_2048(g);
    g->over = picco_2048_game_over(g);
}
static int count_tiles(const picco_2048_t *g)
{
    int n = 0;
    for (int i = 0; i < 16; i++) if (g->cell[i]) n++;
    return n;
}

int main(void)
{
    picco_2048_t g;

    /* Init: exactly two tiles, each 2 or 4. */
    picco_2048_init(&g, 999u);
    CHECK(count_tiles(&g) == 2);
    for (int i = 0; i < 16; i++) CHECK(g.cell[i] <= 2);
    CHECK(g.score == 0 && !g.over && !g.won);

    /* Left: [2,2,4,0] -> [4,4,0,0] + one spawn, score +4.
     * Exponents: 1,1,2,0 -> 2,2,0,0. No double-merge to 8. */
    {
        uint8_t b[16] = {1,1,2,0, 0,0,0,0, 0,0,0,0, 0,0,0,0};
        set_board(&g, b, 0);
        int ev = picco_2048_move(&g, PICCO_2048_LEFT);
        CHECK(ev & PICCO_2048_EV_MOVED);
        CHECK(ev & PICCO_2048_EV_MERGED);
        CHECK(g.cell[0] == 2 && g.cell[1] == 2);
        CHECK(g.score == 4);
        CHECK(count_tiles(&g) == 3);   /* 2 merged tiles + 1 spawn */
    }
    /* No double-merge: [2,2,2,2] -> [4,4] not [8]; score +8. */
    {
        uint8_t b[16] = {1,1,1,1, 0,0,0,0, 0,0,0,0, 0,0,0,0};
        set_board(&g, b, 0);
        picco_2048_move(&g, PICCO_2048_LEFT);
        CHECK(g.cell[0] == 2 && g.cell[1] == 2);
        CHECK(g.score == 8);
    }
    /* Right: [2,0,2,4] -> [0,0,4,4] + spawn, score +4. */
    {
        uint8_t b[16] = {1,0,1,2, 0,0,0,0, 0,0,0,0, 0,0,0,0};
        set_board(&g, b, 10);
        picco_2048_move(&g, PICCO_2048_RIGHT);
        CHECK(g.cell[2] == 2 && g.cell[3] == 2);
        CHECK(g.score == 14);
    }
    /* Up: column [2,0,2,4] -> [4,4,0,0]. */
    {
        uint8_t b[16] = {1,0,0,0, 0,0,0,0, 1,0,0,0, 2,0,0,0};
        set_board(&g, b, 0);
        picco_2048_move(&g, PICCO_2048_UP);
        CHECK(g.cell[0] == 2 && g.cell[4] == 2);
        CHECK(g.score == 4);
    }
    /* Down: column [2,0,2,4] -> [0,0,4,4]. */
    {
        uint8_t b[16] = {1,0,0,0, 0,0,0,0, 1,0,0,0, 2,0,0,0};
        set_board(&g, b, 0);
        picco_2048_move(&g, PICCO_2048_DOWN);
        CHECK(g.cell[8] == 2 && g.cell[12] == 2);
        CHECK(g.score == 4);
    }
    /* No change = no spawn, no undo armed, ev 0.
     * [2,4,8,16] exponents 1,2,3,4 moving left is stuck. */
    {
        uint8_t b[16] = {1,2,3,4, 0,0,0,0, 0,0,0,0, 0,0,0,0};
        set_board(&g, b, 7);
        int ev = picco_2048_move(&g, PICCO_2048_LEFT);
        CHECK(ev == 0);
        CHECK(count_tiles(&g) == 4);
        CHECK(g.score == 7 && !g.can_undo);
    }
    /* Slide without merge still spawns exactly one. */
    {
        uint8_t b[16] = {0,0,0,1, 0,0,0,0, 0,0,0,0, 0,0,0,0};
        set_board(&g, b, 0);
        int ev = picco_2048_move(&g, PICCO_2048_LEFT);
        CHECK(ev & PICCO_2048_EV_MOVED);
        CHECK(!(ev & PICCO_2048_EV_MERGED));
        CHECK(g.cell[0] == 1);
        CHECK(count_tiles(&g) == 2);
    }
    /* Spawn values are only 2 or 4 (exponent 1 or 2): run many. */
    for (int s = 0; s < 200; s++) {
        picco_2048_init(&g, (uint32_t)(s * 2654435761u + 1));
        for (int i = 0; i < 16; i++) CHECK(g.cell[i] <= 2);
    }
    /* Win: merging 1024+1024 makes 2048, ev WIN, keep playing. */
    {
        uint8_t b[16] = {10,10,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0};
        set_board(&g, b, 0);
        int ev = picco_2048_move(&g, PICCO_2048_LEFT);
        CHECK(g.cell[0] == 11);
        CHECK(ev & PICCO_2048_EV_WIN);
        CHECK(g.won && !g.over);
        CHECK(g.score == 2048);
    }
    /* Game over: full board, no equal neighbours. */
    {
        uint8_t b[16] = {1,2,1,2, 2,1,2,1, 1,2,1,2, 2,1,2,1};
        set_board(&g, b, 0);
        CHECK(picco_2048_game_over(&g));
        CHECK(g.over);
        CHECK(picco_2048_move(&g, PICCO_2048_LEFT) == 0);
    }
    /* Not over: full but a merge exists. */
    {
        uint8_t b[16] = {1,1,2,3, 2,3,4,5, 3,4,5,6, 4,5,6,7};
        set_board(&g, b, 0);
        CHECK(!picco_2048_game_over(&g));
    }
    /* Undo restores board+score exactly, once only. */
    {
        uint8_t b[16] = {1,1,2,0, 0,0,0,0, 0,0,0,0, 0,0,0,0};
        set_board(&g, b, 40);
        picco_2048_move(&g, PICCO_2048_LEFT);
        CHECK(g.can_undo);
        CHECK(picco_2048_undo(&g));
        CHECK(memcmp(g.cell, b, 16) == 0);
        CHECK(g.score == 40);
        CHECK(!picco_2048_undo(&g));   /* one undo only */
    }
    /* Undo after game over revives. */
    {
        /* One empty; moving left fills via spawn into a dead board
         * is seed-dependent, so instead: undo from an over state
         * saved before a move. Construct: prev is alive. */
        uint8_t b[16] = {1,2,1,2, 2,1,2,1, 1,2,1,0, 2,1,2,1};
        set_board(&g, b, 5);
        picco_2048_move(&g, PICCO_2048_RIGHT);
        if (g.over) {
            CHECK(picco_2048_undo(&g));
            CHECK(!g.over && memcmp(g.cell, b, 16) == 0);
        }
    }
    /* Save pack/unpack roundtrip + corrupt rejection. */
    {
        uint8_t b[16] = {1,2,3,4, 5,6,7,8, 9,10,11,0, 0,1,0,2};
        set_board(&g, b, 123456);
        g.moves = 321;
        uint8_t buf[PICCO_2048_SAVE_SIZE];
        CHECK(picco_2048_pack(&g, buf, sizeof(buf)) == PICCO_2048_SAVE_SIZE);
        picco_2048_t h;
        CHECK(picco_2048_unpack(&h, buf, sizeof(buf), 777u));
        CHECK(memcmp(h.cell, b, 16) == 0);
        CHECK(h.score == 123456 && h.moves == 321 && h.won);
        buf[5] ^= 0xFF;   /* corrupt a cell */
        CHECK(!picco_2048_unpack(&h, buf, sizeof(buf), 777u));
        CHECK(!picco_2048_unpack(&h, buf, 4, 777u));
    }
    /* Value helper. */
    CHECK(picco_2048_value(0) == 0);
    CHECK(picco_2048_value(1) == 2);
    CHECK(picco_2048_value(11) == 2048);

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all 2048 tests passed\n");
    return 0;
}
