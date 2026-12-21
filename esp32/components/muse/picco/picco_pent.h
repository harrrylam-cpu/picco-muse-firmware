/* Pentomino pure logic: the 12 pentominoes (F I L P N T U V W X
 * Y Z, 5 cells each, 60 total) tile a 60-cell board: the classic
 * 6x10 / 5x12 / 4x15 / 3x20 rectangles plus two 8x8 boards with
 * 4 holes. Place every piece exactly once, no overlaps.
 *
 * Hint/solve is a bounded exact-cover search: playable cells are
 * bits in a uint64_t mask, every legal placement of every piece
 * is precomputed per board, and the search branches on the empty
 * cell with the fewest placements (MRV), which keeps even the
 * 3x20 rectangle inside the node bound. Header-only, host-tested. */
#ifndef PICCO_PENT_H
#define PICCO_PENT_H

#include <stdint.h>
#include <string.h>

/* Solver/orientation tables are ~24 KB: PSRAM on device, never internal
 * RAM (they starved muse_ui_start's internal UI-task stack, boot loop
 * 2026-12-21). Host tests get plain statics. */
#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define PICCO_PENT_EXT EXT_RAM_BSS_ATTR
#else
#define PICCO_PENT_EXT
#endif

#define PICCO_PENT_PIECES 12
#define PICCO_PENT_BOARDS 6
#define PICCO_PENT_MAXR 8
#define PICCO_PENT_MAXC 20
#define PICCO_PENT_HOLE (-2)
#define PICCO_PENT_SAVE_MAX 128
#define PICCO_PENT_NODE_MAX 60000

static const char *const PICCO_PENT_SHAPES[PICCO_PENT_PIECES] = {
    ".##/##./.#.",   /* F */
    "#####",         /* I */
    "#.../####",     /* L */
    "##/##/#.",      /* P */
    "..##/###.",     /* N */
    "###/.#./.#.",   /* T */
    "#.#/###",       /* U */
    "#../#../###",   /* V */
    "#../##./.##",   /* W */
    ".#./###/.#.",   /* X */
    ".#/##/.#/.#",   /* Y */
    "##./.#./.##",   /* Z */
};
static const char PICCO_PENT_LETTERS[PICCO_PENT_PIECES + 1] =
    "FILPNTUVWXYZ";

/* Board table: rows, cols, hole mask rows (bit c = hole). */
typedef struct { int8_t rows, cols; uint32_t holes[PICCO_PENT_MAXR]; }
    picco_pent_board_t;
static const picco_pent_board_t PICCO_PENT_BOARD_T[PICCO_PENT_BOARDS] = {
    {6, 10, {0, 0, 0, 0, 0, 0, 0, 0}},              /* 6x10 */
    {5, 12, {0, 0, 0, 0, 0, 0, 0, 0}},              /* 5x12 */
    {4, 15, {0, 0, 0, 0, 0, 0, 0, 0}},              /* 4x15 */
    {3, 20, {0, 0, 0, 0, 0, 0, 0, 0}},              /* 3x20 */
    {8, 8, {0, 0, 0, 0x18, 0x18, 0, 0, 0}},         /* 8x8 centre hole */
    {8, 8, {0x81, 0, 0, 0, 0, 0, 0, 0x81}},         /* 8x8 corner holes */
};

typedef struct {
    int8_t board;                 /* puzzle index */
    int8_t rows, cols;
    int8_t grid[PICCO_PENT_MAXR * PICCO_PENT_MAXC]; /* -1 empty,
                                        PICCO_PENT_HOLE, else piece */
    int8_t used[PICCO_PENT_PIECES];
    int8_t pori[PICCO_PENT_PIECES];   /* placed orientation */
    int8_t prow[PICCO_PENT_PIECES];
    int8_t pcol[PICCO_PENT_PIECES];
    uint8_t placed;
    uint8_t solved;
    uint32_t solved_mask;         /* bit per solved board */
} picco_pent_t;

/* ── Orientations (generated once, deduped) ──────────────────── */
static int8_t s_pent_ori_n[PICCO_PENT_PIECES];
static PICCO_PENT_EXT int8_t s_pent_ori_cells[PICCO_PENT_PIECES][8][5][2];
static int8_t s_pent_ori_w[PICCO_PENT_PIECES][8];
static int8_t s_pent_ori_h[PICCO_PENT_PIECES][8];
static int s_pent_ori_ready = 0;

static void picco_pent_ori_init(void)
{
    if (s_pent_ori_ready) return;
    s_pent_ori_ready = 1;
    for (int p = 0; p < PICCO_PENT_PIECES; p++) {
        int base[5][2], nb = 0, r = 0, c = 0;
        for (const char *s = PICCO_PENT_SHAPES[p]; *s; s++) {
            if (*s == '/') { r++; c = 0; }
            else {
                if (*s == '#') { base[nb][0] = r; base[nb][1] = c; nb++; }
                c++;
            }
        }
        int n = 0;
        for (int flip = 0; flip < 2; flip++) {
            int cur[5][2];
            for (int i = 0; i < 5; i++) {
                cur[i][0] = base[i][0];
                cur[i][1] = flip ? -base[i][1] : base[i][1];
            }
            for (int rot = 0; rot < 4; rot++) {
                int mr = 99, mc = 99;
                for (int i = 0; i < 5; i++) {
                    if (cur[i][0] < mr) mr = cur[i][0];
                    if (cur[i][1] < mc) mc = cur[i][1];
                }
                int norm[5][2];
                for (int i = 0; i < 5; i++) {
                    norm[i][0] = cur[i][0] - mr;
                    norm[i][1] = cur[i][1] - mc;
                }
                /* sort by (r,c) for dedupe */
                for (int i = 0; i < 5; i++)
                    for (int j = i + 1; j < 5; j++)
                        if (norm[j][0] < norm[i][0] ||
                            (norm[j][0] == norm[i][0] &&
                             norm[j][1] < norm[i][1])) {
                            int tr = norm[i][0], tc = norm[i][1];
                            norm[i][0] = norm[j][0];
                            norm[i][1] = norm[j][1];
                            norm[j][0] = tr; norm[j][1] = tc;
                        }
                int dup = 0;
                for (int o = 0; o < n && !dup; o++) {
                    dup = 1;
                    for (int i = 0; i < 5; i++)
                        if (s_pent_ori_cells[p][o][i][0] != norm[i][0] ||
                            s_pent_ori_cells[p][o][i][1] != norm[i][1])
                            dup = 0;
                }
                if (!dup && n < 8) {
                    int w = 0, h = 0;
                    for (int i = 0; i < 5; i++) {
                        s_pent_ori_cells[p][n][i][0] = (int8_t)norm[i][0];
                        s_pent_ori_cells[p][n][i][1] = (int8_t)norm[i][1];
                        if (norm[i][1] + 1 > w) w = norm[i][1] + 1;
                        if (norm[i][0] + 1 > h) h = norm[i][0] + 1;
                    }
                    s_pent_ori_w[p][n] = (int8_t)w;
                    s_pent_ori_h[p][n] = (int8_t)h;
                    n++;
                }
                for (int i = 0; i < 5; i++) {   /* rotate 90 */
                    int tr = cur[i][1], tc = -cur[i][0];
                    cur[i][0] = tr; cur[i][1] = tc;
                }
            }
        }
        s_pent_ori_n[p] = (int8_t)n;
    }
}

static int picco_pent_piece_cells(int piece)
{
    return (piece >= 0 && piece < PICCO_PENT_PIECES) ? 5 : 0;
}

static char picco_pent_piece_letter(int piece)
{
    return (piece >= 0 && piece < PICCO_PENT_PIECES)
               ? PICCO_PENT_LETTERS[piece] : '?';
}

static int picco_pent_orient_count(int piece)
{
    if (piece < 0 || piece >= PICCO_PENT_PIECES) return 0;
    picco_pent_ori_init();
    return s_pent_ori_n[piece];
}

static int picco_pent_orient_w(int piece, int ori)
{
    if (ori < 0 || ori >= picco_pent_orient_count(piece)) return 0;
    return s_pent_ori_w[piece][ori];
}

static int picco_pent_orient_h(int piece, int ori)
{
    if (ori < 0 || ori >= picco_pent_orient_count(piece)) return 0;
    return s_pent_ori_h[piece][ori];
}

static int picco_pent_orient_at(int piece, int ori, int r, int c)
{
    if (ori < 0 || ori >= picco_pent_orient_count(piece)) return 0;
    for (int i = 0; i < 5; i++)
        if (s_pent_ori_cells[piece][ori][i][0] == r &&
            s_pent_ori_cells[piece][ori][i][1] == c)
            return 1;
    return 0;
}

/* Rotate/flip helper for the UI: orientation index of the piece
 * rotated 90 degrees (or flipped) from `ori`. */
static int picco_pent_orient_transform(int piece, int ori, int flip)
{
    int n = picco_pent_orient_count(piece);
    if (ori < 0 || ori >= n) return 0;
    int want[5][2];
    for (int i = 0; i < 5; i++) {
        int r = s_pent_ori_cells[piece][ori][i][0];
        int c = s_pent_ori_cells[piece][ori][i][1];
        want[i][0] = flip ? r : c;
        want[i][1] = flip ? -c : -r;
    }
    int mr = 99, mc = 99;
    for (int i = 0; i < 5; i++) {
        if (want[i][0] < mr) mr = want[i][0];
        if (want[i][1] < mc) mc = want[i][1];
    }
    for (int o = 0; o < n; o++) {
        int match = 1;
        for (int i = 0; i < 5 && match; i++) {
            int found = 0;
            for (int j = 0; j < 5; j++)
                if (s_pent_ori_cells[piece][o][j][0] == want[i][0] - mr &&
                    s_pent_ori_cells[piece][o][j][1] == want[i][1] - mc)
                    found = 1;
            if (!found) match = 0;
        }
        if (match) return o;
    }
    return ori;
}

/* ── Game state ──────────────────────────────────────────────── */
static void picco_pent_setup(picco_pent_t *g, int board)
{
    if (board < 0) board = 0;
    if (board >= PICCO_PENT_BOARDS) board = PICCO_PENT_BOARDS - 1;
    uint32_t mask = g->solved_mask;
    memset(g, 0, sizeof(*g));
    g->solved_mask = mask;
    g->board = (int8_t)board;
    g->rows = PICCO_PENT_BOARD_T[board].rows;
    g->cols = PICCO_PENT_BOARD_T[board].cols;
    for (int r = 0; r < PICCO_PENT_MAXR; r++)
        for (int c = 0; c < PICCO_PENT_MAXC; c++) {
            int8_t v = -1;
            if (r < g->rows && c < g->cols &&
                (PICCO_PENT_BOARD_T[board].holes[r] & (1u << c)))
                v = PICCO_PENT_HOLE;
            g->grid[r * PICCO_PENT_MAXC + c] = v;
        }
    for (int p = 0; p < PICCO_PENT_PIECES; p++)
        g->pori[p] = g->prow[p] = g->pcol[p] = -1;
}

static void picco_pent_init(picco_pent_t *g, int board)
{
    memset(g, 0, sizeof(*g));
    picco_pent_setup(g, board);
}

static void picco_pent_set_board(picco_pent_t *g, int board)
{
    picco_pent_setup(g, board);
}

static void picco_pent_clear(picco_pent_t *g)
{
    picco_pent_setup(g, g->board);
}

static int picco_pent_cell(const picco_pent_t *g, int r, int c)
{
    if (r < 0 || r >= g->rows || c < 0 || c >= g->cols)
        return PICCO_PENT_HOLE;
    return g->grid[r * PICCO_PENT_MAXC + c];
}

static int picco_pent_can_place(const picco_pent_t *g, int piece,
                                int ori, int r, int c)
{
    if (piece < 0 || piece >= PICCO_PENT_PIECES) return 0;
    if (ori < 0 || ori >= picco_pent_orient_count(piece)) return 0;
    if (g->used[piece]) return 0;
    for (int i = 0; i < 5; i++) {
        int rr = r + s_pent_ori_cells[piece][ori][i][0];
        int cc = c + s_pent_ori_cells[piece][ori][i][1];
        if (picco_pent_cell(g, rr, cc) != -1) return 0;
    }
    return 1;
}

static void picco_pent_refresh_solved(picco_pent_t *g)
{
    g->solved = (g->placed == PICCO_PENT_PIECES);
    if (g->solved) g->solved_mask |= (1u << g->board);
}

static int picco_pent_place(picco_pent_t *g, int piece, int ori,
                            int r, int c)
{
    if (!picco_pent_can_place(g, piece, ori, r, c)) return 0;
    for (int i = 0; i < 5; i++) {
        int rr = r + s_pent_ori_cells[piece][ori][i][0];
        int cc = c + s_pent_ori_cells[piece][ori][i][1];
        g->grid[rr * PICCO_PENT_MAXC + cc] = (int8_t)piece;
    }
    g->used[piece] = 1;
    g->pori[piece] = (int8_t)ori;
    g->prow[piece] = (int8_t)r;
    g->pcol[piece] = (int8_t)c;
    g->placed++;
    picco_pent_refresh_solved(g);
    return 1;
}

static int picco_pent_lift(picco_pent_t *g, int piece)
{
    if (piece < 0 || piece >= PICCO_PENT_PIECES) return 0;
    if (!g->used[piece]) return 0;
    for (int i = 0; i < PICCO_PENT_MAXR * PICCO_PENT_MAXC; i++)
        if (g->grid[i] == piece) g->grid[i] = -1;
    g->used[piece] = 0;
    g->pori[piece] = g->prow[piece] = g->pcol[piece] = -1;
    g->placed--;
    picco_pent_refresh_solved(g);
    return 1;
}

static int picco_pent_solved_count(const picco_pent_t *g)
{
    int n = 0;
    for (int b = 0; b < PICCO_PENT_BOARDS; b++)
        if (g->solved_mask & (1u << b)) n++;
    return n;
}

/* ── Exact-cover solver (MRV over placement masks) ───────────── */
#define PICCO_PENT_PL_MAX 2200
static PICCO_PENT_EXT uint64_t s_pent_pl_mask[PICCO_PENT_PL_MAX];
static PICCO_PENT_EXT uint16_t s_pent_pl_meta[PICCO_PENT_PL_MAX]; /* ori|r|c packed */
static int16_t s_pent_pl_start[PICCO_PENT_PIECES + 1];
static int s_pent_pl_n;
static PICCO_PENT_EXT int s_pent_idx[PICCO_PENT_MAXR][PICCO_PENT_MAXC];
static int s_pent_nodes;
static int8_t s_pent_sol_piece[PICCO_PENT_PIECES];
static int8_t s_pent_sol_ori[PICCO_PENT_PIECES];
static int8_t s_pent_sol_r[PICCO_PENT_PIECES];
static int8_t s_pent_sol_c[PICCO_PENT_PIECES];

static int picco_pent_dfs(uint64_t occ, uint32_t used_mask, int depth,
                          int want)
{
    if (depth == want) return 1;
    if (++s_pent_nodes > PICCO_PENT_NODE_MAX) return 0;
    /* Count, per empty cell, placements of unused pieces that fit;
     * branch on the cell with the fewest (0 = dead end). */
    int counts[60];
    for (int i = 0; i < 60; i++) counts[i] = 0;
    for (int p = 0; p < PICCO_PENT_PIECES; p++) {
        if (used_mask & (1u << p)) continue;
        for (int i = s_pent_pl_start[p]; i < s_pent_pl_start[p + 1];
             i++) {
            uint64_t m = s_pent_pl_mask[i];
            if (m & occ) continue;
            while (m) {
                int b = __builtin_ctzll(m);
                counts[b]++;
                m &= m - 1;
            }
        }
    }
    int best = -1, best_n = 1000000;
    for (int i = 0; i < 60; i++) {
        if (occ & (1ull << i)) continue;
        if (counts[i] == 0) return 0;
        if (counts[i] < best_n) { best_n = counts[i]; best = i; }
    }
    if (best < 0) return depth == want;
    for (int p = 0; p < PICCO_PENT_PIECES; p++) {
        if (used_mask & (1u << p)) continue;
        for (int i = s_pent_pl_start[p]; i < s_pent_pl_start[p + 1];
             i++) {
            uint64_t m = s_pent_pl_mask[i];
            if (!(m & (1ull << best)) || (m & occ)) continue;
            uint16_t meta = s_pent_pl_meta[i];
            s_pent_sol_piece[depth] = (int8_t)p;
            s_pent_sol_ori[depth] = (int8_t)(meta & 7);
            s_pent_sol_r[depth] = (int8_t)((meta >> 3) & 7);
            s_pent_sol_c[depth] = (int8_t)((meta >> 6) & 31);
            if (picco_pent_dfs(occ | m, used_mask | (1u << p),
                               depth + 1, want))
                return 1;
            if (s_pent_nodes > PICCO_PENT_NODE_MAX) return 0;
        }
    }
    return 0;
}

/* Solve from the current position (placed pieces stay). On success
 * fills the arrays with placements for the unplaced pieces and
 * returns their count; 0 if unsolvable within the node bound. */
static int picco_pent_solve(const picco_pent_t *g,
                            int8_t *out_piece, int8_t *out_ori,
                            int8_t *out_r, int8_t *out_c)
{
    picco_pent_ori_init();
    int nidx = 0;
    for (int r = 0; r < PICCO_PENT_MAXR; r++)
        for (int c = 0; c < PICCO_PENT_MAXC; c++)
            s_pent_idx[r][c] =
                (r < g->rows && c < g->cols &&
                 picco_pent_cell(g, r, c) != PICCO_PENT_HOLE)
                    ? nidx++ : -1;
    if (nidx != 60) return 0;
    uint64_t occ = 0;
    uint32_t used_mask = 0;
    for (int r = 0; r < g->rows; r++)
        for (int c = 0; c < g->cols; c++)
            if (picco_pent_cell(g, r, c) >= 0)
                occ |= 1ull << s_pent_idx[r][c];
    for (int p = 0; p < PICCO_PENT_PIECES; p++)
        if (g->used[p]) used_mask |= 1u << p;
    /* Precompute every placement of every piece on this board. */
    s_pent_pl_n = 0;
    for (int p = 0; p < PICCO_PENT_PIECES; p++) {
        s_pent_pl_start[p] = (int16_t)s_pent_pl_n;
        for (int o = 0; o < s_pent_ori_n[p]; o++) {
            int h = s_pent_ori_h[p][o], w = s_pent_ori_w[p][o];
            for (int r = 0; r + h <= g->rows; r++)
                for (int c = 0; c + w <= g->cols; c++) {
                    uint64_t m = 0;
                    int ok = 1;
                    for (int i = 0; i < 5; i++) {
                        int rr = r + s_pent_ori_cells[p][o][i][0];
                        int cc = c + s_pent_ori_cells[p][o][i][1];
                        if (s_pent_idx[rr][cc] < 0) { ok = 0; break; }
                        m |= 1ull << s_pent_idx[rr][cc];
                    }
                    if (!ok || s_pent_pl_n >= PICCO_PENT_PL_MAX)
                        continue;
                    s_pent_pl_mask[s_pent_pl_n] = m;
                    s_pent_pl_meta[s_pent_pl_n] = (uint16_t)(
                        o | (r << 3) | (c << 6));
                    s_pent_pl_n++;
                }
        }
    }
    s_pent_pl_start[PICCO_PENT_PIECES] = (int16_t)s_pent_pl_n;
    int want = PICCO_PENT_PIECES - g->placed;
    if (want <= 0) return 0;
    s_pent_nodes = 0;
    if (!picco_pent_dfs(occ, used_mask, 0, want)) return 0;
    for (int i = 0; i < want; i++) {
        out_piece[i] = s_pent_sol_piece[i];
        out_ori[i] = s_pent_sol_ori[i];
        out_r[i] = s_pent_sol_r[i];
        out_c[i] = s_pent_sol_c[i];
    }
    return want;
}

static int picco_pent_hint(const picco_pent_t *g,
                           int *piece, int *ori, int *r, int *c)
{
    int8_t sp[12], so[12], sr[12], sc[12];
    if (!picco_pent_solve(g, sp, so, sr, sc)) return 0;
    *piece = sp[0]; *ori = so[0]; *r = sr[0]; *c = sc[0];
    return 1;
}

/* ── Save pack/unpack (versioned, FNV checksum, validated) ───── */
static uint32_t picco_pent_fnv(const uint8_t *buf, int len)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < len; i++) {
        h ^= buf[i];
        h *= 16777619u;
    }
    return h;
}

static int picco_pent_pack(const picco_pent_t *g, uint8_t *buf, int cap)
{
    /* magic2 ver1 board1 mask4, per piece used/ori/r/c (4x12) */
    int len = 4 + 4 + PICCO_PENT_PIECES * 4 + 4;
    if (cap < len) return 0;
    buf[0] = 'P'; buf[1] = 'N'; buf[2] = 1;
    buf[3] = (uint8_t)g->board;
    memcpy(buf + 4, &g->solved_mask, 4);
    for (int p = 0; p < PICCO_PENT_PIECES; p++) {
        buf[8 + p * 4 + 0] = (uint8_t)g->used[p];
        buf[8 + p * 4 + 1] = (uint8_t)g->pori[p];
        buf[8 + p * 4 + 2] = (uint8_t)g->prow[p];
        buf[8 + p * 4 + 3] = (uint8_t)g->pcol[p];
    }
    uint32_t h = picco_pent_fnv(buf, len - 4);
    memcpy(buf + len - 4, &h, 4);
    return len;
}

static int picco_pent_unpack(picco_pent_t *g, const uint8_t *buf, int len)
{
    int want = 4 + 4 + PICCO_PENT_PIECES * 4 + 4;
    if (len != want) return 0;
    if (buf[0] != 'P' || buf[1] != 'N' || buf[2] != 1) return 0;
    if (buf[3] >= PICCO_PENT_BOARDS) return 0;
    uint32_t h;
    memcpy(&h, buf + len - 4, 4);
    if (h != picco_pent_fnv(buf, len - 4)) return 0;
    picco_pent_t t;
    memset(&t, 0, sizeof(t));
    memcpy(&t.solved_mask, buf + 4, 4);
    if (t.solved_mask & ~((1u << PICCO_PENT_BOARDS) - 1)) return 0;
    picco_pent_setup(&t, buf[3]);
    for (int p = 0; p < PICCO_PENT_PIECES; p++) {
        int used = buf[8 + p * 4 + 0];
        int ori = (int8_t)buf[8 + p * 4 + 1];
        int r = (int8_t)buf[8 + p * 4 + 2];
        int c = (int8_t)buf[8 + p * 4 + 3];
        if (used > 1) return 0;
        if (used && !picco_pent_place(&t, p, ori, r, c)) return 0;
    }
    *g = t;
    return 1;
}

#endif /* PICCO_PENT_H */
