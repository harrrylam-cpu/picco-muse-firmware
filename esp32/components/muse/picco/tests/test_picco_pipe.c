/* Host tests for Pipe pure logic (picco_pipe.h).
 * Build: cc -std=c99 -Wall -Wextra -Werror test_picco_pipe.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_pipe.h"

static void clear_board(picco_pipe_t *g)
{
    for (int i = 0; i < PICCO_PIPE_W * PICCO_PIPE_H; i++) {
        g->cell[i] = PICCO_PIPE_EMPTY;
        g->rot[i] = 0;
        g->wet[i] = 0;
    }
    g->src_r = 3;
    g->src_c = 0;
    g->cell[3 * PICCO_PIPE_W + 0] = PICCO_PIPE_SOURCE;
}

int main(void)
{
    picco_pipe_t g;

    /* Connectivity masks per type/rotation. */
    assert(picco_pipe_mask(PICCO_PIPE_STRAIGHT, 0) ==
           (PICCO_PIPE_N | PICCO_PIPE_S));
    assert(picco_pipe_mask(PICCO_PIPE_STRAIGHT, 1) ==
           (PICCO_PIPE_E | PICCO_PIPE_WD));
    assert(picco_pipe_mask(PICCO_PIPE_STRAIGHT, 2) ==
           picco_pipe_mask(PICCO_PIPE_STRAIGHT, 0));
    assert(picco_pipe_mask(PICCO_PIPE_ELBOW, 0) ==
           (PICCO_PIPE_N | PICCO_PIPE_E));
    assert(picco_pipe_mask(PICCO_PIPE_ELBOW, 1) ==
           (PICCO_PIPE_E | PICCO_PIPE_S));
    assert(picco_pipe_mask(PICCO_PIPE_TEE, 0) ==
           (PICCO_PIPE_N | PICCO_PIPE_E | PICCO_PIPE_S));
    assert(picco_pipe_mask(PICCO_PIPE_CROSS, 2) ==
           (PICCO_PIPE_N | PICCO_PIPE_E | PICCO_PIPE_S | PICCO_PIPE_WD));
    assert(picco_pipe_mask(PICCO_PIPE_EMPTY, 0) == 0);
    assert(picco_pipe_mask(PICCO_PIPE_SOURCE, 0) == PICCO_PIPE_E);

    /* New game: level 1, countdown, queue of valid pieces, source
     * on the left edge, cell east of source kept clear of rocks. */
    picco_pipe_init(&g, 4242);
    assert(g.level == 1 && g.phase == PICCO_PIPE_BUILD);
    assert(g.countdown > 0 && g.target >= 8);
    assert(g.src_c == 0 && g.src_r >= 0 && g.src_r < PICCO_PIPE_H);
    assert(g.cell[g.src_r * PICCO_PIPE_W] == PICCO_PIPE_SOURCE);
    assert(g.cell[g.src_r * PICCO_PIPE_W + 1] == PICCO_PIPE_EMPTY);
    for (int i = 0; i < PICCO_PIPE_QUEUE; i++) {
        assert(g.queue[i] >= PICCO_PIPE_STRAIGHT &&
               g.queue[i] <= PICCO_PIPE_CROSS);
        assert(g.qrot[i] < 4);
    }
    /* Deterministic. */
    picco_pipe_t a, b;
    picco_pipe_init(&a, 777);
    picco_pipe_init(&b, 777);
    assert(memcmp(a.queue, b.queue, sizeof(a.queue)) == 0);
    assert(a.src_r == b.src_r);
    assert(memcmp(a.cell, b.cell, sizeof(a.cell)) == 0);

    /* Rotate next cycles orientation. */
    uint8_t r0 = g.qrot[0];
    picco_pipe_rotate(&g);
    assert(g.qrot[0] == ((r0 + 1) & 3));

    /* Place consumes queue head and shifts. */
    clear_board(&g);
    g.phase = PICCO_PIPE_BUILD;
    g.queue[0] = PICCO_PIPE_STRAIGHT; g.qrot[0] = 1;
    g.queue[1] = PICCO_PIPE_ELBOW;    g.qrot[1] = 2;
    assert(picco_pipe_place(&g, 3, 1) == 1);
    assert(g.cell[3 * PICCO_PIPE_W + 1] == PICCO_PIPE_STRAIGHT);
    assert(g.rot[3 * PICCO_PIPE_W + 1] == 1);
    assert(g.queue[0] == PICCO_PIPE_ELBOW && g.qrot[0] == 2);
    /* Source and rocks refuse placement. */
    assert(picco_pipe_place(&g, 3, 0) == 0);
    g.cell[0] = PICCO_PIPE_ROCK;
    assert(picco_pipe_place(&g, 0, 0) == 0);
    assert(picco_pipe_place(&g, -1, 0) == 0);
    assert(picco_pipe_place(&g, 0, PICCO_PIPE_W) == 0);

    /* Replace an unflooded pipe: allowed, score penalty. */
    g.score = 100;
    g.queue[0] = PICCO_PIPE_TEE; g.qrot[0] = 0;
    assert(picco_pipe_place(&g, 3, 1) == 2);
    assert(g.cell[3 * PICCO_PIPE_W + 1] == PICCO_PIPE_TEE);
    assert(g.score == 100 - PICCO_PIPE_REPLACE_COST);

    /* Countdown ticks down to flow; flow-now banks a bonus. */
    picco_pipe_init(&g, 99);
    int cd = g.countdown;
    assert(picco_pipe_tick_second(&g) == 0);
    assert(g.countdown == cd - 1 && g.phase == PICCO_PIPE_BUILD);
    uint32_t sc = g.score;
    assert(picco_pipe_start_flow(&g) == 1);
    assert(g.phase == PICCO_PIPE_FLOW);
    assert(g.score > sc);                    /* early bonus */
    assert(picco_pipe_start_flow(&g) == 0);  /* already flowing */

    /* Countdown reaching zero starts flow with no bonus. */
    picco_pipe_init(&g, 100);
    g.countdown = 1;
    assert(picco_pipe_tick_second(&g) == 1);
    assert(g.phase == PICCO_PIPE_FLOW && g.score == 0);

    /* Flow path: straight run east, then leak at the empty cell. */
    picco_pipe_init(&g, 5);
    clear_board(&g);
    g.target = 99;
    for (int c = 1; c <= 3; c++) {
        g.cell[3 * PICCO_PIPE_W + c] = PICCO_PIPE_STRAIGHT;
        g.rot[3 * PICCO_PIPE_W + c] = 1;     /* E-W */
    }
    assert(picco_pipe_start_flow(&g) == 1);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_FILL);
    assert(g.length == 1 && g.flow_c == 1);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_FILL);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_FILL);
    assert(g.length == 3);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_LEAK);
    assert(g.phase == PICCO_PIPE_OVER);
    assert(g.score >= 30);

    /* Leak immediately when the first cell does not connect. */
    picco_pipe_init(&g, 6);
    clear_board(&g);
    g.target = 99;
    g.cell[3 * PICCO_PIPE_W + 1] = PICCO_PIPE_STRAIGHT;
    g.rot[3 * PICCO_PIPE_W + 1] = 0;         /* N-S, no west mouth */
    picco_pipe_start_flow(&g);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_LEAK);
    assert(g.length == 0 && g.phase == PICCO_PIPE_OVER);

    /* Elbow turns the flow; tee prefers straight. */
    picco_pipe_init(&g, 7);
    clear_board(&g);
    g.target = 99;
    g.cell[3 * PICCO_PIPE_W + 1] = PICCO_PIPE_ELBOW;
    g.rot[3 * PICCO_PIPE_W + 1] = 2;         /* S-W: enter W, exit S */
    g.cell[4 * PICCO_PIPE_W + 1] = PICCO_PIPE_STRAIGHT;
    g.rot[4 * PICCO_PIPE_W + 1] = 0;         /* N-S */
    picco_pipe_start_flow(&g);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_FILL);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_FILL);
    assert(g.flow_r == 4 && g.flow_c == 1);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_LEAK);

    picco_pipe_init(&g, 8);
    clear_board(&g);
    g.target = 99;
    g.cell[3 * PICCO_PIPE_W + 1] = PICCO_PIPE_TEE;
    g.rot[3 * PICCO_PIPE_W + 1] = 1;         /* E-S-W */
    g.cell[3 * PICCO_PIPE_W + 2] = PICCO_PIPE_STRAIGHT;
    g.rot[3 * PICCO_PIPE_W + 2] = 1;
    picco_pipe_start_flow(&g);
    picco_pipe_flow_step(&g);
    assert(g.flow_c == 1);
    picco_pipe_flow_step(&g);
    assert(g.flow_r == 3 && g.flow_c == 2);  /* straight, not south */

    /* Reaching the target then leaking clears the level. */
    picco_pipe_init(&g, 9);
    clear_board(&g);
    g.target = 2;
    for (int c = 1; c <= 2; c++) {
        g.cell[3 * PICCO_PIPE_W + c] = PICCO_PIPE_STRAIGHT;
        g.rot[3 * PICCO_PIPE_W + c] = 1;
    }
    picco_pipe_start_flow(&g);
    picco_pipe_flow_step(&g);
    picco_pipe_flow_step(&g);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_CLEAR);
    assert(g.phase == PICCO_PIPE_CLEAR);
    int lvl = g.level, cd1 = picco_pipe_countdown_for(1);
    assert(picco_pipe_next_level(&g) == 1);
    assert(g.level == lvl + 1 && g.phase == PICCO_PIPE_BUILD);
    assert(g.length == 0 && g.countdown <= cd1);
    assert(g.target > 2);

    /* Levels get faster/tighter. */
    assert(picco_pipe_countdown_for(5) < picco_pipe_countdown_for(1));
    assert(picco_pipe_flow_ms_for(5) < picco_pipe_flow_ms_for(1));
    assert(picco_pipe_target_for(5) > picco_pipe_target_for(1));

    /* Flooded cells cannot be replaced mid-flow. */
    picco_pipe_init(&g, 10);
    clear_board(&g);
    g.target = 99;
    g.cell[3 * PICCO_PIPE_W + 1] = PICCO_PIPE_STRAIGHT;
    g.rot[3 * PICCO_PIPE_W + 1] = 1;
    picco_pipe_start_flow(&g);
    picco_pipe_flow_step(&g);
    assert(g.wet[3 * PICCO_PIPE_W + 1]);
    assert(picco_pipe_place(&g, 3, 1) == 0);
    /* But placing ahead of the water still works. */
    assert(picco_pipe_place(&g, 3, 2) >= 1);

    /* Pause freezes countdown and flow; resume restores phase. */
    picco_pipe_init(&g, 11);
    int cd2 = g.countdown;
    assert(picco_pipe_pause(&g) == 1);
    assert(g.phase == PICCO_PIPE_PAUSED);
    assert(picco_pipe_tick_second(&g) == 0 && g.countdown == cd2);
    assert(picco_pipe_resume(&g) == 1);
    assert(g.phase == PICCO_PIPE_BUILD);
    picco_pipe_start_flow(&g);
    picco_pipe_pause(&g);
    assert(picco_pipe_flow_step(&g) == PICCO_PIPE_EV_NONE);
    picco_pipe_resume(&g);
    assert(g.phase == PICCO_PIPE_FLOW);

    /* Save roundtrip mid-flow; corruption rejected. */
    picco_pipe_init(&g, 12);
    clear_board(&g);
    g.target = 99;
    g.cell[3 * PICCO_PIPE_W + 1] = PICCO_PIPE_STRAIGHT;
    g.rot[3 * PICCO_PIPE_W + 1] = 1;
    g.score = 123;
    picco_pipe_start_flow(&g);
    picco_pipe_flow_step(&g);
    uint8_t buf[PICCO_PIPE_SAVE_MAX];
    int len = picco_pipe_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_PIPE_SAVE_MAX);
    picco_pipe_t h;
    memset(&h, 0, sizeof(h));
    assert(picco_pipe_unpack(&h, buf, len) == 1);
    assert(h.score == g.score && h.level == g.level);
    assert(h.phase == PICCO_PIPE_PAUSED);   /* live game resumes paused */
    assert(h.length == g.length && h.flow_c == g.flow_c);
    assert(memcmp(h.cell, g.cell, sizeof(g.cell)) == 0);
    assert(memcmp(h.queue, g.queue, sizeof(g.queue)) == 0);
    buf[len / 2] ^= 0xFF;
    assert(picco_pipe_unpack(&h, buf, len) == 0);
    assert(picco_pipe_unpack(&h, buf, len - 1) == 0);

    /* Best score/level survive a new game. */
    picco_pipe_init(&g, 13);
    g.best = 500;
    g.best_level = 4;
    picco_pipe_new(&g, 14);
    assert(g.best == 500 && g.best_level == 4 && g.level == 1);
    assert(g.score == 0 && g.phase == PICCO_PIPE_BUILD);

    printf("all pipe tests passed\n");
    return 0;
}
