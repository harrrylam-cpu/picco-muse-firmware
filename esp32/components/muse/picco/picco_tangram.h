/* Tangram (Harry's pick): 7 tans, silhouette puzzles, landscape.
 *
 * Exact grid model: pieces are polygons with integer vertices on a
 * 12x10 board (unit = small-triangle leg x sqrt(2) scale, so the
 * classic set is exact: large triangles hyp 4, medium legs 2,
 * small hyp 2, square diagonal 2, parallelogram 2 x 1). Rotations
 * are 90-degree steps plus flip (8 orientations); every vertex
 * stays on the integer lattice, so coverage is exact.
 *
 * Coverage atoms: each unit square is split by its diagonals into
 * 4 right triangles (area 1/4). Every tan in every orientation is
 * a union of atoms (large 16, medium/square/slant 8, small 4;
 * total 64 = the silhouette area). A puzzle is solved when all
 * pieces are placed, none overlap, and every covered atom lies in
 * the silhouette -- area equality then guarantees full coverage.
 * Pieces may be staged anywhere on the board outside the
 * silhouette; only overlap / off-board placements are refused.
 *
 * Each puzzle stores one verified solution (orient + anchor per
 * piece, board coordinates); the silhouette is derived from it.
 * Identical twins (the two large, the two small) are
 * interchangeable for hint purposes.
 */
#ifndef PICCO_TANGRAM_H
#define PICCO_TANGRAM_H

#include <stdint.h>
#include <string.h>

#define PICCO_TG_PIECES 7
#define PICCO_TG_PUZZLES 24
#define PICCO_TG_W 12
#define PICCO_TG_H 10
#define PICCO_TG_ATOMS 64
#define PICCO_TG_SAVE_MAX 48

typedef struct {
    int puzzle;
    uint32_t solved_mask;
    uint8_t placed[PICCO_TG_PIECES];
    uint8_t orient[PICCO_TG_PIECES];
    int8_t px[PICCO_TG_PIECES];
    int8_t py[PICCO_TG_PIECES];
} picco_tg_t;

/* Base polygons (integer vertices, y down), normalized to min 0. */
static const int8_t PICCO_TG_POLY[PICCO_TG_PIECES][4][2] = {
    {{0,0},{4,0},{2,2},{0,0}},   /* large */
    {{0,0},{4,0},{2,2},{0,0}},   /* large */
    {{0,0},{2,0},{2,2},{0,0}},   /* medium */
    {{0,0},{2,0},{1,1},{0,0}},   /* small */
    {{0,0},{2,0},{1,1},{0,0}},   /* small */
    {{1,0},{2,1},{1,2},{0,1}},   /* square */
    {{0,0},{2,0},{3,1},{1,1}},   /* parallelogram */
};
static const int8_t PICCO_TG_NVERT[PICCO_TG_PIECES] = {3,3,3,3,3,4,4};
static const char *const PICCO_TG_PIECE_NAMES[PICCO_TG_PIECES] = {
    "BIG", "BIG", "MED", "SMALL", "SMALL", "SQUARE", "SLANT"
};

typedef struct {
    const char *name;
    int8_t sol[PICCO_TG_PIECES][3];   /* orient, x, y per piece */
} picco_tg_puzzle_t;

static const picco_tg_puzzle_t PICCO_TG_PUZZLE_LIST[PICCO_TG_PUZZLES] = {
    {"SQUARE", {{3,4,3}, {2,4,5}, {0,6,3}, {0,4,3}, {1,6,4}, {0,5,3}, {5,7,4}}},
    {"MOUNTAIN", {{2,2,5}, {2,6,5}, {2,6,3}, {0,6,5}, {1,4,4}, {0,5,5}, {1,5,3}}},
    {"RAMP", {{2,5,5}, {3,3,3}, {0,3,3}, {2,3,6}, {3,6,4}, {0,4,5}, {5,5,3}}},
    {"SLIDE", {{1,7,3}, {2,5,5}, {3,7,3}, {2,3,6}, {1,5,4}, {0,4,5}, {1,6,3}}},
    {"FLAG", {{0,6,3}, {2,2,5}, {2,6,3}, {0,6,5}, {1,4,4}, {0,5,5}, {1,5,3}}},
    {"SWAN", {{1,6,4}, {3,6,2}, {0,4,4}, {2,5,6}, {2,3,4}, {0,4,5}, {0,6,2}}},
    {"ELEPHANT", {{0,3,3}, {2,5,3}, {3,4,5}, {3,3,3}, {2,3,4}, {0,4,6}, {4,5,2}}},
    {"SAIL", {{3,3,1}, {1,5,4}, {1,3,3}, {3,5,2}, {3,5,4}, {0,5,3}, {1,7,4}}},
    {"LIGHTHOUSE", {{3,4,2}, {1,4,4}, {2,6,6}, {3,3,5}, {1,4,1}, {0,3,6}, {5,3,3}}},
    {"ROCKET", {{1,6,1}, {1,4,1}, {3,6,1}, {3,6,5}, {3,4,3}, {0,6,6}, {5,6,3}}},
    {"CROWN", {{0,3,5}, {2,3,3}, {1,7,5}, {2,3,6}, {1,6,3}, {0,6,5}, {5,7,3}}},
    {"BOAT", {{2,5,5}, {3,3,3}, {0,6,4}, {0,4,4}, {2,4,3}, {0,5,4}, {0,5,3}}},
    {"BIRD", {{2,3,4}, {0,4,6}, {2,5,2}, {1,6,4}, {0,5,4}, {0,7,6}, {4,2,4}}},
    {"GOOSE", {{2,4,4}, {3,4,2}, {0,2,4}, {0,7,6}, {2,5,7}, {0,6,6}, {4,4,6}}},
    {"FISH", {{2,3,4}, {0,6,5}, {2,6,2}, {0,5,4}, {2,6,4}, {0,2,4}, {0,5,6}}},
    {"CAT", {{2,4,5}, {1,4,1}, {2,4,3}, {0,3,7}, {0,4,5}, {0,3,5}, {5,7,4}}},
    {"TREE", {{0,4,2}, {3,4,2}, {1,4,6}, {1,3,1}, {0,5,5}, {0,4,5}, {4,5,4}}},
    {"DOG", {{3,6,2}, {1,4,2}, {3,5,1}, {3,5,6}, {3,4,4}, {0,6,1}, {1,4,5}}},
    {"RABBIT", {{1,2,1}, {2,5,6}, {3,3,6}, {2,3,5}, {2,4,6}, {0,2,4}, {4,3,7}}},
    {"UMBRELLA", {{2,2,1}, {3,4,4}, {0,4,4}, {0,5,2}, {0,7,2}, {0,6,2}, {0,3,3}}},
    {"PLANE", {{1,5,4}, {1,6,1}, {3,3,4}, {3,7,4}, {2,5,3}, {0,7,5}, {4,4,4}}},
    {"TURTLE", {{3,5,3}, {1,3,3}, {0,2,2}, {3,3,5}, {1,5,6}, {0,2,3}, {0,6,4}}},
    {"WHALE", {{0,2,4}, {0,3,2}, {1,5,2}, {2,3,3}, {3,3,5}, {0,8,3}, {0,6,4}}},
    {"FOX", {{3,5,3}, {1,6,2}, {1,4,6}, {1,4,3}, {0,5,3}, {0,3,4}, {5,8,2}}},
};

static inline const char *picco_tg_puzzle_name(int puzzle)
{
    if (puzzle < 0 || puzzle >= PICCO_TG_PUZZLES) return "?";
    return PICCO_TG_PUZZLE_LIST[puzzle].name;
}

/* Oriented polygon vertices (normalized, min corner at 0,0).
 * orient: bits 0-1 = 90-degree rotations, bit 2 = flip. */
static inline int picco_tg_piece_poly(int piece, int orient,
                                      int8_t verts[4][2])
{
    if (piece < 0 || piece >= PICCO_TG_PIECES) return 0;
    int n = PICCO_TG_NVERT[piece];
    int xs[4], ys[4];
    for (int i = 0; i < n; i++) {
        int x = PICCO_TG_POLY[piece][i][0];
        int y = PICCO_TG_POLY[piece][i][1];
        if (orient & 4) x = -x;
        for (int r = 0; r < (orient & 3); r++) {
            int t = x; x = -y; y = t;
        }
        xs[i] = x; ys[i] = y;
    }
    int mx = xs[0], my = ys[0];
    for (int i = 1; i < n; i++) {
        if (xs[i] < mx) mx = xs[i];
        if (ys[i] < my) my = ys[i];
    }
    for (int i = 0; i < n; i++) {
        verts[i][0] = (int8_t)(xs[i] - mx);
        verts[i][1] = (int8_t)(ys[i] - my);
    }
    return n;
}

static inline int picco_tg_piece_atoms(int piece)
{
    static const int8_t atoms[PICCO_TG_PIECES] = {16,16,8,4,4,8,8};
    if (piece < 0 || piece >= PICCO_TG_PIECES) return 0;
    return atoms[piece];
}

/* Atom offsets (cell i, cell j, dir 0=top 1=right 2=bottom 3=left)
 * covered by the piece at anchor (0,0). Returns atom count. */
static inline int picco_tg_piece_atom_offsets(int piece, int orient,
                                              int8_t atoms[16][3])
{
    int8_t verts[4][2];
    int n = picco_tg_piece_poly(piece, orient, verts);
    if (!n) return 0;
    int w = 0, h = 0;
    for (int i = 0; i < n; i++) {
        if (verts[i][0] > w) w = verts[i][0];
        if (verts[i][1] > h) h = verts[i][1];
    }
    /* Atom centroids scaled by 6, per dir. */
    static const int8_t CEN[4][2] = {{3,1},{5,3},{3,5},{1,3}};
    int count = 0;
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            for (int d = 0; d < 4; d++) {
                int px = 6 * i + CEN[d][0];
                int py = 6 * j + CEN[d][1];
                int sign = 0, inside = 1;
                for (int k = 0; k < n; k++) {
                    int x1 = verts[k][0], y1 = verts[k][1];
                    int x2 = verts[(k + 1) % n][0];
                    int y2 = verts[(k + 1) % n][1];
                    int cr = (x2 - x1) * (py - 6 * y1) -
                             (y2 - y1) * (px - 6 * x1);
                    if (cr > 0) {
                        if (sign < 0) { inside = 0; break; }
                        sign = 1;
                    } else if (cr < 0) {
                        if (sign > 0) { inside = 0; break; }
                        sign = -1;
                    }
                }
                if (inside && count < 16) {
                    atoms[count][0] = (int8_t)i;
                    atoms[count][1] = (int8_t)j;
                    atoms[count][2] = (int8_t)d;
                    count++;
                }
            }
        }
    }
    return count;
}

static inline void picco_tg_init(picco_tg_t *g, int puzzle)
{
    memset(g, 0, sizeof(*g));
    if (puzzle < 0) puzzle = 0;
    if (puzzle >= PICCO_TG_PUZZLES) puzzle = PICCO_TG_PUZZLES - 1;
    g->puzzle = puzzle;
}

static inline void picco_tg_solution(const picco_tg_t *g, int piece,
                                     int *orient, int *x, int *y)
{
    const int8_t *s = PICCO_TG_PUZZLE_LIST[g->puzzle].sol[piece];
    *orient = s[0]; *x = s[1]; *y = s[2];
}

/* Silhouette atom set as a board bitmap [H][W] of dir bitmasks. */
static inline void picco_tg_silhouette_map(
    const picco_tg_t *g, uint8_t map[PICCO_TG_H][PICCO_TG_W])
{
    memset(map, 0, PICCO_TG_H * PICCO_TG_W);
    for (int p = 0; p < PICCO_TG_PIECES; p++) {
        int o, x, y;
        picco_tg_solution(g, p, &o, &x, &y);
        int8_t atoms[16][3];
        int n = picco_tg_piece_atom_offsets(p, o, atoms);
        for (int i = 0; i < n; i++) {
            int cx = x + atoms[i][0], cy = y + atoms[i][1];
            if (cx >= 0 && cx < PICCO_TG_W && cy >= 0 && cy < PICCO_TG_H)
                map[cy][cx] |= (uint8_t)(1u << atoms[i][2]);
        }
    }
}

static inline int picco_tg_silhouette_atoms(const picco_tg_t *g)
{
    uint8_t map[PICCO_TG_H][PICCO_TG_W];
    picco_tg_silhouette_map(g, map);
    int total = 0;
    for (int j = 0; j < PICCO_TG_H; j++)
        for (int i = 0; i < PICCO_TG_W; i++)
            for (int d = 0; d < 4; d++)
                if (map[j][i] & (1u << d)) total++;
    return total;
}

/* Placed atoms that lie inside the silhouette (progress meter). */
static inline int picco_tg_covered(const picco_tg_t *g)
{
    uint8_t map[PICCO_TG_H][PICCO_TG_W];
    picco_tg_silhouette_map(g, map);
    int total = 0;
    for (int p = 0; p < PICCO_TG_PIECES; p++) {
        if (!g->placed[p]) continue;
        int8_t atoms[16][3];
        int n = picco_tg_piece_atom_offsets(p, g->orient[p], atoms);
        for (int i = 0; i < n; i++) {
            int cx = g->px[p] + atoms[i][0];
            int cy = g->py[p] + atoms[i][1];
            if (cx >= 0 && cx < PICCO_TG_W && cy >= 0 &&
                cy < PICCO_TG_H && (map[cy][cx] & (1u << atoms[i][2])))
                total++;
        }
    }
    return total;
}

static inline int picco_tg_solved(const picco_tg_t *g)
{
    for (int p = 0; p < PICCO_TG_PIECES; p++)
        if (!g->placed[p]) return 0;
    return picco_tg_covered(g) == PICCO_TG_ATOMS;
}

static inline int picco_tg_can_place(const picco_tg_t *g, int piece,
                                     int orient, int x, int y)
{
    if (piece < 0 || piece >= PICCO_TG_PIECES) return 0;
    if (orient < 0 || orient > 7) return 0;
    if (g->placed[piece]) return 0;
    int8_t verts[4][2];
    int n = picco_tg_piece_poly(piece, orient, verts);
    for (int i = 0; i < n; i++) {
        int vx = x + verts[i][0], vy = y + verts[i][1];
        if (vx < 0 || vx > PICCO_TG_W || vy < 0 || vy > PICCO_TG_H)
            return 0;
    }
    int8_t atoms[16][3];
    int na = picco_tg_piece_atom_offsets(piece, orient, atoms);
    for (int q = 0; q < PICCO_TG_PIECES; q++) {
        if (q == piece || !g->placed[q]) continue;
        int8_t qa[16][3];
        int nq = picco_tg_piece_atom_offsets(q, g->orient[q], qa);
        for (int i = 0; i < na; i++)
            for (int k = 0; k < nq; k++)
                if (x + atoms[i][0] == g->px[q] + qa[k][0] &&
                    y + atoms[i][1] == g->py[q] + qa[k][1] &&
                    atoms[i][2] == qa[k][2])
                    return 0;
    }
    return 1;
}

static inline int picco_tg_place(picco_tg_t *g, int piece,
                                 int orient, int x, int y)
{
    if (!picco_tg_can_place(g, piece, orient, x, y)) return 0;
    g->placed[piece] = 1;
    g->orient[piece] = (uint8_t)orient;
    g->px[piece] = (int8_t)x;
    g->py[piece] = (int8_t)y;
    if (picco_tg_solved(g))
        g->solved_mask |= (1u << g->puzzle);
    return 1;
}

static inline void picco_tg_lift(picco_tg_t *g, int piece)
{
    if (piece >= 0 && piece < PICCO_TG_PIECES)
        g->placed[piece] = 0;
}

static inline void picco_tg_clear(picco_tg_t *g)
{
    memset(g->placed, 0, sizeof(g->placed));
}

/* Twin groups: pieces with identical shape. */
static inline int picco_tg_twin(int piece)
{
    if (piece == 0) return 1;
    if (piece == 1) return 0;
    if (piece == 3) return 4;
    if (piece == 4) return 3;
    return -1;
}

/* Hint: first piece not sitting in a solution slot (twins matched
 * to either slot), with the slot it should fill. 0 if solved. */
static inline int picco_tg_hint(const picco_tg_t *g, int *piece,
                                int *orient, int *x, int *y)
{
    if (picco_tg_solved(g)) return 0;
    int slot_taken[PICCO_TG_PIECES] = {0};
    int piece_done[PICCO_TG_PIECES] = {0};
    for (int p = 0; p < PICCO_TG_PIECES; p++) {
        if (!g->placed[p]) continue;
        int slots[2] = {p, picco_tg_twin(p)};
        for (int s = 0; s < 2; s++) {
            int slot = slots[s];
            if (slot < 0 || slot_taken[slot]) continue;
            int o, sx, sy;
            picco_tg_solution(g, slot, &o, &sx, &sy);
            /* Same shape in same spot: orient may differ for the
             * square (all orientations identical). */
            int8_t a1[16][3], a2[16][3];
            int n1 = picco_tg_piece_atom_offsets(p, g->orient[p], a1);
            int n2 = picco_tg_piece_atom_offsets(slot, o, a2);
            if (n1 != n2) continue;
            int same = 1;
            for (int i = 0; i < n1 && same; i++) {
                int found = 0;
                for (int k = 0; k < n2; k++)
                    if (g->px[p] + a1[i][0] == sx + a2[k][0] &&
                        g->py[p] + a1[i][1] == sy + a2[k][1] &&
                        a1[i][2] == a2[k][2])
                        found = 1;
                if (!found) same = 0;
            }
            if (same) {
                slot_taken[slot] = 1;
                piece_done[p] = 1;
                break;
            }
        }
    }
    for (int p = 0; p < PICCO_TG_PIECES; p++) {
        if (piece_done[p]) continue;
        int slots[2] = {p, picco_tg_twin(p)};
        for (int s = 0; s < 2; s++) {
            int slot = slots[s];
            if (slot < 0 || slot_taken[slot]) continue;
            *piece = p;
            picco_tg_solution(g, slot, orient, x, y);
            return 1;
        }
    }
    return 0;
}

static inline uint32_t picco_tg_checksum(const uint8_t *buf, int len)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < len; i++) {
        h ^= buf[i];
        h *= 16777619u;
    }
    return h;
}

#define PICCO_TG_SAVE_LEN 40

static inline int picco_tg_pack(const picco_tg_t *g, uint8_t *buf,
                                int cap)
{
    if (cap < PICCO_TG_SAVE_LEN) return 0;
    buf[0] = 'T'; buf[1] = 'G'; buf[2] = 1;
    buf[3] = (uint8_t)g->puzzle;
    for (int i = 0; i < 4; i++)
        buf[4 + i] = (uint8_t)(g->solved_mask >> (8 * i));
    for (int p = 0; p < PICCO_TG_PIECES; p++) {
        buf[8 + p * 4 + 0] = g->placed[p];
        buf[8 + p * 4 + 1] = g->orient[p];
        buf[8 + p * 4 + 2] = (uint8_t)g->px[p];
        buf[8 + p * 4 + 3] = (uint8_t)g->py[p];
    }
    uint32_t h = picco_tg_checksum(buf, 36);
    for (int i = 0; i < 4; i++)
        buf[36 + i] = (uint8_t)(h >> (8 * i));
    return PICCO_TG_SAVE_LEN;
}

static inline int picco_tg_unpack(picco_tg_t *g, const uint8_t *buf,
                                  int len)
{
    if (len != PICCO_TG_SAVE_LEN) return 0;
    if (buf[0] != 'T' || buf[1] != 'G' || buf[2] != 1) return 0;
    uint32_t h = 0;
    for (int i = 0; i < 4; i++)
        h |= (uint32_t)buf[36 + i] << (8 * i);
    if (h != picco_tg_checksum(buf, 36)) return 0;
    if (buf[3] >= PICCO_TG_PUZZLES) return 0;
    uint32_t mask = 0;
    for (int i = 0; i < 4; i++)
        mask |= (uint32_t)buf[4 + i] << (8 * i);
    if (mask & ~((1u << PICCO_TG_PUZZLES) - 1u)) return 0;
    picco_tg_t tmp;
    picco_tg_init(&tmp, buf[3]);
    tmp.solved_mask = mask;
    for (int p = 0; p < PICCO_TG_PIECES; p++) {
        int placed = buf[8 + p * 4 + 0];
        int orient = buf[8 + p * 4 + 1];
        int x = (int8_t)buf[8 + p * 4 + 2];
        int y = (int8_t)buf[8 + p * 4 + 3];
        if (placed > 1 || orient > 7) return 0;
        if (placed && !picco_tg_place(&tmp, p, orient, x, y))
            return 0;   /* off-board or overlapping forgery */
        if (!placed) {
            tmp.orient[p] = (uint8_t)orient;
            tmp.px[p] = (int8_t)x;
            tmp.py[p] = (int8_t)y;
        }
    }
    tmp.solved_mask = mask;   /* place() may have added current */
    *g = tmp;
    return 1;
}

#endif /* PICCO_TANGRAM_H */
