/* Block Corners: polyomino corner-touch board game (Harry's pick,
 * generic). 20x20 board, you vs 3 AI dash, 21 pieces each (89
 * squares). First piece covers your start corner; later pieces must
 * touch your own colour corner-to-corner, never edge-to-edge.
 * Stuck players pass; fewest squares left wins (+15 for placing
 * every piece, +15 more if the monomino goes last).
 * Pure logic, host-tested in tests/test_picco_corners.c. */
#ifndef PICCO_CORNERS_H
#define PICCO_CORNERS_H

#include <stdint.h>
#include <string.h>

#define PICCO_BC_N 20             /* board is 20x20 */
#define PICCO_BC_PIECES 21
#define PICCO_BC_PLAYERS 4
#define PICCO_BC_SAVE_MAX 560

typedef struct {
    uint32_t rng;
    uint8_t board[PICCO_BC_N][PICCO_BC_N];  /* [y][x] 0 empty, 1..4 */
    uint8_t used[PICCO_BC_PLAYERS][PICCO_BC_PIECES];
    int8_t last_piece[PICCO_BC_PLAYERS];    /* for monomino bonus */
    uint8_t turn;                           /* 0 human, 1..3 dash */
    uint8_t over;
    uint8_t last_who;                       /* highlight last move */
    uint8_t last_n;
    int8_t last_cells[5][2];
    uint16_t wins;                          /* human match wins */
    uint16_t played;
} picco_bc_t;

/* The 21 free polyominoes up to 5: 1,1,2,5,12 by size. Cells are
 * (x,y) with min normalised to 0 in orientation 0. */
static const int8_t PICCO_BC_SHAPES[PICCO_BC_PIECES][5][2] = {
    {{0,0},{0,0},{0,0},{0,0},{0,0}},            /* 0 monomino */
    {{0,0},{1,0},{0,0},{0,0},{0,0}},            /* 1 domino */
    {{0,0},{1,0},{2,0},{0,0},{0,0}},            /* 2 I3 */
    {{0,0},{1,0},{0,1},{0,0},{0,0}},            /* 3 V3 */
    {{0,0},{1,0},{2,0},{3,0},{0,0}},            /* 4 I4 */
    {{0,0},{1,0},{0,1},{1,1},{0,0}},            /* 5 O4 */
    {{0,0},{1,0},{2,0},{1,1},{0,0}},            /* 6 T4 */
    {{1,0},{2,0},{0,1},{1,1},{0,0}},            /* 7 S4 */
    {{0,0},{0,1},{0,2},{1,2},{0,0}},            /* 8 L4 */
    {{1,0},{2,0},{0,1},{1,1},{1,2}},            /* 9 F5 */
    {{0,0},{1,0},{2,0},{3,0},{4,0}},            /* 10 I5 */
    {{0,0},{0,1},{0,2},{0,3},{1,3}},            /* 11 L5 */
    {{0,1},{1,1},{2,1},{2,0},{3,0}},            /* 12 N5 */
    {{0,0},{1,0},{2,0},{1,1},{1,2}},            /* 13 T5 */
    {{0,0},{2,0},{0,1},{1,1},{2,1}},            /* 14 U5 */
    {{0,0},{0,1},{0,2},{1,2},{2,2}},            /* 15 V5 */
    {{0,0},{0,1},{1,1},{1,2},{2,2}},            /* 16 W5 */
    {{1,0},{0,1},{1,1},{2,1},{1,2}},            /* 17 X5 */
    {{1,0},{0,1},{1,1},{2,1},{3,1}},            /* 18 Y5 */
    {{0,0},{1,0},{1,1},{1,2},{2,2}},            /* 19 Z5 */
    {{0,0},{1,0},{0,1},{1,1},{0,2}},            /* 20 P5 */
};
static const uint8_t PICCO_BC_SIZES[PICCO_BC_PIECES] = {
    1, 2, 3, 3, 4, 4, 4, 4, 4,
    5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5
};
/* Start corners: human bottom-left in board coords (0,19) is drawn
 * bottom-left; logic corners: 0:(0,0) 1:(19,0) 2:(19,19) 3:(0,19)
 * clockwise. UI rotates so human is bottom-left visually. */
static const int8_t PICCO_BC_CORNER[PICCO_BC_PLAYERS][2] = {
    {0, 0}, {19, 0}, {19, 19}, {0, 19}
};

static uint32_t picco_bc_rand(picco_bc_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static int picco_bc_piece_size(int piece)
{
    if (piece < 0 || piece >= PICCO_BC_PIECES) return 0;
    return PICCO_BC_SIZES[piece];
}

/* Cells of piece in orientation o (0..7: o&3 rotations, o&4 flip),
 * normalised so min x/y are 0. Returns cell count. */
static int picco_bc_piece_cells(int piece, int o, int8_t cells[5][2])
{
    int n = picco_bc_piece_size(piece);
    if (!n) return 0;
    int minx = 99, miny = 99;
    for (int i = 0; i < n; i++) {
        int x = PICCO_BC_SHAPES[piece][i][0];
        int y = PICCO_BC_SHAPES[piece][i][1];
        if (o & 4) x = -x;
        for (int r = 0; r < (o & 3); r++) {
            int t = x; x = -y; y = t;
        }
        cells[i][0] = (int8_t)x;
        cells[i][1] = (int8_t)y;
        if (x < minx) minx = x;
        if (y < miny) miny = y;
    }
    for (int i = 0; i < n; i++) {
        cells[i][0] = (int8_t)(cells[i][0] - minx);
        cells[i][1] = (int8_t)(cells[i][1] - miny);
    }
    return n;
}

static void picco_bc_init(picco_bc_t *g, uint32_t seed)
{
    uint16_t wins = g->wins, played = g->played;
    memset(g, 0, sizeof(*g));
    g->wins = wins;
    g->played = played;
    g->rng = seed ? seed : 0x1234567u;
    for (int p = 0; p < PICCO_BC_PLAYERS; p++) g->last_piece[p] = -1;
    g->turn = 0;
}

static int picco_bc_squares_left(const picco_bc_t *g, int player)
{
    int left = 0;
    for (int i = 0; i < PICCO_BC_PIECES; i++)
        if (!g->used[player][i]) left += PICCO_BC_SIZES[i];
    return left;
}

static int picco_bc_pieces_left(const picco_bc_t *g, int player)
{
    int left = 0;
    for (int i = 0; i < PICCO_BC_PIECES; i++)
        if (!g->used[player][i]) left++;
    return left;
}

static int picco_bc_score(const picco_bc_t *g, int player)
{
    int s = -picco_bc_squares_left(g, player);
    if (picco_bc_pieces_left(g, player) == 0) {
        s += 15;
        if (g->last_piece[player] == 0) s += 15;   /* monomino last */
    }
    return s;
}

static int picco_bc_winner(const picco_bc_t *g)
{
    int best = 0;
    for (int p = 1; p < PICCO_BC_PLAYERS; p++)
        if (picco_bc_score(g, p) > picco_bc_score(g, best)) best = p;
    return best;
}

/* Is placing piece (orientation o) with its normalised origin at
 * (ox,oy) legal for player? */
static int picco_bc_legal(const picco_bc_t *g, int player, int piece,
                          int o, int ox, int oy)
{
    if (player < 0 || player >= PICCO_BC_PLAYERS) return 0;
    if (piece < 0 || piece >= PICCO_BC_PIECES) return 0;
    if (g->used[player][piece]) return 0;
    int8_t cells[5][2];
    int n = picco_bc_piece_cells(piece, o, cells);
    int first = g->last_piece[player] < 0;
    int corner_touch = 0, covers_start = 0;
    for (int i = 0; i < n; i++) {
        int x = ox + cells[i][0], y = oy + cells[i][1];
        if (x < 0 || y < 0 || x >= PICCO_BC_N || y >= PICCO_BC_N)
            return 0;
        if (g->board[y][x]) return 0;
        if (x == PICCO_BC_CORNER[player][0] &&
            y == PICCO_BC_CORNER[player][1])
            covers_start = 1;
        static const int8_t D4[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (int d = 0; d < 4; d++) {
            int nx = x + D4[d][0], ny = y + D4[d][1];
            if (nx < 0 || ny < 0 || nx >= PICCO_BC_N || ny >= PICCO_BC_N)
                continue;
            if (g->board[ny][nx] == player + 1) return 0;  /* edge */
        }
        static const int8_t DG[4][2] = {{1,1},{1,-1},{-1,1},{-1,-1}};
        for (int d = 0; d < 4; d++) {
            int nx = x + DG[d][0], ny = y + DG[d][1];
            if (nx < 0 || ny < 0 || nx >= PICCO_BC_N || ny >= PICCO_BC_N)
                continue;
            if (g->board[ny][nx] == player + 1) corner_touch = 1;
        }
    }
    return first ? covers_start : corner_touch;
}

/* Frontier cells: empty cells a legal piece must cover at least one
 * of (diagonal to own colour, not edge-adjacent; or start corner). */
static int picco_bc_frontier(const picco_bc_t *g, int player,
                             int8_t out[PICCO_BC_N * PICCO_BC_N][2])
{
    if (g->last_piece[player] < 0) {
        out[0][0] = PICCO_BC_CORNER[player][0];
        out[0][1] = PICCO_BC_CORNER[player][1];
        return g->board[out[0][1]][out[0][0]] ? 0 : 1;
    }
    int n = 0;
    for (int y = 0; y < PICCO_BC_N; y++)
        for (int x = 0; x < PICCO_BC_N; x++) {
            if (g->board[y][x]) continue;
            int diag = 0, edge = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    if (!dx && !dy) continue;
                    int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= PICCO_BC_N ||
                        ny >= PICCO_BC_N)
                        continue;
                    if (g->board[ny][nx] == player + 1) {
                        if (dx && dy) diag = 1; else edge = 1;
                    }
                }
            if (diag && !edge) {
                out[n][0] = (int8_t)x;
                out[n][1] = (int8_t)y;
                n++;
            }
        }
    return n;
}

/* Enumerate legal placements via frontier alignment. cb returns
 * nonzero to stop early. */
typedef int (*picco_bc_cb)(void *ctx, int piece, int o, int ox, int oy);
static void picco_bc_each_move(const picco_bc_t *g, int player,
                               picco_bc_cb cb, void *ctx)
{
    int8_t front[PICCO_BC_N * PICCO_BC_N][2];
    int nf = picco_bc_frontier(g, player, front);
    if (!nf) return;
    for (int piece = 0; piece < PICCO_BC_PIECES; piece++) {
        if (g->used[player][piece]) continue;
        int seen_o[8][5][2];
        int seen_n = 0;
        for (int o = 0; o < 8; o++) {
            int8_t cells[5][2];
            int n = picco_bc_piece_cells(piece, o, cells);
            /* Skip duplicate orientations (symmetric pieces). */
            int dup = 0;
            for (int s = 0; s < seen_n && !dup; s++) {
                int same = 1;
                for (int i = 0; i < n && same; i++) {
                    int found = 0;
                    for (int j = 0; j < n; j++)
                        if (seen_o[s][j][0] == cells[i][0] &&
                            seen_o[s][j][1] == cells[i][1])
                            found = 1;
                    if (!found) same = 0;
                }
                if (same) dup = 1;
            }
            if (dup) continue;
            for (int i = 0; i < n; i++) {
                seen_o[seen_n][i][0] = cells[i][0];
                seen_o[seen_n][i][1] = cells[i][1];
            }
            seen_n++;
            for (int f = 0; f < nf; f++)
                for (int i = 0; i < n; i++) {
                    int ox = front[f][0] - cells[i][0];
                    int oy = front[f][1] - cells[i][1];
                    if (picco_bc_legal(g, player, piece, o, ox, oy))
                        if (cb(ctx, piece, o, ox, oy)) return;
                }
        }
    }
}

static int picco_bc_any_cb(void *ctx, int piece, int o, int ox, int oy)
{
    (void)piece; (void)o; (void)ox; (void)oy;
    *(int *)ctx = 1;
    return 1;
}

static int picco_bc_has_move(const picco_bc_t *g, int player)
{
    int found = 0;
    picco_bc_each_move(g, player, picco_bc_any_cb, &found);
    return found;
}

static void picco_bc_check_over(picco_bc_t *g)
{
    for (int p = 0; p < PICCO_BC_PLAYERS; p++)
        if (picco_bc_has_move(g, p)) return;
    g->over = 1;
}

static int picco_bc_place(picco_bc_t *g, int player, int piece, int o,
                          int ox, int oy)
{
    if (g->over || player != g->turn) return 0;
    if (!picco_bc_legal(g, player, piece, o, ox, oy)) return 0;
    int8_t cells[5][2];
    int n = picco_bc_piece_cells(piece, o, cells);
    for (int i = 0; i < n; i++)
        g->board[oy + cells[i][1]][ox + cells[i][0]] =
            (uint8_t)(player + 1);
    g->used[player][piece] = 1;
    g->last_piece[player] = (int8_t)piece;
    g->last_who = (uint8_t)player;
    g->last_n = (uint8_t)n;
    for (int i = 0; i < n; i++) {
        g->last_cells[i][0] = (int8_t)(ox + cells[i][0]);
        g->last_cells[i][1] = (int8_t)(oy + cells[i][1]);
    }
    g->turn = (uint8_t)((g->turn + 1) % PICCO_BC_PLAYERS);
    picco_bc_check_over(g);
    return 1;
}

/* Pass is only for a player with no legal move. */
static int picco_bc_pass(picco_bc_t *g)
{
    if (g->over) return 0;
    if (picco_bc_has_move(g, g->turn)) return 0;
    g->turn = (uint8_t)((g->turn + 1) % PICCO_BC_PLAYERS);
    picco_bc_check_over(g);
    return 1;
}

/* ─── AI: largest pieces first, grow new corners, head centre ─── */
typedef struct {
    picco_bc_t *g;
    int player;
    int best_score, best_piece, best_o, best_ox, best_oy, found;
} picco_bc_ai_ctx;

static int picco_bc_ai_cb(void *vctx, int piece, int o, int ox, int oy)
{
    picco_bc_ai_ctx *c = (picco_bc_ai_ctx *)vctx;
    picco_bc_t *g = c->g;
    int8_t cells[5][2];
    int n = picco_bc_piece_cells(piece, o, cells);
    int score = n * 16;
    /* New frontier corners this placement opens + centre pull. */
    for (int i = 0; i < n; i++) {
        int x = ox + cells[i][0], y = oy + cells[i][1];
        int dc = x - 9; if (dc < 0) dc = -dc;
        int dr = y - 9; if (dr < 0) dr = -dr;
        score -= (dc + dr) / 4;
        static const int8_t DG[4][2] = {{1,1},{1,-1},{-1,1},{-1,-1}};
        for (int d = 0; d < 4; d++) {
            int nx = x + DG[d][0], ny = y + DG[d][1];
            if (nx < 0 || ny < 0 || nx >= PICCO_BC_N || ny >= PICCO_BC_N)
                continue;
            if (!g->board[ny][nx]) score += 2;
        }
        /* Blocking: sitting edge-adjacent to an opponent kills
         * their frontier cell. */
        static const int8_t D4[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (int d = 0; d < 4; d++) {
            int nx = x + D4[d][0], ny = y + D4[d][1];
            if (nx < 0 || ny < 0 || nx >= PICCO_BC_N || ny >= PICCO_BC_N)
                continue;
            if (g->board[ny][nx] && g->board[ny][nx] != c->player + 1)
                score += 1;
        }
    }
    score += (int)(picco_bc_rand(g) % 7);
    if (!c->found || score > c->best_score) {
        c->found = 1;
        c->best_score = score;
        c->best_piece = piece;
        c->best_o = o;
        c->best_ox = ox;
        c->best_oy = oy;
    }
    return 0;
}

/* Play current player's turn (AI). Returns 1 if it placed or
 * passed, 0 if game over. */
static int picco_bc_ai_move(picco_bc_t *g)
{
    if (g->over) return 0;
    picco_bc_ai_ctx c;
    memset(&c, 0, sizeof(c));
    c.g = g;
    c.player = g->turn;
    picco_bc_each_move(g, g->turn, picco_bc_ai_cb, &c);
    if (!c.found) return picco_bc_pass(g);
    return picco_bc_place(g, c.player, c.best_piece, c.best_o,
                          c.best_ox, c.best_oy);
}

/* Hint for the human: same chooser. 1 + fills piece/o/ox/oy. */
static int picco_bc_hint(picco_bc_t *g, int *piece, int *o, int *ox,
                         int *oy)
{
    picco_bc_ai_ctx c;
    memset(&c, 0, sizeof(c));
    c.g = g;
    c.player = 0;
    picco_bc_each_move(g, 0, picco_bc_ai_cb, &c);
    if (!c.found) return 0;
    *piece = c.best_piece; *o = c.best_o;
    *ox = c.best_ox; *oy = c.best_oy;
    return 1;
}

/* ─── Save pack/unpack (versioned, FNV checksum) ─── */
static uint32_t picco_bc_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static int picco_bc_pack(const picco_bc_t *g, uint8_t *buf, int cap)
{
    int need = 2 + 4 + PICCO_BC_N * PICCO_BC_N +
               PICCO_BC_PLAYERS * PICCO_BC_PIECES + 4 + 4 + 10 + 2 + 2 + 4;
    if (cap < need) return 0;
    int i = 0;
    buf[i++] = 'B'; buf[i++] = 'C';
    memcpy(buf + i, &g->rng, 4); i += 4;
    memcpy(buf + i, g->board, PICCO_BC_N * PICCO_BC_N);
    i += PICCO_BC_N * PICCO_BC_N;
    memcpy(buf + i, g->used, PICCO_BC_PLAYERS * PICCO_BC_PIECES);
    i += PICCO_BC_PLAYERS * PICCO_BC_PIECES;
    for (int p = 0; p < PICCO_BC_PLAYERS; p++)
        buf[i++] = (uint8_t)g->last_piece[p];
    buf[i++] = g->turn;
    buf[i++] = g->over;
    buf[i++] = g->last_who;
    buf[i++] = g->last_n;
    for (int k = 0; k < 5; k++) {
        buf[i++] = (uint8_t)g->last_cells[k][0];
        buf[i++] = (uint8_t)g->last_cells[k][1];
    }
    memcpy(buf + i, &g->wins, 2); i += 2;
    memcpy(buf + i, &g->played, 2); i += 2;
    uint32_t h = picco_bc_fnv(buf, i);
    memcpy(buf + i, &h, 4); i += 4;
    return i;
}

static int picco_bc_unpack(picco_bc_t *g, const uint8_t *buf, int len)
{
    int need = 2 + 4 + PICCO_BC_N * PICCO_BC_N +
               PICCO_BC_PLAYERS * PICCO_BC_PIECES + 4 + 4 + 10 + 2 + 2 + 4;
    if (len != need || buf[0] != 'B' || buf[1] != 'C') return 0;
    uint32_t h;
    memcpy(&h, buf + len - 4, 4);
    if (h != picco_bc_fnv(buf, len - 4)) return 0;
    picco_bc_t t;
    memset(&t, 0, sizeof(t));
    int i = 2;
    memcpy(&t.rng, buf + i, 4); i += 4;
    memcpy(t.board, buf + i, PICCO_BC_N * PICCO_BC_N);
    i += PICCO_BC_N * PICCO_BC_N;
    memcpy(t.used, buf + i, PICCO_BC_PLAYERS * PICCO_BC_PIECES);
    i += PICCO_BC_PLAYERS * PICCO_BC_PIECES;
    for (int p = 0; p < PICCO_BC_PLAYERS; p++)
        t.last_piece[p] = (int8_t)buf[i++];
    t.turn = buf[i++];
    t.over = buf[i++];
    t.last_who = buf[i++];
    t.last_n = buf[i++];
    for (int k = 0; k < 5; k++) {
        t.last_cells[k][0] = (int8_t)buf[i++];
        t.last_cells[k][1] = (int8_t)buf[i++];
    }
    memcpy(&t.wins, buf + i, 2); i += 2;
    memcpy(&t.played, buf + i, 2); i += 2;
    /* Consistency: ranges + placed squares match used pieces. */
    if (t.turn >= PICCO_BC_PLAYERS || t.over > 1 ||
        t.last_who >= PICCO_BC_PLAYERS || t.last_n > 5)
        return 0;
    for (int p = 0; p < PICCO_BC_PLAYERS; p++) {
        if (t.last_piece[p] < -1 || t.last_piece[p] >= PICCO_BC_PIECES)
            return 0;
        int placed = 0, expect = 0;
        for (int y = 0; y < PICCO_BC_N; y++)
            for (int x = 0; x < PICCO_BC_N; x++) {
                if (t.board[y][x] > PICCO_BC_PLAYERS) return 0;
                if (t.board[y][x] == p + 1) placed++;
            }
        for (int k = 0; k < PICCO_BC_PIECES; k++) {
            if (t.used[p][k] > 1) return 0;
            if (t.used[p][k]) expect += PICCO_BC_SIZES[k];
        }
        if (placed != expect) return 0;
    }
    *g = t;
    return 1;
}

#endif /* PICCO_CORNERS_H */
