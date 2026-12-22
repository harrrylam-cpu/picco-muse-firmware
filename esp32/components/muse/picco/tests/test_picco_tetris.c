/* Host tests for picco_tetris.c pure logic. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_tetris.c \
 *      ../picco_tetris.c -o /tmp/t && /tmp/t
 */
#include "picco_tetris.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

/* Put a chosen piece in play at a chosen spot (next stays dealt). */
static void place(picco_tetris_t *g, int piece, int rot, int x, int y)
{
    g->piece = piece;
    g->rot = rot;
    g->x = x;
    g->y = y;
    g->over = false;
}

int main(void)
{
    picco_tetris_t g;
    picco_tetris_init(&g, 12345);
    CHECK(!g.over && g.score == 0 && g.lines == 0 && g.level == 1);
    CHECK(g.piece >= 0 && g.piece < 7 && g.next >= 0 && g.next < 7);
    CHECK(picco_tetris_fits(&g, g.x, g.y, g.rot));

    /* 7-bag: every block of seven dealt pieces is a permutation. */
    {
        picco_tetris_t b;
        picco_tetris_init(&b, 999);
        int dealt[14];
        dealt[0] = b.piece;
        dealt[1] = b.next;
        for (int i = 2; i < 14; i++) {
            /* Hard-drop on an empty board each time: never tops out
             * in 12 drops if we wipe the stack between locks. */
            memset(b.board, 0, sizeof(b.board));
            picco_tetris_hard_drop(&b);
            dealt[i] = b.next;
        }
        for (int bag = 0; bag < 2; bag++) {
            int seen[7] = {0};
            for (int i = 0; i < 7; i++) seen[dealt[bag * 7 + i]]++;
            for (int p = 0; p < 7; p++) CHECK(seen[p] == 1);
        }
        /* Same seed, same deal. */
        picco_tetris_t b2;
        picco_tetris_init(&b2, 999);
        CHECK(b2.piece == dealt[0] && b2.next == dealt[1]);
    }

    /* Movement stops at walls and the stack. */
    picco_tetris_init(&g, 7);
    place(&g, 2, 0, 1, 5);            /* T, leftmost cell at x=0 */
    CHECK(!picco_tetris_move(&g, -1) && g.x == 1);
    CHECK(picco_tetris_move(&g, 1) && g.x == 2);
    g.board[5][4] = 1;                /* stack cell right of the T bar */
    CHECK(!picco_tetris_move(&g, 1) && g.x == 2);

    /* Rotation: T turns clockwise; O is unchanged; the I kicks off
     * the left wall instead of refusing. */
    picco_tetris_init(&g, 7);
    place(&g, 2, 0, 4, 5);
    CHECK(picco_tetris_rotate(&g) && g.rot == 1);
    {
        int cells[4][2];
        picco_tetris_cells(2, 1, cells);   /* stem now points left */
        bool stem = false;
        for (int i = 0; i < 4; i++)
            if (cells[i][0] == -1 && cells[i][1] == 0) stem = true;
        CHECK(stem);
    }
    place(&g, 1, 0, 4, 5);
    {
        int a[4][2], b[4][2];
        picco_tetris_cells(1, 0, a);
        picco_tetris_cells(1, 3, b);
        CHECK(memcmp(a, b, sizeof(a)) == 0);
    }
    place(&g, 0, 1, 0, 5);            /* vertical I against left wall */
    CHECK(picco_tetris_rotate(&g) && g.rot == 2 && g.x >= 1);
    /* Buried piece cannot rotate at all. */
    memset(g.board, 1, sizeof(g.board));
    place(&g, 2, 0, 4, 5);
    CHECK(!picco_tetris_rotate(&g) && g.rot == 0);

    /* Ghost + hard drop: lands on the floor, +2/row, locks, spawns. */
    picco_tetris_init(&g, 7);
    place(&g, 1, 0, 4, 1);            /* O: cells y..y+1 */
    CHECK(picco_tetris_ghost_y(&g) == PICCO_TET_H - 2);
    int ev = picco_tetris_hard_drop(&g);
    CHECK(ev & PICCO_TET_EV_LOCKED);
    CHECK(!(ev & PICCO_TET_EV_OVER) && !g.over);
    CHECK(g.score == 2 * (PICCO_TET_H - 3));
    CHECK(g.board[PICCO_TET_H - 1][4] && g.board[PICCO_TET_H - 2][5]);
    CHECK(g.y == 1);                  /* the next piece spawned */

    /* Gravity step falls, then locks on the floor. Soft drop pays 1. */
    picco_tetris_init(&g, 7);
    place(&g, 1, 0, 4, 1);
    CHECK(picco_tetris_step(&g) == 0 && g.y == 2);
    CHECK(picco_tetris_soft_drop(&g) == 0 && g.y == 3 && g.score == 1);
    /* Score cap clamps after the add, never overshoots. */
    g.score = 99999999;
    CHECK(picco_tetris_soft_drop(&g) == 0 && g.score == 100000000);
    picco_tetris_init(&g, 7);
    place(&g, 1, 0, 4, 1);
    g.score = 99999990;
    picco_tetris_hard_drop(&g);
    CHECK(g.score == 100000000);
    place(&g, 1, 0, 4, PICCO_TET_H - 2);
    CHECK(picco_tetris_step(&g) & PICCO_TET_EV_LOCKED);

    /* Single line: fills the gap, row clears, stack drops, 100 pts. */
    picco_tetris_init(&g, 7);
    for (int x = 0; x < PICCO_TET_W; x++)
        if (x != 4 && x != 5) g.board[PICCO_TET_H - 1][x] = 3;
    g.board[PICCO_TET_H - 2][0] = 3;  /* marker above the cleared row */
    place(&g, 1, 0, 4, 1);            /* O fills x=4,5 on the floor */
    ev = picco_tetris_hard_drop(&g);
    CHECK(ev & PICCO_TET_EV_LINES);
    CHECK(g.last_clear == 1 && g.lines == 1);
    CHECK(g.score == 2 * (PICCO_TET_H - 3) + 100);
    CHECK(g.board[PICCO_TET_H - 1][0] == 3);   /* marker fell one row */
    CHECK(g.board[PICCO_TET_H - 1][4] && !g.board[PICCO_TET_H - 2][4]);

    /* Tetris: vertical I into a 4-deep well, 800 x level. */
    picco_tetris_init(&g, 7);
    for (int y = PICCO_TET_H - 4; y < PICCO_TET_H; y++)
        for (int x = 0; x < PICCO_TET_W; x++)
            if (x != 9) g.board[y][x] = 2;
    place(&g, 0, 1, 9, 1);            /* vertical I over the well */
    ev = picco_tetris_hard_drop(&g);
    CHECK(g.last_clear == 4 && g.lines == 4);
    CHECK(g.score == 2 * 16 + 800);   /* fell 16 rows into the well */
    for (int y = PICCO_TET_H - 4; y < PICCO_TET_H; y++)
        for (int x = 0; x < PICCO_TET_W; x++) CHECK(!g.board[y][x]);

    /* Level up every 10 lines; gravity tightens, with a floor. */
    CHECK(picco_tetris_gravity_ms(1) == 800);
    CHECK(picco_tetris_gravity_ms(2) == 740);
    CHECK(picco_tetris_gravity_ms(99) == 280);
    CHECK(picco_tetris_gravity_ms(0) == 800);
    CHECK(picco_tetris_gravity_ms(2000000000) == 280);
    picco_tetris_init(&g, 7);
    g.lines = 9;
    for (int x = 0; x < PICCO_TET_W; x++)
        if (x != 4 && x != 5) g.board[PICCO_TET_H - 1][x] = 3;
    place(&g, 1, 0, 4, 1);
    picco_tetris_hard_drop(&g);
    CHECK(g.lines == 10 && g.level == 2);

    /* Game over: spawn blocked by a tall stack. */
    picco_tetris_init(&g, 7);
    for (int y = 0; y < 4; y++)
        for (int x = 3; x <= 6; x++) g.board[y][x] = 1;   /* no full rows */
    place(&g, 1, 0, 0, PICCO_TET_H - 2);
    ev = picco_tetris_step(&g);       /* locks, next spawn is buried */
    CHECK(ev & PICCO_TET_EV_OVER);
    CHECK(g.over);
    /* Dead game stays dead and inert. */
    int score = g.score;
    CHECK(picco_tetris_step(&g) == PICCO_TET_EV_OVER);
    CHECK(!picco_tetris_move(&g, 1) && !picco_tetris_rotate(&g));
    CHECK(g.score == score);

    /* Locking partly above the board is also game over. */
    picco_tetris_init(&g, 7);
    for (int y = 1; y < PICCO_TET_H; y++) g.board[y][4] = 1;
    place(&g, 0, 0, 4, 0);            /* I resting on the column top */
    ev = picco_tetris_step(&g);
    CHECK(ev & PICCO_TET_EV_OVER);
    CHECK(g.over);

    /* NULL / wild-coordinate guards */
    picco_tetris_init(NULL, 1);
    CHECK(!picco_tetris_fits(NULL, 0, 0, 0));
    CHECK(picco_tetris_ghost_y(NULL) == 0);
    CHECK(!picco_tetris_move(NULL, 1));
    CHECK(picco_tetris_step(NULL) == PICCO_TET_EV_OVER);
    picco_tetris_init(&g, 3);
    CHECK(!picco_tetris_move(&g, 2000000000));
    CHECK(!picco_tetris_fits(&g, 2000000000, 0, 0));
    CHECK(!picco_tetris_fits(&g, 0, 2000000000, 0));
    picco_tetris_cells(0, 0, NULL);

    /* More full rows than a lock can make: points/cheer index cap
     * at 4 instead of reading past the table, lines count honestly. */
    picco_tetris_init(&g, 7);
    for (int y = PICCO_TET_H - 6; y < PICCO_TET_H; y++)
        for (int x = 0; x < PICCO_TET_W; x++) g.board[y][x] = 2;
    place(&g, 1, 0, 4, PICCO_TET_H - 8);   /* O resting on the stack */
    ev = picco_tetris_step(&g);
    CHECK(ev & PICCO_TET_EV_LINES);
    CHECK(g.last_clear == 4 && g.lines == 6);
    CHECK(g.score == 800);

    /* Corrupt state: wild fields sanitise instead of overflowing
     * (rot+1, x+dx, y+1, bag[bag_pos]) or indexing out of range. */
    picco_tetris_init(&g, 7);
    g.bag_pos = -100;
    for (int i = 0; i < PICCO_TET_PIECES; i++) g.bag[i] = 200;
    g.piece = -3;
    g.next = 200;
    g.rot = 2000000000;
    g.x = 2000000000;
    g.y = -2000000000;
    g.score = -5;
    g.lines = -5;
    g.last_clear = 99;
    picco_tetris_move(&g, -1);
    CHECK(g.score >= 0 && g.lines >= 0 && g.level >= 1);
    CHECK(g.last_clear >= 0 && g.last_clear <= 4);
    picco_tetris_step(&g);
    CHECK(g.piece >= 0 && g.piece < PICCO_TET_PIECES);
    CHECK(g.next >= 0 && g.next < PICCO_TET_PIECES);
    CHECK(g.rot >= 0 && g.rot <= 3);

    /* Corrupt bag/board: bag repairs to a permutation (no piece
     * dealt seven times), board cells fold back to 1..7. */
    picco_tetris_init(&g, 7);
    for (int i = 0; i < PICCO_TET_PIECES; i++) g.bag[i] = 3;
    g.bag_pos = 0;
    g.board[0][0] = 200;
    g.board[0][1] = 255;
    picco_tetris_move(&g, 1);   /* sanitize runs */
    {
        int seen[PICCO_TET_PIECES] = {0};
        for (int i = 0; i < PICCO_TET_PIECES; i++) {
            CHECK(g.bag[i] < PICCO_TET_PIECES);
            seen[g.bag[i]]++;
        }
        for (int i = 0; i < PICCO_TET_PIECES; i++) CHECK(seen[i] == 1);
    }
    CHECK(g.board[0][0] >= 1 && g.board[0][0] <= PICCO_TET_PIECES);
    CHECK(g.board[0][1] >= 1 && g.board[0][1] <= PICCO_TET_PIECES);

    /* Overlapping lock must not repaint settled cells, and the
     * ghost must not teleport through the stack. */
    picco_tetris_init(&g, 7);
    for (int x = 0; x < PICCO_TET_W - 1; x++) g.board[10][x] = 5;
    place(&g, 1, 0, 4, 10);     /* O overlapping the settled row */
    CHECK(picco_tetris_ghost_y(&g) == 10);
    ev = picco_tetris_hard_drop(&g);
    CHECK(ev & PICCO_TET_EV_OVER);
    for (int x = 0; x < PICCO_TET_W - 1; x++) CHECK(g.board[10][x] == 5);


    /* Save roundtrip: board/piece/next/bag/rng/score all resume,
     * and the resumed game deals the same future pieces. */
    picco_tetris_init(&g, 4242);
    for (int i = 0; i < 5; i++) {
        memset(g.board, 0, sizeof(g.board));
        g.board[PICCO_TET_H - 1][i] = (uint8_t)(i + 1);
        picco_tetris_hard_drop(&g);
    }
    picco_tetris_move(&g, -1);
    picco_tetris_rotate(&g);
    uint8_t buf[PICCO_TET_SAVE_LEN];
    int len = picco_tetris_pack(&g, buf, sizeof(buf));
    CHECK(len == PICCO_TET_SAVE_LEN);
    CHECK(buf[0] == PICCO_TET_SAVE_VER);
    CHECK(picco_tetris_pack(&g, buf, len - 1) == -1);
    picco_tetris_t h;
    memset(&h, 0xA5, sizeof(h));
    CHECK(picco_tetris_unpack(&h, buf, len));
    CHECK(memcmp(h.board, g.board, sizeof(g.board)) == 0);
    CHECK(h.piece == g.piece && h.next == g.next && h.rot == g.rot);
    CHECK(h.x == g.x && h.y == g.y && h.score == g.score);
    CHECK(h.lines == g.lines && h.level == g.level && h.over == g.over);
    CHECK(h.rng == g.rng && h.bag_pos == g.bag_pos);
    CHECK(memcmp(h.bag, g.bag, sizeof(g.bag)) == 0);
    for (int i = 0; i < 10; i++) {
        memset(g.board, 0, sizeof(g.board));
        memset(h.board, 0, sizeof(h.board));
        picco_tetris_hard_drop(&g);
        picco_tetris_hard_drop(&h);
        CHECK(h.piece == g.piece && h.next == g.next);
    }
    /* Corruption: flipped byte, wrong version, short buffer and
     * NULLs all refuse and leave the destination untouched. */
    picco_tetris_init(&g, 77);
    len = picco_tetris_pack(&g, buf, sizeof(buf));
    picco_tetris_t keep;
    picco_tetris_init(&keep, 78);
    h = keep;
    buf[10] ^= 0xFF;
    CHECK(!picco_tetris_unpack(&h, buf, len));
    CHECK(h.score == keep.score && h.piece == keep.piece);
    buf[10] ^= 0xFF;
    buf[0] = 99;
    CHECK(!picco_tetris_unpack(&h, buf, len));
    buf[0] = PICCO_TET_SAVE_VER;
    CHECK(!picco_tetris_unpack(&h, buf, len - 1));
    CHECK(!picco_tetris_unpack(NULL, buf, len));
    CHECK(!picco_tetris_unpack(&h, NULL, len));
    CHECK(picco_tetris_pack(NULL, buf, sizeof(buf)) == -1);
    /* Range checks behind a valid checksum: a forged save with a
     * duplicate bag piece or a buried live piece still refuses.
     * (Repack a mutated game: pack itself does not validate.) */
    picco_tetris_init(&g, 79);
    g.bag[1] = g.bag[0];
    len = picco_tetris_pack(&g, buf, sizeof(buf));
    CHECK(!picco_tetris_unpack(&h, buf, len));
    picco_tetris_init(&g, 79);
    memset(g.board, 1, sizeof(g.board));   /* piece buried, not over */
    len = picco_tetris_pack(&g, buf, sizeof(buf));
    CHECK(!picco_tetris_unpack(&h, buf, len));
    g.over = true;                          /* over may sit buried */
    len = picco_tetris_pack(&g, buf, sizeof(buf));
    CHECK(picco_tetris_unpack(&h, buf, len) && h.over);

    if (failures) {
        printf("%d tetris test failure(s)\n", failures);
        return 1;
    }
    printf("all tetris tests passed\n");
    return 0;
}
