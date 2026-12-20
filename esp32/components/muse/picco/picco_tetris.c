/* BOOX Picco — Tetris logic. See picco_tetris.h. */
#include "picco_tetris.h"

#include <string.h>

/* Spawn orientations, cells relative to the origin (y down). */
static const int8_t SHAPES[PICCO_TET_PIECES][4][2] = {
    {{-1, 0}, {0, 0}, {1, 0}, {2, 0}},    /* I */
    {{0, 0}, {1, 0}, {0, 1}, {1, 1}},     /* O */
    {{-1, 0}, {0, 0}, {1, 0}, {0, 1}},    /* T */
    {{0, 0}, {1, 0}, {-1, 1}, {0, 1}},    /* S */
    {{-1, 0}, {0, 0}, {0, 1}, {1, 1}},    /* Z */
    {{-1, -1}, {-1, 0}, {0, 0}, {1, 0}},  /* J */
    {{1, -1}, {-1, 0}, {0, 0}, {1, 0}},   /* L */
};

static uint32_t rng_next(picco_tetris_t *g)
{
    uint32_t s = g->rng ? g->rng : 0x9E3779B9u;   /* 0 sticks xorshift */
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    g->rng = s;
    return s;
}

/* The struct is RAM-only, but a wild field must never become an
 * out-of-bounds index or signed overflow in the entry points below
 * (rot+1, x+dx, y+1, bag[bag_pos]). Restore every invariant the
 * logic relies on; a sane game passes through untouched. */
static void sanitize(picco_tetris_t *g)
{
    if (g->piece < 0 || g->piece >= PICCO_TET_PIECES) g->piece = 0;
    if (g->next < 0 || g->next >= PICCO_TET_PIECES) g->next = 0;
    g->rot = ((g->rot % 4) + 4) % 4;
    if (g->x < -2) g->x = -2;
    if (g->x > PICCO_TET_W + 1) g->x = PICCO_TET_W + 1;
    if (g->y < -2) g->y = -2;
    if (g->y > PICCO_TET_H) g->y = PICCO_TET_H;
    if (g->score < 0) g->score = 0;
    if (g->score > 100000000) g->score = 100000000;
    if (g->lines < 0) g->lines = 0;
    if (g->lines > 1000000) g->lines = 1000000;
    g->level = g->lines / 10 + 1;
    if (g->last_clear < 0) g->last_clear = 0;
    if (g->last_clear > 4) g->last_clear = 4;
    if (g->bag_pos < 0) g->bag_pos = 0;
    if (g->bag_pos > PICCO_TET_PIECES) g->bag_pos = PICCO_TET_PIECES;
    /* Board cells are piece+1 (1..7): fold corrupt values back
     * into that range so the renderer never indexes by junk. */
    for (int y = 0; y < PICCO_TET_H; y++)
        for (int x = 0; x < PICCO_TET_W; x++)
            if (g->board[y][x] > PICCO_TET_PIECES)
                g->board[y][x] =
                    (uint8_t)((g->board[y][x] - 1) % PICCO_TET_PIECES + 1);
    /* The bag is a permutation of 0..6; range-clamping alone let
     * a corrupt bag deal the same piece seven times. Keep the
     * first occurrence of each piece, refill duplicate/invalid
     * slots with the pieces that are missing. */
    bool seen[PICCO_TET_PIECES] = {false};
    for (int i = 0; i < PICCO_TET_PIECES; i++) {
        if (g->bag[i] < PICCO_TET_PIECES && !seen[g->bag[i]])
            seen[g->bag[i]] = true;
        else
            g->bag[i] = PICCO_TET_PIECES;   /* refill marker */
    }
    int missing = 0;
    for (int i = 0; i < PICCO_TET_PIECES; i++) {
        if (g->bag[i] != PICCO_TET_PIECES) continue;
        while (missing < PICCO_TET_PIECES && seen[missing]) missing++;
        g->bag[i] = (uint8_t)missing;
        seen[missing] = true;
    }
}

static int deal(picco_tetris_t *g)
{
    if (g->bag_pos < 0) g->bag_pos = 0;
    if (g->bag_pos >= PICCO_TET_PIECES) {
        for (int i = 0; i < PICCO_TET_PIECES; i++) g->bag[i] = (uint8_t)i;
        for (int i = PICCO_TET_PIECES - 1; i > 0; i--) {
            int j = (int)(rng_next(g) % (uint32_t)(i + 1));
            uint8_t t = g->bag[i];
            g->bag[i] = g->bag[j];
            g->bag[j] = t;
        }
        g->bag_pos = 0;
    }
    int piece = g->bag[g->bag_pos++];
    return piece >= 0 && piece < PICCO_TET_PIECES ? piece : 0;
}

void picco_tetris_cells(int piece, int rot, int out[4][2])
{
    if (!out) return;
    if (piece < 0 || piece >= PICCO_TET_PIECES) piece = 0;
    rot &= 3;
    for (int i = 0; i < 4; i++) {
        int x = SHAPES[piece][i][0], y = SHAPES[piece][i][1];
        if (piece != 1) {   /* O never changes */
            for (int r = 0; r < rot; r++) {
                int t = x;
                x = -y;     /* clockwise on screen (y down) */
                y = t;
            }
        }
        out[i][0] = x;
        out[i][1] = y;
    }
}

bool picco_tetris_fits(const picco_tetris_t *g, int x, int y, int rot)
{
    if (!g) return false;
    /* Wild coordinates: cx/cy addition must not overflow. A piece
     * far above the board (cy<0) is legal, far sideways is not. */
    if (x < -4 || x > PICCO_TET_W + 4 || y < -8 || y > PICCO_TET_H)
        return false;
    int cells[4][2];
    picco_tetris_cells(g->piece, rot, cells);
    for (int i = 0; i < 4; i++) {
        int cx = x + cells[i][0], cy = y + cells[i][1];
        if (cx < 0 || cx >= PICCO_TET_W || cy >= PICCO_TET_H) return false;
        if (cy >= 0 && g->board[cy][cx]) return false;
    }
    return true;
}

static void spawn(picco_tetris_t *g)
{
    g->piece = g->next;
    g->next = deal(g);
    g->rot = 0;
    g->x = PICCO_TET_W / 2 - 1;   /* 4: shapes span roughly 3..6 */
    g->y = 1;
    if (!picco_tetris_fits(g, g->x, g->y, g->rot)) g->over = true;
}

void picco_tetris_init(picco_tetris_t *g, uint32_t seed)
{
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x9E3779B9u;
    g->bag_pos = PICCO_TET_PIECES;   /* force a shuffle on first deal */
    g->level = 1;
    g->next = deal(g);
    spawn(g);
}

int picco_tetris_ghost_y(const picco_tetris_t *g)
{
    if (!g) return 0;
    int y = g->y < -8 ? -8 : g->y > PICCO_TET_H ? PICCO_TET_H : g->y;
    /* A piece that doesn't fit where it sits (corrupt overlap) has
     * no ghost below it: descending from here would teleport it
     * through the stack to the first row that happens to fit. */
    if (!picco_tetris_fits(g, g->x, y, g->rot)) return y;
    while (picco_tetris_fits(g, g->x, y + 1, g->rot)) y++;
    return y;
}

bool picco_tetris_move(picco_tetris_t *g, int dx)
{
    if (!g || dx < -PICCO_TET_W || dx > PICCO_TET_W) return false;
    sanitize(g);
    if (g->over || !picco_tetris_fits(g, g->x + dx, g->y, g->rot))
        return false;
    g->x += dx;
    return true;
}

bool picco_tetris_rotate(picco_tetris_t *g)
{
    if (!g) return false;
    sanitize(g);
    if (g->over) return false;
    /* Forgiving kicks: nudge sideways (the I needs two at a wall),
     * then up off the floor/stack. No SRS: slow gravity, big cells. */
    static const int8_t KICKS[][2] = {
        {0, 0}, {-1, 0}, {1, 0}, {-2, 0}, {2, 0}, {0, -1}, {-1, -1}, {1, -1},
    };
    int rot = (g->rot + 1) & 3;
    for (size_t i = 0; i < sizeof(KICKS) / sizeof(KICKS[0]); i++) {
        int x = g->x + KICKS[i][0], y = g->y + KICKS[i][1];
        if (picco_tetris_fits(g, x, y, rot)) {
            g->x = x;
            g->y = y;
            g->rot = rot;
            return true;
        }
    }
    return false;
}

static int lock_piece(picco_tetris_t *g)
{
    sanitize(g);
    int cells[4][2];
    picco_tetris_cells(g->piece, g->rot, cells);
    bool topped_out = false;
    for (int i = 0; i < 4; i++) {
        int cx = g->x + cells[i][0], cy = g->y + cells[i][1];
        if (cy < 0 || cx < 0 || cx >= PICCO_TET_W ||
            cy >= PICCO_TET_H) topped_out = true;
        /* Never overwrite a settled cell: a corrupt overlapping
         * lock used to repaint the stack (and could complete a
         * row it never landed in). Overlap = topped out. */
        else if (g->board[cy][cx]) topped_out = true;
        else g->board[cy][cx] = (uint8_t)(g->piece + 1);
    }

    /* Clear full rows, dropping everything above them. */
    int cleared = 0;
    for (int y = PICCO_TET_H - 1; y >= 0; y--) {
        bool full = true;
        for (int x = 0; x < PICCO_TET_W; x++)
            if (!g->board[y][x]) { full = false; break; }
        if (!full) continue;
        cleared++;
        memmove(&g->board[1][0], &g->board[0][0],
                (size_t)y * PICCO_TET_W);
        memset(&g->board[0][0], 0, PICCO_TET_W);
        y++;   /* the row that fell into this slot may be full too */
    }
    /* A sane board clears at most 4 rows per lock, but a board that
     * somehow holds more full rows must not index past POINTS (or
     * the hub's cheer table, which reads last_clear). */
    g->last_clear = cleared > 4 ? 4 : cleared;
    if (cleared) {
        static const int POINTS[5] = {0, 100, 300, 500, 800};
        int add = POINTS[g->last_clear] *
                  (g->level > 100 ? 100 : g->level);
        g->score = g->score > 100000000 - add ? 100000000
                                               : g->score + add;
        g->lines = g->lines > 1000000 - cleared ? 1000000
                                                 : g->lines + cleared;
        g->level = g->lines / 10 + 1;
    }

    int ev = PICCO_TET_EV_LOCKED | (cleared ? PICCO_TET_EV_LINES : 0);
    if (topped_out) {
        g->over = true;
        return ev | PICCO_TET_EV_OVER;
    }
    spawn(g);
    if (g->over) ev |= PICCO_TET_EV_OVER;
    return ev;
}

int picco_tetris_step(picco_tetris_t *g)
{
    if (!g) return PICCO_TET_EV_OVER;
    sanitize(g);
    if (g->over) return PICCO_TET_EV_OVER;
    g->last_clear = 0;
    if (picco_tetris_fits(g, g->x, g->y + 1, g->rot)) {
        g->y++;
        return 0;
    }
    return lock_piece(g);
}

int picco_tetris_soft_drop(picco_tetris_t *g)
{
    if (!g) return PICCO_TET_EV_OVER;
    sanitize(g);
    if (g->over) return PICCO_TET_EV_OVER;
    g->last_clear = 0;
    if (picco_tetris_fits(g, g->x, g->y + 1, g->rot)) {
        g->y++;
        if (g->score < 100000000) g->score += 1;
        if (g->score > 100000000) g->score = 100000000;
        return 0;
    }
    return lock_piece(g);
}

int picco_tetris_hard_drop(picco_tetris_t *g)
{
    if (!g) return PICCO_TET_EV_OVER;
    sanitize(g);
    if (g->over) return PICCO_TET_EV_OVER;
    g->last_clear = 0;
    int gy = picco_tetris_ghost_y(g);
    if (gy > g->y && g->score < 100000000) g->score += 2 * (gy - g->y);
    if (g->score > 100000000) g->score = 100000000;
    g->y = gy;
    return lock_piece(g);
}

int picco_tetris_gravity_ms(int level)
{
    if (level < 1) level = 1;
    if (level > 10) return 280;   /* floor reached; no overflow */
    int ms = 800 - (level - 1) * 60;
    return ms < 280 ? 280 : ms;
}
