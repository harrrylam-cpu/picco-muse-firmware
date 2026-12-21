/* Hop Frog logic tests: collision, log carry/drown, bays, levels. */
#include <assert.h>
#include <stdio.h>
#include "../picco_hop.h"

int main(void)
{
    picco_hop_t g;
    picco_hop_init(&g, 1);
    assert(g.lives == 3 && g.level == 1 && g.row == PICCO_HOP_ROWS - 1);
    assert(g.col16 == (PICCO_HOP_COLS / 2) * 16);

    /* Hop up scores once per new furthest row, bounds clamp.
     * Sidestep on the start bank to a column with no car above. */
    while (picco_hop_vehicle_at(&g, PICCO_HOP_ROWS - 2, g.col16 + 8))
        picco_hop_move(&g, 1, 0);
    int ev = picco_hop_move(&g, 0, -1);
    assert(ev & PICCO_HOP_EV_HOP);
    assert(g.score == 10);
    picco_hop_move(&g, 0, 1);
    picco_hop_move(&g, 0, -1);
    assert(g.score == 10);            /* no farming the same row */
    for (int i = 0; i < 30; i++) picco_hop_move(&g, -1, 0);
    assert(g.col16 == 0);
    for (int i = 0; i < 40; i++) picco_hop_move(&g, 1, 0);
    assert(g.col16 == (PICCO_HOP_COLS - 1) * 16);

    /* Road collision: park the frog on a vehicle cell. */
    picco_hop_init(&g, 1);
    g.row = 7;                        /* first road lane */
    int hit_col = -1;
    for (int c = 0; c < PICCO_HOP_COLS; c++) {
        g.col16 = c * 16;
        if (picco_hop_vehicle_at(&g, g.row, g.col16 + 8)) { hit_col = c; break; }
    }
    assert(hit_col >= 0);
    ev = picco_hop_tick(&g);
    assert(ev & PICCO_HOP_EV_DIED);
    assert(g.lives == 2 && g.row == PICCO_HOP_ROWS - 1);

    /* River: on a log the frog is carried; off a log it drowns. */
    picco_hop_init(&g, 1);
    g.row = 3;                        /* a river lane */
    int log_col = -1, wet_col = -1;
    for (int c = 0; c < PICCO_HOP_COLS; c++) {
        if (picco_hop_log_at(&g, g.row, c * 16 + 8)) { if (log_col < 0) log_col = c; }
        else if (wet_col < 0) wet_col = c;
    }
    assert(log_col >= 0 && wet_col >= 0);
    g.col16 = log_col * 16;
    int before = g.col16;
    ev = picco_hop_tick(&g);
    assert(!(ev & PICCO_HOP_EV_DIED));
    assert(g.col16 == before + picco_hop_lane_speed(&g, 3));
    g.col16 = wet_col * 16;
    /* The tick above moved the logs; re-find open water. */
    for (int c = 0; c < PICCO_HOP_COLS; c++)
        if (!picco_hop_log_at(&g, g.row, c * 16 + 8)) { g.col16 = c * 16; break; }
    ev = picco_hop_tick(&g);
    assert(ev & PICCO_HOP_EV_DIED);

    /* Carried off the edge dies. */
    picco_hop_init(&g, 1);
    g.row = 1;
    g.col16 = picco_hop_lane_speed(&g, 1) > 0
                  ? (PICCO_HOP_COLS - 1) * 16 : 0;
    /* Force a log under the frog by scanning ticks is fragile;
     * instead verify the carry bound helper directly. */
    assert(picco_hop_off_board(-1));
    assert(picco_hop_off_board(PICCO_HOP_COLS * 16));
    assert(!picco_hop_off_board(0));

    /* Bays: landing in an open bay fills it and respawns;
     * hedge and filled bay kill; all five = next level, faster. */
    picco_hop_init(&g, 1);
    g.row = 1;
    g.col16 = picco_hop_bay_col(0) * 16;
    ev = picco_hop_move(&g, 0, -1);
    assert(ev & PICCO_HOP_EV_BAY);
    assert(g.bays & 1);
    assert(g.row == PICCO_HOP_ROWS - 1);
    int score1 = g.score;
    assert(score1 >= 100);
    g.row = 1;
    g.col16 = picco_hop_bay_col(0) * 16;
    ev = picco_hop_move(&g, 0, -1);
    assert(ev & PICCO_HOP_EV_DIED);   /* filled bay */
    g.row = 1;
    g.col16 = 0;                      /* hedge */
    ev = picco_hop_move(&g, 0, -1);
    assert(ev & PICCO_HOP_EV_DIED);
    int speed1 = picco_hop_lane_speed(&g, 7);
    g.bays = 0x1E;                    /* only bay 0 open... */
    g.bays = 0x1F & ~1;               /* bays 1-4 filled */
    g.lives = 3;
    g.row = 1;
    g.col16 = picco_hop_bay_col(0) * 16;
    ev = picco_hop_move(&g, 0, -1);
    assert(ev & PICCO_HOP_EV_LEVEL);
    assert(g.level == 2 && g.bays == 0);
    int speed2 = picco_hop_lane_speed(&g, 7);
    assert(speed2 != speed1);
    assert((speed2 < 0 ? -speed2 : speed2) >
           (speed1 < 0 ? -speed1 : speed1));

    /* Game over after last life; moves/ticks then inert. */
    picco_hop_init(&g, 1);
    g.lives = 1;
    g.row = 1;
    g.col16 = 0;
    ev = picco_hop_move(&g, 0, -1);
    assert((ev & PICCO_HOP_EV_DIED) && (ev & PICCO_HOP_EV_OVER));
    assert(g.over);
    assert(picco_hop_move(&g, 0, -1) == 0);
    assert(picco_hop_tick(&g) == 0);

    /* Timeout kills. */
    picco_hop_init(&g, 1);
    g.time_left = 1;
    ev = picco_hop_tick(&g);
    assert(ev & PICCO_HOP_EV_DIED);

    /* Lane offset for every row: rows 11/12 shift the seed by 33/36
     * unmasked (UB). Offset stays in [-period16, 0) and object_at
     * agrees with it; run under UBSan to catch a regression. */
    picco_hop_init(&g, 0xDEADBEEFu);
    for (int r = 0; r < PICCO_HOP_ROWS; r++) {
        int period16 = picco_hop_lane_period(r) * 16;
        int off = picco_hop_lane_offset(&g, r);
        assert(off >= -period16 && off < 0);
        assert(picco_hop_object_at(&g, r, off + period16 + 8) ==
               (picco_hop_lane_len(r) * 16 > 8));
    }

    printf("all hop tests passed\n");
    return 0;
}
