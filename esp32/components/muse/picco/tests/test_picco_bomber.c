/* Bomber host tests: grid collision, bomb fuse/blast/chain,
 * block break + powerups, enemy/player death, door/level,
 * save roundtrip. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_bomber.h"

static int cell(const picco_bomber_t *g, int x, int y)
{
    return g->cells[y * PICCO_BOMBER_COLS + x];
}
static int active_enemies(const picco_bomber_t *g)
{
    int n = 0;
    for (int i = 0; i < PICCO_BOMBER_ENEMIES; i++)
        if (g->enemies[i].active) n++;
    return n;
}
/* Empty arena: border + pillars only, no blocks/enemies/power. */
static void clear_arena(picco_bomber_t *g)
{
    for (int y = 0; y < PICCO_BOMBER_ROWS; y++)
        for (int x = 0; x < PICCO_BOMBER_COLS; x++) {
            int i = y * PICCO_BOMBER_COLS + x;
            if (g->cells[i] == PICCO_BOMBER_BLOCK)
                g->cells[i] = PICCO_BOMBER_EMPTY;
            g->power[i] = PICCO_BOMBER_POW_NONE;
            g->flame[i] = 0;
        }
    for (int i = 0; i < PICCO_BOMBER_ENEMIES; i++)
        g->enemies[i].active = false;
    for (int i = 0; i < PICCO_BOMBER_BOMBS; i++)
        g->bombs[i].active = false;
    g->door_x = 11; g->door_y = 9; g->door_open = false;
    g->x16 = 1 * 16 + 8; g->y16 = 1 * 16 + 8;
    g->moving = false; g->invuln = 0;
}

int main(void)
{
    picco_bomber_t g;
    picco_bomber_init(&g, 4242);
    assert(g.lives == 3 && g.level == 1 && !g.over);
    assert(active_enemies(&g) == 4);
    assert(g.max_bombs == 1 && g.fire == 2);
    /* Border + pillars solid, spawn corner + neighbours clear. */
    assert(cell(&g, 0, 0) == PICCO_BOMBER_PILLAR);
    assert(cell(&g, 2, 2) == PICCO_BOMBER_PILLAR);
    assert(cell(&g, 1, 1) == PICCO_BOMBER_EMPTY);
    assert(cell(&g, 2, 1) == PICCO_BOMBER_EMPTY);
    assert(cell(&g, 1, 2) == PICCO_BOMBER_EMPTY);
    /* Door + powerups hide under blocks. */
    assert(cell(&g, g.door_x, g.door_y) == PICCO_BOMBER_BLOCK);
    int pows = 0;
    for (int i = 0; i < PICCO_BOMBER_COLS * PICCO_BOMBER_ROWS; i++)
        if (g.power[i] != PICCO_BOMBER_POW_NONE) {
            pows++;
            assert(g.cells[i] == PICCO_BOMBER_BLOCK);
        }
    assert(pows >= 3);

    /* Movement: tap steps, tick continues, same tap stops,
     * pillar/border block. */
    clear_arena(&g);
    assert(picco_bomber_dir(&g, PICCO_BOMBER_RIGHT) &
           PICCO_BOMBER_EV_MOVE);
    assert(g.x16 == 1 * 16 + 8 + 8);
    picco_bomber_tick(&g);
    assert(g.x16 == 2 * 16 + 8);
    picco_bomber_dir(&g, PICCO_BOMBER_RIGHT);   /* tap again: stop */
    int x0 = g.x16;
    picco_bomber_tick(&g);
    assert(g.x16 == x0);
    /* Up into the border: no move. */
    g.x16 = 1 * 16 + 8; g.y16 = 1 * 16 + 8; g.moving = false;
    picco_bomber_dir(&g, PICCO_BOMBER_UP);
    for (int i = 0; i < 6; i++) picco_bomber_tick(&g);
    assert(g.y16 <= 1 * 16 + 8 && g.y16 >= 1 * 16 + 6);
    /* Down the x=1 lane works; right at y=2 hits pillar (2,2). */
    picco_bomber_dir(&g, PICCO_BOMBER_DOWN);
    for (int i = 0; i < 4; i++) picco_bomber_tick(&g);
    assert(g.y16 > 2 * 16);
    g.x16 = 1 * 16 + 8; g.y16 = 2 * 16 + 8; g.moving = false;
    picco_bomber_dir(&g, PICCO_BOMBER_RIGHT);
    for (int i = 0; i < 6; i++) picco_bomber_tick(&g);
    assert(g.x16 <= 1 * 16 + 9 && g.x16 / 16 == 1);

    /* Bomb: drop, walk off it, cannot walk back onto it,
     * fuse runs, blast cross stops at pillar, breaks block. */
    clear_arena(&g);
    g.cells[1 * PICCO_BOMBER_COLS + 5] = PICCO_BOMBER_BLOCK;
    g.power[1 * PICCO_BOMBER_COLS + 5] = PICCO_BOMBER_POW_FIRE;
    g.x16 = 3 * 16 + 8; g.y16 = 1 * 16 + 8;
    assert(picco_bomber_bomb(&g) & PICCO_BOMBER_EV_BOMB);
    assert(!(picco_bomber_bomb(&g) & PICCO_BOMBER_EV_BOMB)); /* max 1 */
    picco_bomber_dir(&g, PICCO_BOMBER_LEFT);
    picco_bomber_tick(&g); picco_bomber_tick(&g); picco_bomber_tick(&g);
    assert(g.x16 == 1 * 16 + 8);
    picco_bomber_dir(&g, PICCO_BOMBER_RIGHT);   /* bomb cell solid now */
    for (int i = 0; i < 3; i++) picco_bomber_tick(&g);
    assert(g.x16 / 16 == 2 && g.x16 <= 2 * 16 + 9);
    g.moving = false;
    g.x16 = 1 * 16 + 8; g.y16 = 3 * 16 + 8;  /* duck down the lane */
    int ev = 0;
    for (int i = 0; i < 20 && !(ev & PICCO_BOMBER_EV_BLAST); i++)
        ev = picco_bomber_tick(&g);
    assert(ev & PICCO_BOMBER_EV_BLAST);
    assert(g.flame[1 * PICCO_BOMBER_COLS + 3] > 0);   /* centre */
    assert(g.flame[1 * PICCO_BOMBER_COLS + 4] > 0);   /* right 1 */
    assert(cell(&g, 5, 1) == PICCO_BOMBER_EMPTY);     /* block broke */
    assert(g.power[1 * PICCO_BOMBER_COLS + 5] ==
           PICCO_BOMBER_POW_FIRE);                    /* revealed */
    assert(g.flame[1 * PICCO_BOMBER_COLS + 6] == 0);  /* blast stops */
    assert(g.flame[2 * PICCO_BOMBER_COLS + 3] > 0);   /* down 1 */
    assert(g.flame[3 * PICCO_BOMBER_COLS + 3] > 0);   /* down 2 = fire */
    assert(g.flame[4 * PICCO_BOMBER_COLS + 3] == 0);  /* past reach */
    assert(g.lives == 3);                             /* survived */

    /* Pillar blocks blast: bomb at (1,2), pillar (2,2) shields (3,2). */
    clear_arena(&g);
    g.x16 = 1 * 16 + 8; g.y16 = 2 * 16 + 8;
    picco_bomber_bomb(&g);
    g.x16 = 1 * 16 + 8; g.y16 = 1 * 16 + 8; g.invuln = 99;
    ev = 0;
    for (int i = 0; i < 20 && !(ev & PICCO_BOMBER_EV_BLAST); i++)
        ev = picco_bomber_tick(&g);
    assert(g.flame[2 * PICCO_BOMBER_COLS + 2] == 0);  /* pillar cell */
    assert(g.flame[2 * PICCO_BOMBER_COLS + 3] == 0);  /* shielded */

    /* Chain reaction: second bomb in blast goes off same tick. */
    clear_arena(&g);
    g.max_bombs = 2;
    g.x16 = 3 * 16 + 8; g.y16 = 1 * 16 + 8;
    picco_bomber_bomb(&g);
    g.x16 = 5 * 16 + 8;
    picco_bomber_bomb(&g);
    g.bombs[0].fuse = 1; g.bombs[1].fuse = 99;
    g.x16 = 1 * 16 + 8; g.y16 = 3 * 16 + 8; g.invuln = 99;
    ev = picco_bomber_tick(&g);
    assert(ev & PICCO_BOMBER_EV_BLAST);
    assert(!g.bombs[0].active && !g.bombs[1].active);
    assert(g.flame[1 * PICCO_BOMBER_COLS + 7] > 0);   /* 2nd blast reach */

    /* Powerup pickup: fire, bomb, speed, life. */
    clear_arena(&g);
    g.max_bombs = 1; g.fire = 2; g.speed = 0;
    g.power[1 * PICCO_BOMBER_COLS + 2] = PICCO_BOMBER_POW_FIRE;
    g.x16 = 2 * 16 + 8; g.y16 = 1 * 16 + 8;
    ev = picco_bomber_tick(&g);
    assert(ev & PICCO_BOMBER_EV_POWER);
    assert(g.fire == 3);
    g.power[1 * PICCO_BOMBER_COLS + 2] = PICCO_BOMBER_POW_BOMB;
    picco_bomber_tick(&g);
    assert(g.max_bombs == 2);
    g.power[1 * PICCO_BOMBER_COLS + 2] = PICCO_BOMBER_POW_SPEED;
    picco_bomber_tick(&g);
    assert(g.speed == 1);
    int lives0 = g.lives;
    g.power[1 * PICCO_BOMBER_COLS + 2] = PICCO_BOMBER_POW_LIFE;
    picco_bomber_tick(&g);
    assert(g.lives == lives0 + 1);

    /* Enemy death in blast + score; player death + respawn. */
    clear_arena(&g);
    g.enemies[0].active = true;
    g.enemies[0].x16 = 4 * 16 + 8; g.enemies[0].y16 = 1 * 16 + 8;
    g.enemies[0].dir = PICCO_BOMBER_LEFT; g.enemies[0].kind = 0;
    g.x16 = 3 * 16 + 8; g.y16 = 1 * 16 + 8;
    picco_bomber_bomb(&g);
    g.bombs[0].fuse = 1;
    g.x16 = 1 * 16 + 8; g.y16 = 3 * 16 + 8;
    int score0 = g.score;
    ev = picco_bomber_tick(&g);
    assert(!g.enemies[0].active);
    assert(g.score > score0);
    /* Player standing in own blast dies, respawns invulnerable. */
    clear_arena(&g);
    g.x16 = 3 * 16 + 8; g.y16 = 1 * 16 + 8;
    picco_bomber_bomb(&g);
    g.bombs[0].fuse = 1;
    lives0 = g.lives;
    ev = picco_bomber_tick(&g);
    assert(ev & PICCO_BOMBER_EV_DIED);
    assert(g.lives == lives0 - 1);
    assert(g.x16 == 1 * 16 + 8 && g.y16 == 1 * 16 + 8);
    assert(g.invuln > 0);
    /* Enemy touch kills too (once invuln ends). */
    g.invuln = 0;
    g.enemies[0].active = true;
    g.enemies[0].x16 = g.x16; g.enemies[0].y16 = g.y16;
    g.enemies[0].dir = PICCO_BOMBER_RIGHT; g.enemies[0].kind = 0;
    lives0 = g.lives;
    ev = picco_bomber_tick(&g);
    assert(ev & PICCO_BOMBER_EV_DIED);
    assert(g.lives == lives0 - 1);
    /* Last life: game over. */
    g.lives = 1; g.invuln = 0;
    g.enemies[0].active = true;
    g.enemies[0].x16 = g.x16; g.enemies[0].y16 = g.y16;
    ev = picco_bomber_tick(&g);
    assert(g.over && (ev & PICCO_BOMBER_EV_OVER));

    /* Door: revealed + enemies cleared -> step in, next level,
     * powerups kept. Locked while enemies remain. */
    picco_bomber_init(&g, 777);
    clear_arena(&g);
    g.door_x = 5; g.door_y = 1; g.door_open = true;
    g.fire = 4;
    g.enemies[0].active = true;
    g.enemies[0].x16 = 11 * 16 + 8; g.enemies[0].y16 = 9 * 16 + 8;
    g.enemies[0].dir = PICCO_BOMBER_LEFT; g.enemies[0].kind = 0;
    g.x16 = 5 * 16 + 8; g.y16 = 1 * 16 + 8;
    picco_bomber_tick(&g);
    assert(g.level == 1);                    /* locked: enemy left */
    g.enemies[0].active = false;
    ev = picco_bomber_tick(&g);
    assert(ev & PICCO_BOMBER_EV_LEVEL);
    assert(g.level == 2 && g.fire == 4);
    assert(active_enemies(&g) == 5);

    /* Save roundtrip mid-game + corruption rejection. */
    picco_bomber_init(&g, 31337);
    picco_bomber_dir(&g, PICCO_BOMBER_RIGHT);
    picco_bomber_bomb(&g);
    for (int i = 0; i < 3; i++) picco_bomber_tick(&g);
    uint8_t buf[PICCO_BOMBER_SAVE_LEN];
    int len = picco_bomber_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= (int)sizeof(buf));
    picco_bomber_t h;
    assert(picco_bomber_unpack(&h, buf, len));
    assert(h.score == g.score && h.level == g.level &&
           h.x16 == g.x16 && h.rng == g.rng);
    assert(memcmp(h.cells, g.cells, sizeof(g.cells)) == 0);
    assert(active_enemies(&h) == active_enemies(&g));
    buf[len / 2] ^= 0xFF;
    assert(!picco_bomber_unpack(&h, buf, len));
    assert(!picco_bomber_unpack(&h, buf, len - 1));

    /* Soak: random-ish play never breaks invariants. */
    picco_bomber_init(&g, 999);
    for (int i = 0; i < 20000 && !g.over; i++) {
        if (i % 7 == 0) picco_bomber_dir(&g, (i / 7) % 4);
        if (i % 11 == 0) picco_bomber_bomb(&g);
        picco_bomber_tick(&g);
        assert(g.x16 >= 8 && g.x16 < PICCO_BOMBER_COLS * 16);
        assert(g.y16 >= 8 && g.y16 < PICCO_BOMBER_ROWS * 16);
        assert(cell(&g, g.x16 / 16, g.y16 / 16) !=
               PICCO_BOMBER_PILLAR);
        for (int e = 0; e < PICCO_BOMBER_ENEMIES; e++)
            if (g.enemies[e].active)
                assert(cell(&g, g.enemies[e].x16 / 16,
                            g.enemies[e].y16 / 16) ==
                       PICCO_BOMBER_EMPTY);
    }

    printf("all bomber tests passed\n");
    return 0;
}
