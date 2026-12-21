/* Bubble Trap host tests: platforms/gravity, bubble trap/pop,
 * enemy wander, fruit, level clear, death, save roundtrip. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_bubble.h"

static int active_enemies(const picco_bubble_t *g)
{
    int n = 0;
    for (int i = 0; i < PICCO_BUBBLE_ENEMIES; i++)
        if (g->enemies[i].active) n++;
    return n;
}
static void park_enemies(picco_bubble_t *g)
{
    /* One enemy far away on the top platform, rest off. */
    for (int i = 0; i < PICCO_BUBBLE_ENEMIES; i++)
        g->enemies[i].active = false;
    g->enemies[0].active = true;
    g->enemies[0].x16 = 8 * 16;
    g->enemies[0].y16 = 4 * 16;
    g->enemies[0].vy16 = 0;
    g->enemies[0].dir = 1;
    g->enemies[0].state = PICCO_BUBBLE_EN_WALK;
}

int main(void)
{
    picco_bubble_t g;
    picco_bubble_init(&g, 12345);
    assert(g.lives == 3 && g.level == 1 && !g.over);
    assert(active_enemies(&g) == 3);
    assert(g.grounded && g.y16 == PICCO_BUBBLE_ROWS * 16);

    /* Walk + clamp. */
    int x0 = g.x16;
    assert(picco_bubble_move(&g, 1) & PICCO_BUBBLE_EV_MOVE);
    assert(g.x16 == x0 + 8 && g.face == 1);
    for (int i = 0; i < 100; i++) picco_bubble_move(&g, -1);
    assert(g.x16 == 8);
    for (int i = 0; i < 100; i++) picco_bubble_move(&g, 1);
    assert(g.x16 == (PICCO_BUBBLE_COLS - 1) * 16 + 8);

    /* Jump: rises, gravity brings dash back to the ground. */
    picco_bubble_init(&g, 7);
    park_enemies(&g);
    g.x16 = 8 * 16;              /* gap in the y=10 platforms */
    int gy = g.y16;
    assert(picco_bubble_jump(&g) != 0);
    assert(picco_bubble_jump(&g) == 0);          /* no double jump */
    int miny = gy;
    for (int i = 0; i < 30; i++) {
        picco_bubble_tick(&g);
        if (g.y16 < miny) miny = g.y16;
    }
    assert(miny < gy - 32);                      /* >2 cells up */
    assert(g.grounded && g.y16 == gy);

    /* One-way platform: jump from ground under a platform lands
     * on top of it (layout 0 has y=10 platform x 1..6). */
    picco_bubble_init(&g, 7);
    park_enemies(&g);
    g.x16 = 3 * 16;
    picco_bubble_jump(&g);
    for (int i = 0; i < 30; i++) picco_bubble_tick(&g);
    assert(g.grounded && g.y16 == 10 * 16);

    /* Walk off a platform edge: falls to the ground. */
    for (int i = 0; i < 40 && g.y16 == 10 * 16; i++) {
        picco_bubble_move(&g, 1);
        picco_bubble_tick(&g);
    }
    for (int i = 0; i < 30; i++) picco_bubble_tick(&g);
    assert(g.grounded && g.y16 == PICCO_BUBBLE_ROWS * 16);

    /* Blow: bubble travels in facing direction, then floats up. */
    picco_bubble_init(&g, 9);
    park_enemies(&g);
    g.x16 = 2 * 16; g.face = 1;
    assert(picco_bubble_blow(&g) & PICCO_BUBBLE_EV_BLOW);
    assert(picco_bubble_blow(&g) == 0);          /* cooldown */
    int bx = g.bubbles[0].x16, by = g.bubbles[0].y16;
    assert(g.bubbles[0].active && bx > g.x16);
    picco_bubble_tick(&g);
    assert(g.bubbles[0].x16 > bx);
    for (int i = 0; i < 10; i++) picco_bubble_tick(&g);
    assert(g.bubbles[0].active && g.bubbles[0].y16 < by);

    /* Trap: bubble reaching an enemy traps it; it floats up. */
    picco_bubble_init(&g, 11);
    park_enemies(&g);
    g.enemies[0].x16 = 5 * 16;
    g.enemies[0].y16 = PICCO_BUBBLE_ROWS * 16;
    g.enemies[0].dir = 1;
    g.x16 = 2 * 16; g.face = 1;
    picco_bubble_blow(&g);
    int ev = 0;
    for (int i = 0; i < 12 && !(ev & PICCO_BUBBLE_EV_TRAP); i++)
        ev |= picco_bubble_tick(&g);
    assert(ev & PICCO_BUBBLE_EV_TRAP);
    assert(g.enemies[0].state == PICCO_BUBBLE_EN_TRAPPED);
    assert(g.score >= 100);
    int ey = g.enemies[0].y16;
    for (int i = 0; i < 6; i++) picco_bubble_tick(&g);
    assert(g.enemies[0].y16 < ey);               /* floating up */

    /* Pop trapped bubble: enemy defeated, fruit drops, collect it.
     * A second critter stays alive so the level does not clear. */
    g.enemies[1].active = true;
    g.enemies[1].x16 = 8 * 16; g.enemies[1].y16 = 4 * 16;
    g.enemies[1].dir = 1; g.enemies[1].state = PICCO_BUBBLE_EN_WALK;
    g.x16 = g.enemies[0].x16;
    g.y16 = g.enemies[0].y16;
    g.vy16 = 0; g.grounded = false; g.invuln = 50;
    int score0 = g.score;
    ev = picco_bubble_tick(&g);
    assert(ev & PICCO_BUBBLE_EV_POP);
    assert(!g.enemies[0].active);
    assert(g.score >= score0 + 500);
    int fi = -1;
    for (int i = 0; i < PICCO_BUBBLE_FRUITS; i++)
        if (g.fruits[i].active) fi = i;
    assert(fi >= 0);
    /* Fruit falls and can be collected for points. */
    for (int i = 0; i < 40 && g.fruits[fi].active; i++) {
        g.x16 = g.fruits[fi].x16;
        g.y16 = g.fruits[fi].y16;
        g.vy16 = 0; g.invuln = 50;
        ev = picco_bubble_tick(&g);
        if (ev & PICCO_BUBBLE_EV_FRUIT) break;
    }
    assert(ev & PICCO_BUBBLE_EV_FRUIT);
    assert(!g.fruits[fi].active);

    /* Trapped enemy escapes if the bubble is left too long. */
    picco_bubble_init(&g, 13);
    park_enemies(&g);
    g.enemies[0].state = PICCO_BUBBLE_EN_TRAPPED;
    g.bubbles[0].active = true;
    g.bubbles[0].state = PICCO_BUBBLE_BUB_TRAPPED;
    g.bubbles[0].enemy = 0;
    g.bubbles[0].x16 = g.enemies[0].x16;
    g.bubbles[0].y16 = g.enemies[0].y16 - 8;
    g.bubbles[0].t = 2;
    g.x16 = 8; g.invuln = 500;
    for (int i = 0; i < 6; i++) picco_bubble_tick(&g);
    assert(g.enemies[0].active &&
           g.enemies[0].state == PICCO_BUBBLE_EN_WALK);
    assert(!g.bubbles[0].active);

    /* Enemy wander: turns at platform edge, deterministic. */
    picco_bubble_t a, b;
    picco_bubble_init(&a, 4242);
    picco_bubble_init(&b, 4242);
    park_enemies(&a); park_enemies(&b);
    a.x16 = 8; b.x16 = 8;
    a.invuln = 100000; b.invuln = 100000;
    /* Enemy on y=10 platform x1..6 walking right must turn. */
    a.enemies[0].y16 = 10 * 16; a.enemies[0].x16 = 5 * 16;
    b.enemies[0].y16 = 10 * 16; b.enemies[0].x16 = 5 * 16;
    int saw_left = 0;
    for (int i = 0; i < 80; i++) {
        picco_bubble_tick(&a);
        picco_bubble_tick(&b);
        if (a.enemies[0].dir < 0) saw_left = 1;
        assert(a.enemies[0].x16 == b.enemies[0].x16);
        assert(a.enemies[0].y16 == 10 * 16);    /* stays on platform */
    }
    assert(saw_left);

    /* Touching a walking enemy costs a life; respawn invulnerable.
     * Last life = game over. */
    picco_bubble_init(&g, 17);
    park_enemies(&g);
    g.enemies[0].x16 = g.x16;
    g.enemies[0].y16 = g.y16;
    g.invuln = 0;
    ev = picco_bubble_tick(&g);
    assert(ev & PICCO_BUBBLE_EV_DIED);
    assert(g.lives == 2 && !g.over && g.invuln > 0);
    g.lives = 1;
    park_enemies(&g);
    g.enemies[0].x16 = g.x16;
    g.enemies[0].y16 = g.y16;
    g.invuln = 0;
    ev = picco_bubble_tick(&g);
    assert((ev & PICCO_BUBBLE_EV_DIED) && (ev & PICCO_BUBBLE_EV_OVER));
    assert(g.over && g.lives == 0);
    assert(picco_bubble_tick(&g) == 0);

    /* Level clear: defeating the last enemy advances the level. */
    picco_bubble_init(&g, 19);
    park_enemies(&g);
    g.enemies[0].state = PICCO_BUBBLE_EN_TRAPPED;
    g.enemies[0].x16 = 8 * 16; g.enemies[0].y16 = 6 * 16;
    g.bubbles[0].active = true;
    g.bubbles[0].state = PICCO_BUBBLE_BUB_TRAPPED;
    g.bubbles[0].enemy = 0;
    g.bubbles[0].x16 = 8 * 16; g.bubbles[0].y16 = 6 * 16 - 8;
    g.bubbles[0].t = 100;
    g.x16 = 8 * 16; g.y16 = 6 * 16; g.vy16 = 0;
    g.grounded = false; g.invuln = 50;
    ev = picco_bubble_tick(&g);
    assert(ev & PICCO_BUBBLE_EV_LEVEL);
    assert(g.level == 2 && active_enemies(&g) == 4 && !g.over);

    /* Save roundtrip mid-game + corruption rejection. */
    picco_bubble_init(&g, 777);
    for (int i = 0; i < 25; i++) {
        if (i == 3) picco_bubble_blow(&g);
        if (i == 5) picco_bubble_jump(&g);
        picco_bubble_move(&g, 1);
        picco_bubble_tick(&g);
    }
    g.invuln = 3;
    uint8_t buf[PICCO_BUBBLE_SAVE_LEN];
    int len = picco_bubble_pack(&g, buf, sizeof(buf));
    assert(len == PICCO_BUBBLE_SAVE_LEN);
    picco_bubble_t h;
    memset(&h, 0, sizeof(h));
    assert(picco_bubble_unpack(&h, buf, len));
    assert(h.x16 == g.x16 && h.y16 == g.y16 && h.score == g.score);
    assert(h.level == g.level && h.lives == g.lives && h.rng == g.rng);
    assert(active_enemies(&h) == active_enemies(&g));
    for (int i = 0; i < PICCO_BUBBLE_ENEMIES; i++) {
        assert(h.enemies[i].active == g.enemies[i].active);
        assert(h.enemies[i].x16 == g.enemies[i].x16);
        assert(h.enemies[i].state == g.enemies[i].state);
    }
    buf[10] ^= 0xFF;
    assert(!picco_bubble_unpack(&h, buf, len));  /* corrupt */
    assert(!picco_bubble_unpack(&h, buf, len - 1));

    /* Soak: invariants hold, nothing escapes the board. */
    picco_bubble_init(&g, 2026);
    for (int i = 0; i < 20000 && !g.over; i++) {
        if (i % 7 == 0) picco_bubble_move(&g, (i / 7) % 2 ? 1 : -1);
        if (i % 11 == 0) picco_bubble_jump(&g);
        if (i % 5 == 0) picco_bubble_blow(&g);
        picco_bubble_tick(&g);
        assert(g.x16 >= 8 && g.x16 <= (PICCO_BUBBLE_COLS - 1) * 16 + 8);
        assert(g.y16 >= 16 && g.y16 <= PICCO_BUBBLE_ROWS * 16);
        assert(g.lives >= 0 && g.lives <= 9 && g.score >= 0);
        for (int e = 0; e < PICCO_BUBBLE_ENEMIES; e++) {
            if (!g.enemies[e].active) continue;
            assert(g.enemies[e].x16 >= 8 &&
                   g.enemies[e].x16 <= (PICCO_BUBBLE_COLS - 1) * 16 + 8);
            assert(g.enemies[e].y16 >= 16 &&
                   g.enemies[e].y16 <= PICCO_BUBBLE_ROWS * 16);
        }
    }

    printf("all bubble tests passed\n");
    return 0;
}
