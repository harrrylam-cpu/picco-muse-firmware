/* Block Puzzle (1010-style) pure logic: 10x10 board, tray of 3
 * polyomino pieces, place to fill rows/columns which clear.
 * Combo streak pays more for consecutive clearing placements.
 * Game over when no tray piece fits anywhere. Header-only,
 * host-tested. Board cells hold a shade 1..6 (rendering only). */
#ifndef PICCO_BLOCK_H
#define PICCO_BLOCK_H

#include <stdint.h>
#include <string.h>

#define PICCO_BLK_N 10
#define PICCO_BLK_SAVE_MAX 160

/* Piece shapes, rows separated by '/', '#' = filled. */
static const char *const PICCO_BLK_SHAPES[] = {
    "#",                                            /* monomino */
    "##", "#/#",                                    /* dominoes */
    "###", "#/#/#",                                 /* tromino lines */
    "##/#.", "##/.#", "#./##", ".#/##",             /* corner 3 */
    "####", "#/#/#/#",                              /* tetromino lines */
    "##/##",                                        /* square 2 */
    "###/.#.", ".#./###", "#./##/#.", ".#/##/.#",   /* T */
    "#./#./##", "###/#..", "##/.#/.#", "..#/###",   /* L */
    ".#/.#/##", "#../###", "##/#./#.", "###/..#",   /* J */
    ".##/##.", "##./.##", "#./##/.#", ".#/##/#.",   /* S/Z */
    "#../#../###", "###/#../#..",                   /* big corner */
    "###/..#/..#", "..#/..#/###",
    "#####", "#/#/#/#/#",                           /* line 5 */
    "##/##/#.", "###/##.", ".##/.##/##", ".##/###",  /* P pentomino */
    "###/###/###",                                  /* square 3 */
};
#define PICCO_BLK_PIECES \
    ((int)(sizeof(PICCO_BLK_SHAPES) / sizeof(PICCO_BLK_SHAPES[0])))

typedef struct {
    uint8_t board[PICCO_BLK_N * PICCO_BLK_N];  /* 0 empty, 1..6 shade */
    int8_t tray[3];                            /* piece id, -1 used */
    uint8_t over;
    uint8_t streak;       /* consecutive clearing placements */
    uint8_t last_lines;   /* lines cleared by last placement */
    uint32_t score;
    uint32_t best;
    uint32_t placed;
    uint32_t lines;
    uint16_t played;
    uint32_t rng;
} picco_blk_t;

static uint32_t picco_blk_rand(picco_blk_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

static int picco_blk_piece_at(int piece, int r, int c)
{
    if (piece < 0 || piece >= PICCO_BLK_PIECES || r < 0 || c < 0)
        return 0;
    const char *s = PICCO_BLK_SHAPES[piece];
    int row = 0, col = 0;
    for (; *s; s++) {
        if (*s == '/') { row++; col = 0; continue; }
        if (row == r && col == c) return *s == '#';
        col++;
    }
    return 0;
}

static int picco_blk_piece_w(int piece)
{
    if (piece < 0 || piece >= PICCO_BLK_PIECES) return 0;
    const char *s = PICCO_BLK_SHAPES[piece];
    int w = 0, col = 0;
    for (; *s; s++) {
        if (*s == '/') { if (col > w) w = col; col = 0; continue; }
        col++;
    }
    return col > w ? col : w;
}

static int picco_blk_piece_h(int piece)
{
    if (piece < 0 || piece >= PICCO_BLK_PIECES) return 0;
    const char *s = PICCO_BLK_SHAPES[piece];
    int h = 1;
    for (; *s; s++)
        if (*s == '/') h++;
    return h;
}

static int picco_blk_piece_cells(int piece)
{
    if (piece < 0 || piece >= PICCO_BLK_PIECES) return 0;
    const char *s = PICCO_BLK_SHAPES[piece];
    int n = 0;
    for (; *s; s++)
        if (*s == '#') n++;
    return n;
}

static int picco_blk_deal_one(picco_blk_t *g)
{
    /* Smaller pieces come up more often; the 3x3 is rare. */
    int total = 0;
    for (int i = 0; i < PICCO_BLK_PIECES; i++) {
        int n = picco_blk_piece_cells(i);
        total += n <= 2 ? 6 : n == 3 ? 5 : n == 4 ? 4 : n == 5 ? 2 : 1;
    }
    int roll = (int)(picco_blk_rand(g) % (uint32_t)total);
    for (int i = 0; i < PICCO_BLK_PIECES; i++) {
        int n = picco_blk_piece_cells(i);
        roll -= n <= 2 ? 6 : n == 3 ? 5 : n == 4 ? 4 : n == 5 ? 2 : 1;
        if (roll < 0) return i;
    }
    return 0;
}

static void picco_blk_deal_tray(picco_blk_t *g)
{
    for (int i = 0; i < 3; i++)
        g->tray[i] = (int8_t)picco_blk_deal_one(g);
}

static int picco_blk_can_place(const picco_blk_t *g, int slot,
                               int r, int c)
{
    if (slot < 0 || slot > 2 || g->over) return 0;
    int piece = g->tray[slot];
    if (piece < 0) return 0;
    int w = picco_blk_piece_w(piece), h = picco_blk_piece_h(piece);
    if (r < 0 || c < 0 || r + h > PICCO_BLK_N || c + w > PICCO_BLK_N)
        return 0;
    for (int dr = 0; dr < h; dr++)
        for (int dc = 0; dc < w; dc++)
            if (picco_blk_piece_at(piece, dr, dc) &&
                g->board[(r + dr) * PICCO_BLK_N + c + dc])
                return 0;
    return 1;
}

static int picco_blk_fits_anywhere(const picco_blk_t *g, int slot)
{
    if (slot < 0 || slot > 2 || g->tray[slot] < 0) return 0;
    for (int r = 0; r < PICCO_BLK_N; r++)
        for (int c = 0; c < PICCO_BLK_N; c++)
            if (picco_blk_can_place(g, slot, r, c)) return 1;
    return 0;
}

static int picco_blk_check_over(picco_blk_t *g)
{
    for (int i = 0; i < 3; i++)
        if (picco_blk_fits_anywhere(g, i)) return 0;
    g->over = 1;
    if (g->score > g->best) g->best = g->score;
    return 1;
}

/* Lines a placement would clear (simulated, board untouched). */
static int picco_blk_lines_at(const picco_blk_t *g, int slot,
                              int r, int c)
{
    if (!picco_blk_can_place(g, slot, r, c)) return -1;
    uint8_t b[PICCO_BLK_N * PICCO_BLK_N];
    memcpy(b, g->board, sizeof(b));
    int piece = g->tray[slot];
    for (int dr = 0; dr < picco_blk_piece_h(piece); dr++)
        for (int dc = 0; dc < picco_blk_piece_w(piece); dc++)
            if (picco_blk_piece_at(piece, dr, dc))
                b[(r + dr) * PICCO_BLK_N + c + dc] = 1;
    int lines = 0;
    for (int i = 0; i < PICCO_BLK_N; i++) {
        int row_full = 1, col_full = 1;
        for (int j = 0; j < PICCO_BLK_N; j++) {
            if (!b[i * PICCO_BLK_N + j]) row_full = 0;
            if (!b[j * PICCO_BLK_N + i]) col_full = 0;
        }
        lines += row_full + col_full;
    }
    return lines;
}

/* Place tray[slot] with its top-left at (r,c). Returns points
 * gained (cells + clear bonus), 0 if refused. Refills the tray
 * after the third piece and re-checks game over. */
static int picco_blk_place(picco_blk_t *g, int slot, int r, int c)
{
    if (!picco_blk_can_place(g, slot, r, c)) return 0;
    int piece = g->tray[slot];
    int cells = picco_blk_piece_cells(piece);
    uint8_t shade = (uint8_t)(1 + piece % 6);
    for (int dr = 0; dr < picco_blk_piece_h(piece); dr++)
        for (int dc = 0; dc < picco_blk_piece_w(piece); dc++)
            if (picco_blk_piece_at(piece, dr, dc))
                g->board[(r + dr) * PICCO_BLK_N + c + dc] = shade;
    g->tray[slot] = -1;
    g->placed++;

    int full_row[PICCO_BLK_N], full_col[PICCO_BLK_N], lines = 0;
    for (int i = 0; i < PICCO_BLK_N; i++) {
        full_row[i] = full_col[i] = 1;
        for (int j = 0; j < PICCO_BLK_N; j++) {
            if (!g->board[i * PICCO_BLK_N + j]) full_row[i] = 0;
            if (!g->board[j * PICCO_BLK_N + i]) full_col[i] = 0;
        }
        lines += full_row[i] + full_col[i];
    }
    for (int i = 0; i < PICCO_BLK_N; i++)
        for (int j = 0; j < PICCO_BLK_N; j++)
            if (full_row[i] || full_col[j])
                g->board[i * PICCO_BLK_N + j] = 0;

    int pts = cells;
    if (lines > 0) {
        g->streak++;
        pts += 10 * lines * lines * g->streak;
        g->lines += (uint32_t)lines;
    } else {
        g->streak = 0;
    }
    g->last_lines = (uint8_t)lines;
    g->score += (uint32_t)pts;
    if (g->score > g->best) g->best = g->score;

    if (g->tray[0] < 0 && g->tray[1] < 0 && g->tray[2] < 0)
        picco_blk_deal_tray(g);
    picco_blk_check_over(g);
    return pts;
}

/* Dash's suggestion: prefer a clear, then a bigger piece, then
 * the spot hugging the most filled cells / walls. */
static int picco_blk_hint(const picco_blk_t *g, int *slot_out,
                          int *r_out, int *c_out)
{
    int best = -1, bs = -1, br = 0, bc = 0;
    for (int slot = 0; slot < 3; slot++) {
        int piece = g->tray[slot];
        if (piece < 0) continue;
        for (int r = 0; r < PICCO_BLK_N; r++)
            for (int c = 0; c < PICCO_BLK_N; c++) {
                int lines = picco_blk_lines_at(g, slot, r, c);
                if (lines < 0) continue;
                int hug = 0;
                for (int dr = 0; dr < picco_blk_piece_h(piece); dr++)
                    for (int dc = 0; dc < picco_blk_piece_w(piece); dc++) {
                        if (!picco_blk_piece_at(piece, dr, dc)) continue;
                        int rr = r + dr, cc = c + dc;
                        static const int D[4][2] = {
                            {-1, 0}, {1, 0}, {0, -1}, {0, 1}};
                        for (int d = 0; d < 4; d++) {
                            int nr = rr + D[d][0], nc = cc + D[d][1];
                            if (nr < 0 || nc < 0 || nr >= PICCO_BLK_N ||
                                nc >= PICCO_BLK_N ||
                                g->board[nr * PICCO_BLK_N + nc])
                                hug++;
                        }
                    }
                int v = lines * 1000 +
                        picco_blk_piece_cells(piece) * 10 + hug;
                if (v > best) { best = v; bs = slot; br = r; bc = c; }
            }
    }
    if (bs < 0) return 0;
    *slot_out = bs;
    *r_out = br;
    *c_out = bc;
    return 1;
}

static void picco_blk_new(picco_blk_t *g, uint32_t seed)
{
    uint32_t best = g->best > g->score ? g->best : g->score;
    uint16_t played = (uint16_t)(g->played + 1);
    memset(g, 0, sizeof(*g));
    g->best = best;
    g->played = played;
    g->rng = seed ? seed : 0x9E3779B9u;
    picco_blk_deal_tray(g);
}

static void picco_blk_init(picco_blk_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x9E3779B9u;
    g->played = 1;
    picco_blk_deal_tray(g);
}

/* Save format: 'B','K',ver, board[100], tray[3] (+1), over,
 * streak, last_lines, score/best/placed/lines/rng u32le,
 * played u16le, FNV-1a checksum u32le. */
static void picco_blk_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t picco_blk_get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t picco_blk_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

#define PICCO_BLK_SAVE_LEN (3 + 100 + 3 + 3 + 5 * 4 + 2 + 4)

static int picco_blk_pack(const picco_blk_t *g, uint8_t *buf, int cap)
{
    if (cap < PICCO_BLK_SAVE_LEN) return 0;
    uint8_t *p = buf;
    *p++ = 'B'; *p++ = 'K'; *p++ = 1;
    memcpy(p, g->board, 100); p += 100;
    for (int i = 0; i < 3; i++) *p++ = (uint8_t)(g->tray[i] + 1);
    *p++ = g->over;
    *p++ = g->streak;
    *p++ = g->last_lines;
    picco_blk_put32(p, g->score); p += 4;
    picco_blk_put32(p, g->best); p += 4;
    picco_blk_put32(p, g->placed); p += 4;
    picco_blk_put32(p, g->lines); p += 4;
    picco_blk_put32(p, g->rng); p += 4;
    *p++ = (uint8_t)g->played;
    *p++ = (uint8_t)(g->played >> 8);
    picco_blk_put32(p, picco_blk_fnv(buf, (int)(p - buf)));
    p += 4;
    return (int)(p - buf);
}

static int picco_blk_unpack(picco_blk_t *g, const uint8_t *buf, int len)
{
    if (len != PICCO_BLK_SAVE_LEN) return 0;
    if (buf[0] != 'B' || buf[1] != 'K' || buf[2] != 1) return 0;
    if (picco_blk_get32(buf + len - 4) !=
        picco_blk_fnv(buf, len - 4))
        return 0;
    picco_blk_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = buf + 3;
    memcpy(t.board, p, 100); p += 100;
    for (int i = 0; i < 100; i++)
        if (t.board[i] > 6) return 0;
    for (int i = 0; i < 3; i++) {
        int v = *p++ - 1;
        if (v < -1 || v >= PICCO_BLK_PIECES) return 0;
        t.tray[i] = (int8_t)v;
    }
    t.over = *p++;
    t.streak = *p++;
    t.last_lines = *p++;
    if (t.over > 1 || t.last_lines > 20) return 0;
    t.score = picco_blk_get32(p); p += 4;
    t.best = picco_blk_get32(p); p += 4;
    t.placed = picco_blk_get32(p); p += 4;
    t.lines = picco_blk_get32(p); p += 4;
    t.rng = picco_blk_get32(p); p += 4;
    t.played = (uint16_t)(p[0] | (p[1] << 8));
    /* Over must agree with the board: a forged save is rejected. */
    int any_fits = 0;
    for (int i = 0; i < 3; i++)
        if (picco_blk_fits_anywhere(&t, i)) any_fits = 1;
    if (t.over && any_fits) return 0;
    if (!t.over && !any_fits) return 0;
    *g = t;
    return 1;
}

#endif /* PICCO_BLOCK_H */
