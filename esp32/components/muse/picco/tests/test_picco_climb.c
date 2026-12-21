/* Barrel Climb host tests: ladders, barrels, jump, death, rescue. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_climb.h"

static void clear_barrels(picco_climb_t *g)
{
    for (int i = 0; i < PICCO_CLIMB_BARRELS; i++) g->barrels[i].active = false;
    g->spawn_in = 100000;
}

int main(void)
{
    picco_climb_t g;
    picco_climb_init(&g, 12345);
    assert(g.lives == 3 && g.level == 1 && g.floor == PICCO_CLIMB_FLOORS - 1);
    assert(!g.over);

    /* Walk left/right, clamp at edges. */
    int x0 = g.x16;
    picco_climb_move(&g, 1);
    assert(g.x16 == x0 + 8 && g.face == 1);
    for (int i = 0; i < 100; i++) picco_climb_move(&g, -1);
    assert(g.x16 == 0);
    for (int i = 0; i < 100; i++) picco_climb_move(&g, 1);
    assert(g.x16 == (PICCO_CLIMB_COLS - 1) * 16);

    /* Ladder up: only at a ladder, climbs over ticks to floor above. */
    picco_climb_init(&g, 7);
    clear_barrels(&g);
    int lad = picco_climb_ladder_x(&g, g.floor - 1, 0);
    assert(lad >= 0);
    g.x16 = 0;
    assert(picco_climb_climb(&g, -1) == 0);      /* no ladder here */
    g.x16 = lad * 16;
    assert(picco_climb_climb(&g, -1) != 0);
    assert(g.climbing != 0);
    for (int i = 0; i < 10 && g.climbing; i++) picco_climb_tick(&g);
    assert(g.floor == PICCO_CLIMB_FLOORS - 2 && !g.climbing);
    /* And back down the same ladder. */
    assert(picco_climb_climb(&g, 1) != 0);
    for (int i = 0; i < 10 && g.climbing; i++) picco_climb_tick(&g);
    assert(g.floor == PICCO_CLIMB_FLOORS - 1);

    /* Barrels spawn at top, roll, fall at girder end reversing. */
    picco_climb_init(&g, 99);
    g.spawn_in = 1;
    picco_climb_tick(&g);
    int active = 0, top = -1;
    for (int i = 0; i < PICCO_CLIMB_BARRELS; i++)
        if (g.barrels[i].active) { active++; top = i; }
    assert(active == 1 && g.barrels[top].floor == 0);
    /* Force barrel to end of its girder: falls, dir flips. */
    clear_barrels(&g);
    g.barrels[0].active = true; g.barrels[0].floor = 1;
    g.barrels[0].dir = picco_climb_floor_dir(1);
    g.barrels[0].x16 = g.barrels[0].dir > 0
        ? (PICCO_CLIMB_COLS - 1) * 16 : 0;
    g.barrels[0].state = 0; g.barrels[0].scored = false;
    int dir0 = g.barrels[0].dir;
    for (int i = 0; i < 10 && g.barrels[0].floor == 1; i++)
        picco_climb_tick(&g);
    assert(g.barrels[0].floor == 2 && g.barrels[0].dir == -dir0);
    /* Bottom floor end: despawns. */
    g.barrels[0].floor = PICCO_CLIMB_FLOORS - 1;
    g.barrels[0].dir = picco_climb_floor_dir(PICCO_CLIMB_FLOORS - 1);
    g.barrels[0].x16 = g.barrels[0].dir > 0
        ? (PICCO_CLIMB_COLS - 1) * 16 : 0;
    g.barrels[0].state = 0;
    g.x16 = g.barrels[0].dir > 0 ? 0 : (PICCO_CLIMB_COLS - 1) * 16;
    for (int i = 0; i < 10 && g.barrels[0].active; i++)
        picco_climb_tick(&g);
    assert(!g.barrels[0].active);

    /* Collision kills, respawns, game over at zero lives. */
    picco_climb_init(&g, 5);
    clear_barrels(&g);
    g.barrels[0].active = true; g.barrels[0].floor = g.floor;
    g.barrels[0].x16 = g.x16; g.barrels[0].dir = 1; g.barrels[0].state = 0;
    int ev = picco_climb_tick(&g);
    assert(ev & PICCO_CLIMB_EV_DIED);
    assert(g.lives == 2 && g.floor == PICCO_CLIMB_FLOORS - 1);
    g.lives = 1;
    clear_barrels(&g);
    g.barrels[0].active = true; g.barrels[0].floor = g.floor;
    g.barrels[0].x16 = g.x16; g.barrels[0].dir = 1; g.barrels[0].state = 0;
    ev = picco_climb_tick(&g);
    assert((ev & PICCO_CLIMB_EV_DIED) && g.over);

    /* Jump over a barrel: no death mid-jump, +100 once. */
    picco_climb_init(&g, 5);
    clear_barrels(&g);
    g.barrels[0].active = true; g.barrels[0].floor = g.floor;
    g.barrels[0].x16 = g.x16 + 24; g.barrels[0].dir = -1;
    g.barrels[0].state = 0; g.barrels[0].scored = false;
    assert(picco_climb_jump(&g) != 0);
    int score0 = g.score;
    for (int i = 0; i < 3; i++) {
        ev = picco_climb_tick(&g);
        assert(!(ev & PICCO_CLIMB_EV_DIED));
    }
    assert(g.score == score0 + 100);
    assert(g.jump == 0);

    /* Reach the friend on top: level up, bonus, reset. */
    picco_climb_init(&g, 5);
    clear_barrels(&g);
    g.floor = 0;
    g.x16 = picco_climb_goal_x(&g) * 16;
    ev = picco_climb_tick(&g);
    assert(ev & PICCO_CLIMB_EV_LEVEL);
    assert(g.level == 2 && g.floor == PICCO_CLIMB_FLOORS - 1);
    assert(g.score >= 500);

    /* Bonus timer expiry kills. */
    picco_climb_init(&g, 5);
    clear_barrels(&g);
    g.bonus = 1;
    ev = picco_climb_tick(&g);
    assert(ev & PICCO_CLIMB_EV_DIED);

    /* Save roundtrip + corruption. */
    picco_climb_init(&g, 4242);
    for (int i = 0; i < 40; i++) picco_climb_tick(&g);
    g.score = 1234;
    uint8_t buf[320];
    int len = picco_climb_pack(&g, buf, sizeof(buf));
    assert(len > 0);
    picco_climb_t h;
    assert(picco_climb_unpack(&h, buf, len));
    assert(h.score == 1234 && h.level == g.level && h.lives == g.lives &&
           h.x16 == g.x16 && h.floor == g.floor);
    buf[10] ^= 0xFF;
    assert(!picco_climb_unpack(&h, buf, len));
    assert(!picco_climb_unpack(&h, buf, len - 1));

    /* Long soak: never crashes, invariants hold. */
    picco_climb_init(&g, 2026);
    for (int i = 0; i < 20000 && !g.over; i++) {
        if (i % 7 == 0) picco_climb_move(&g, (i % 14) ? 1 : -1);
        if (i % 11 == 0) picco_climb_climb(&g, -1);
        if (i % 13 == 0) picco_climb_jump(&g);
        picco_climb_tick(&g);
        assert(g.x16 >= 0 && g.x16 < PICCO_CLIMB_COLS * 16);
        assert(g.floor >= 0 && g.floor < PICCO_CLIMB_FLOORS);
        int n = 0;
        for (int b = 0; b < PICCO_CLIMB_BARRELS; b++)
            if (g.barrels[b].active) n++;
        assert(n <= PICCO_CLIMB_BARRELS);
    }

    printf("all climb tests passed\n");
    return 0;
}
