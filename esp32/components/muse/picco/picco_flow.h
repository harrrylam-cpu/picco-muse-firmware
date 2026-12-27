/* Flow Lines pure logic: connect each pair of patterned dots
 * with a path, fill the whole board, paths never cross.
 * Grids 5x5..9x9, 20 levels with stored verified solutions
 * (generated as segmented Hamiltonian paths; the host test
 * draws every solution and wins). Tap an endpoint to start,
 * tap/drag adjacent cells to extend, tap your own path to
 * backtrack, drawing through another path cuts it back
 * (endpoints refuse). Header-only, host-tested. */
#ifndef PICCO_FLOW_LOGIC_H
#define PICCO_FLOW_LOGIC_H

#include <stdint.h>
#include <string.h>

#define PICCO_FLOW_MAX_N 9
#define PICCO_FLOW_MAX_CELLS 81
#define PICCO_FLOW_MAX_PAIRS 10
#define PICCO_FLOW_LEVELS 20
#define PICCO_FLOW_UNDO_DEPTH 8  /* margin trim 24->8 (boss 2026-12-25):
    undo snapshots were 19.4K of the 20,768B struct; 8 strokes of
    undo is plenty, extras bear cuts before basics */
#define PICCO_FLOW_SAVE_MAX 900

typedef struct {
    uint8_t n;                 /* grid size */
    uint8_t pairs;
    uint8_t level;             /* 0..19 */
    uint8_t active;            /* colour being drawn, 0 none */
    uint8_t won;
    uint16_t moves;            /* strokes started */
    uint32_t solved_mask;      /* per-level solved bits */
    uint8_t best[PICCO_FLOW_LEVELS];   /* best moves, 0 unset */
    uint8_t grid[PICCO_FLOW_MAX_CELLS];     /* colour per cell */
    uint8_t endpoint[PICCO_FLOW_MAX_CELLS]; /* colour or 0 */
    uint8_t path[PICCO_FLOW_MAX_PAIRS][PICCO_FLOW_MAX_CELLS];
    uint8_t path_len[PICCO_FLOW_MAX_PAIRS];
    /* Undo snapshots (not saved): full path state per stroke. */
    uint8_t undo_path[PICCO_FLOW_UNDO_DEPTH][PICCO_FLOW_MAX_PAIRS]
                     [PICCO_FLOW_MAX_CELLS];
    uint8_t undo_len[PICCO_FLOW_UNDO_DEPTH][PICCO_FLOW_MAX_PAIRS];
    uint8_t undo_active[PICCO_FLOW_UNDO_DEPTH];
    uint16_t undo_moves[PICCO_FLOW_UNDO_DEPTH];
    uint8_t undo_count;
} picco_flow_t;

typedef struct {
    uint8_t n, pairs;
    const char *solution;      /* colour digit per cell, row-major */
    const char *ends;          /* 'x' at the two endpoints/colour */
} picco_flow_level_t;

static const picco_flow_level_t PICCO_FLOW_LEVEL_TABLE[PICCO_FLOW_LEVELS] = {
    {5, 4, "1122214332144321143244433", ".xx...xx........x..xx...x"},
    {5, 5, "1222214442145321153255533", "xx......x..xxx..x..xx...x"},
    {5, 5, "5551244512345123441233332", "x..xxx....x.x....xx....xx"},
    {5, 6, "6665561554613341123422234", "..x.x.xx.xx.x..x.x..x..xx"},
    {6, 5, "111555121115223415233445233345222244",
     "...x..xx......xxx..........x.x...x.x"},
    {6, 6, "556666566444544434541133111223122233",
     ".x...x.x........xxxx.x......x.xx..x."},
    {6, 6, "222222311112333412444411455555666665",
     "x.....xx......xx.x.....xxx....x...xx"},
    {6, 7, "333334366774267744266645211555221111",
     "....xxx.x.x.x.x......xxx.x.x...x...x"},
    {7, 6, "4444444466663456116335611333551232255123321112222",
     ".......x....xxx...x...x.x....x.x.x......x.x......"},
    {7, 7, "5666666577777655555442222444311222431111243333333",
     "xx......x...xx....x..x...x..x.x........xxx......x"},
    {7, 7, "6664433677433367443226741112674451257775125555511",
     "..x.xx...x........xx....x...x..xx..x..x..x......x"},
    {7, 8, "4322222432311143331874455187555518758888876666667",
     "xx....x..xx..x.....xx.xx........x..xx.....x....xx"},
    {8, 7, "3334444431111114312222143125555432257755325577773266666732666677",
     "..xx.................xx..x.....x.....x.x..x.......x...x.xx....x."},
    {8, 8, "1111444512214785124447852243778523337885236778553367785533666666",
     "......xx..xx.xx.x.........xx............x.xx....x....x.x.......x"},
    {8, 8, "3333333331111112388888123877661238755622477556224774566644445556",
     ".......x.x.....x.....x.....xx.x.xx....x.xx.x.......x..........xx"},
    {8, 9, "5555556654444336111144362221113622223336882277768888897689999977",
     ".....xx.xx...x..x....x..x....x.....xx.......x.......xx.xxx.....x"},
    {9, 8, "333333334311144444311147778312247888211247888222257888552257866555557776566666666",
     ".......xx...........x....xxx.x......x.x.x........x..........xx........x.xx......."},
    {9, 8, "666888888666877778677774488665554433111154333155154332155554332144444332112222222",
     "..........x.x...x..x.....x..xx...xx.............x...xx.x........x........xx......"},
    {9, 9, "555888888545776688445577699433577619433577619443666619223333119222222199221111199",
     "...x.....xx.x.x.x......x.x........x..x.x......x.x..........x........x.x..xx......"},
    {9, 10, "6666666775669888875559988874455978874445977774a4599a223aaaaaa12311111112333333222",
     "x.....xx.x..xx.........x........x............xxxx.xxx.x......x..x............xx.."},
};

static int picco_flow_sol_colour(char ch)
{
    if (ch >= '1' && ch <= '9') return ch - '0';
    if (ch == 'a') return 10;
    return 0;
}

static int picco_flow_solution_cell(const picco_flow_t *g, int i)
{
    const picco_flow_level_t *lv = &PICCO_FLOW_LEVEL_TABLE[g->level];
    if (i < 0 || i >= g->n * g->n) return 0;
    return picco_flow_sol_colour(lv->solution[i]);
}

static void picco_flow_rebuild_grid(picco_flow_t *g)
{
    memset(g->grid, 0, sizeof(g->grid));
    for (int c = 0; c < g->pairs; c++)
        for (int i = 0; i < g->path_len[c]; i++)
            g->grid[g->path[c][i]] = (uint8_t)(c + 1);
}

static void picco_flow_load_level(picco_flow_t *g, int level)
{
    level %= PICCO_FLOW_LEVELS;
    if (level < 0) level += PICCO_FLOW_LEVELS;
    const picco_flow_level_t *lv = &PICCO_FLOW_LEVEL_TABLE[level];
    g->level = (uint8_t)level;
    g->n = lv->n;
    g->pairs = lv->pairs;
    g->active = 0;
    g->won = 0;
    g->moves = 0;
    g->undo_count = 0;
    memset(g->grid, 0, sizeof(g->grid));
    memset(g->endpoint, 0, sizeof(g->endpoint));
    memset(g->path_len, 0, sizeof(g->path_len));
    for (int i = 0; i < g->n * g->n; i++)
        if (lv->ends[i] == 'x')
            g->endpoint[i] = (uint8_t)picco_flow_sol_colour(
                lv->solution[i]);
}

static void picco_flow_init(picco_flow_t *g)
{
    memset(g, 0, sizeof(*g));
    picco_flow_load_level(g, 0);
}

static void picco_flow_restart(picco_flow_t *g)
{
    picco_flow_load_level(g, g->level);
}

static int picco_flow_coverage(const picco_flow_t *g)
{
    int filled = 0;
    for (int i = 0; i < g->n * g->n; i++)
        if (g->grid[i]) filled++;
    return filled * 100 / (g->n * g->n);
}

static int picco_flow_colour_connected(const picco_flow_t *g, int colour)
{
    if (colour < 1 || colour > g->pairs) return 0;
    int len = g->path_len[colour - 1];
    if (len < 2) return 0;
    int first = g->path[colour - 1][0];
    int last = g->path[colour - 1][len - 1];
    return g->endpoint[first] == colour &&
           g->endpoint[last] == colour && first != last;
}

static int picco_flow_connected(const picco_flow_t *g)
{
    int n = 0;
    for (int c = 1; c <= g->pairs; c++)
        if (picco_flow_colour_connected(g, c)) n++;
    return n;
}

static void picco_flow_check_win(picco_flow_t *g)
{
    if (g->won) return;
    if (picco_flow_coverage(g) == 100 &&
        picco_flow_connected(g) == g->pairs) {
        g->won = 1;
        g->active = 0;
        g->solved_mask |= 1u << g->level;
        if (!g->best[g->level] || g->moves < g->best[g->level])
            g->best[g->level] =
                (uint8_t)(g->moves > 255 ? 255 : g->moves);
    }
}

static void picco_flow_push_undo(picco_flow_t *g)
{
    if (g->undo_count == PICCO_FLOW_UNDO_DEPTH) {
        memmove(&g->undo_path[0], &g->undo_path[1],
                sizeof(g->undo_path) - sizeof(g->undo_path[0]));
        memmove(&g->undo_len[0], &g->undo_len[1],
                sizeof(g->undo_len) - sizeof(g->undo_len[0]));
        memmove(&g->undo_active[0], &g->undo_active[1],
                sizeof(g->undo_active) - 1);
        memmove(&g->undo_moves[0], &g->undo_moves[1],
                sizeof(g->undo_moves) - sizeof(g->undo_moves[0]));
        g->undo_count--;
    }
    int s = g->undo_count++;
    memcpy(g->undo_path[s], g->path, sizeof(g->path));
    memcpy(g->undo_len[s], g->path_len, sizeof(g->path_len));
    g->undo_active[s] = g->active;
    g->undo_moves[s] = g->moves;
}

static int picco_flow_undo(picco_flow_t *g)
{
    if (!g->undo_count) return 0;
    int s = --g->undo_count;
    memcpy(g->path, g->undo_path[s], sizeof(g->path));
    memcpy(g->path_len, g->undo_len[s], sizeof(g->path_len));
    g->active = g->undo_active[s];
    g->moves = g->undo_moves[s];
    g->won = 0;
    picco_flow_rebuild_grid(g);
    return 1;
}

static int picco_flow_clear_colour(picco_flow_t *g, int colour)
{
    if (colour < 1 || colour > g->pairs) return 0;
    if (!g->path_len[colour - 1]) return 0;
    picco_flow_push_undo(g);
    g->path_len[colour - 1] = 0;
    if (g->active == colour) g->active = 0;
    g->won = 0;
    picco_flow_rebuild_grid(g);
    return 1;
}

/* Extend the active path into cell (adjacent to the head).
 * Handles backtrack, completion and cutting another path.
 * Returns 1 on change, 0 refused. Caller pushed undo. */
static int picco_flow_extend(picco_flow_t *g, int cell)
{
    int colour = g->active;
    if (!colour) return 0;
    int len = g->path_len[colour - 1];
    if (!len) return 0;
    int head = g->path[colour - 1][len - 1];
    int hr = head / g->n, hc = head % g->n;
    int r = cell / g->n, c = cell % g->n;
    int dist = (r > hr ? r - hr : hr - r) + (c > hc ? c - hc : hc - c);
    if (dist != 1) return 0;
    if (g->endpoint[cell] && g->endpoint[cell] != colour)
        return 0;                       /* foreign endpoint */
    if (g->grid[cell] == colour) {
        /* Backtrack: truncate to that cell (must not be head). */
        for (int i = 0; i < len; i++)
            if (g->path[colour - 1][i] == cell) {
                if (i == len - 1) return 0;
                g->path_len[colour - 1] = (uint8_t)(i + 1);
                g->won = 0;
                picco_flow_rebuild_grid(g);
                return 1;
            }
        return 0;
    }
    if (g->grid[cell]) {
        /* Cut the other path back before this cell. */
        int other = g->grid[cell];
        for (int i = 0; i < g->path_len[other - 1]; i++)
            if (g->path[other - 1][i] == cell) {
                g->path_len[other - 1] = (uint8_t)i;
                break;
            }
    }
    g->path[colour - 1][len] = (uint8_t)cell;
    g->path_len[colour - 1] = (uint8_t)(len + 1);
    picco_flow_rebuild_grid(g);
    picco_flow_check_win(g);
    return 1;
}

/* Tap a cell: endpoint starts/restarts a stroke, own path
 * selects or backtracks, adjacent cell extends.
 * Returns 1 on change, 0 refused/no-op. */
static int picco_flow_tap(picco_flow_t *g, int r, int c)
{
    if (r < 0 || c < 0 || r >= g->n || c >= g->n) return 0;
    int cell = r * g->n + c;
    if (g->won) return 0;
    if (g->endpoint[cell]) {
        int colour = g->endpoint[cell];
        /* Completing the active path onto its other endpoint. */
        if (g->active == colour && g->path_len[colour - 1] &&
            g->path[colour - 1][0] != cell) {
            picco_flow_push_undo(g);
            if (picco_flow_extend(g, cell)) return 1;
            g->undo_count--;
            /* Not adjacent: fall through to restart. */
        }
        picco_flow_push_undo(g);
        g->path[colour - 1][0] = (uint8_t)cell;
        g->path_len[colour - 1] = 1;
        g->active = (uint8_t)colour;
        g->moves++;
        picco_flow_rebuild_grid(g);
        return 1;
    }
    if (g->grid[cell]) {
        int colour = g->grid[cell];
        if (colour != g->active) {
            /* Select that path; head stays its last cell. But if
             * the tap is adjacent to the current head, drawing
             * through (cut) wins, like a drag. */
            if (g->active) {
                picco_flow_push_undo(g);
                if (picco_flow_extend(g, cell)) return 1;
                g->undo_count--;
            }
            g->active = (uint8_t)colour;
            g->moves++;
            return 1;
        }
        picco_flow_push_undo(g);
        if (picco_flow_extend(g, cell)) return 1;
        /* Tap own path non-adjacent: truncate to it. */
        for (int i = 0; i < g->path_len[colour - 1]; i++)
            if (g->path[colour - 1][i] == cell) {
                if (i == g->path_len[colour - 1] - 1) {
                    g->undo_count--;
                    return 0;
                }
                g->path_len[colour - 1] = (uint8_t)(i + 1);
                picco_flow_rebuild_grid(g);
                return 1;
            }
        g->undo_count--;
        return 0;
    }
    /* Empty cell: extend if adjacent to head. */
    if (!g->active) return 0;
    picco_flow_push_undo(g);
    if (picco_flow_extend(g, cell)) return 1;
    g->undo_count--;
    return 0;
}

/* Drag into a cell: same extend rules, no stroke counting.
 * Starting a drag on an endpoint/path is picco_flow_tap. */
static int picco_flow_drag_to(picco_flow_t *g, int r, int c)
{
    if (r < 0 || c < 0 || r >= g->n || c >= g->n) return 0;
    if (g->won || !g->active) return 0;
    int cell = r * g->n + c;
    int len = g->path_len[g->active - 1];
    if (len && g->path[g->active - 1][len - 1] == cell) return 0;
    picco_flow_push_undo(g);
    if (picco_flow_extend(g, cell)) return 1;
    g->undo_count--;
    return 0;
}

/* Solution path order for a colour: Hamiltonian path over its
 * solution cells between its endpoints (backtracking; regions
 * are <= 12 cells). Returns length, fills cells[]. */
static int picco_flow_sol_dfs(const picco_flow_t *g, int colour,
                              int cell, int target, int want,
                              uint8_t *cells, int depth,
                              uint8_t *seen)
{
    cells[depth] = (uint8_t)cell;
    seen[cell] = 1;
    if (depth == want - 1) {
        if (cell == target) return 1;
        seen[cell] = 0;
        return 0;
    }
    if (cell == target) { seen[cell] = 0; return 0; }
    int r = cell / g->n, c = cell % g->n;
    static const int D[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
    for (int d = 0; d < 4; d++) {
        int rr = r + D[d][0], cc = c + D[d][1];
        if (rr < 0 || cc < 0 || rr >= g->n || cc >= g->n) continue;
        int nb = rr * g->n + cc;
        if (seen[nb]) continue;
        if (picco_flow_solution_cell(g, nb) != colour) continue;
        if (picco_flow_sol_dfs(g, colour, nb, target, want,
                               cells, depth + 1, seen))
            return 1;
    }
    seen[cell] = 0;
    return 0;
}

static int picco_flow_solution_path(const picco_flow_t *g, int colour,
                                    uint8_t *cells)
{
    int ends[2], ne = 0, want = 0;
    for (int i = 0; i < g->n * g->n; i++) {
        if (picco_flow_solution_cell(g, i) == colour) want++;
        if (g->endpoint[i] == colour && ne < 2) ends[ne++] = i;
    }
    if (ne != 2 || want < 2) return 0;
    uint8_t seen[PICCO_FLOW_MAX_CELLS];
    memset(seen, 0, sizeof(seen));
    if (!picco_flow_sol_dfs(g, colour, ends[0], ends[1], want,
                            cells, 0, seen))
        return 0;
    return want;
}

/* Hint: first colour whose placed cells differ from the
 * solution; fills its solution path. 0 if all match. */
static int picco_flow_hint(const picco_flow_t *g, uint8_t *cells)
{
    for (int colour = 1; colour <= g->pairs; colour++) {
        int match = 1;
        for (int i = 0; i < g->n * g->n; i++) {
            int sol = picco_flow_solution_cell(g, i) == colour;
            int cur = g->grid[i] == colour;
            if (sol != cur) { match = 0; break; }
        }
        if (!match) {
            if (picco_flow_solution_path(g, colour, cells))
                return colour;
        }
    }
    return 0;
}

/* ── Save pack/unpack: versioned, FNV-checksummed, validated. */
static uint32_t picco_flow_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static int picco_flow_pack(const picco_flow_t *g, uint8_t *buf, int cap)
{
    int need = 4 + 4 + PICCO_FLOW_LEVELS + 2 + 2 +
               PICCO_FLOW_MAX_PAIRS +
               PICCO_FLOW_MAX_PAIRS * PICCO_FLOW_MAX_CELLS + 4;
    if (cap < need) return 0;
    uint8_t *p = buf;
    *p++ = 'F'; *p++ = 'L'; *p++ = 1; *p++ = g->level;
    memcpy(p, &g->solved_mask, 4); p += 4;
    memcpy(p, g->best, PICCO_FLOW_LEVELS); p += PICCO_FLOW_LEVELS;
    memcpy(p, &g->moves, 2); p += 2;
    *p++ = g->active;
    *p++ = g->won;
    memcpy(p, g->path_len, PICCO_FLOW_MAX_PAIRS);
    p += PICCO_FLOW_MAX_PAIRS;
    memcpy(p, g->path, sizeof(g->path));
    p += sizeof(g->path);
    uint32_t h = picco_flow_fnv(buf, (int)(p - buf));
    memcpy(p, &h, 4); p += 4;
    return (int)(p - buf);
}

static int picco_flow_unpack(picco_flow_t *g, const uint8_t *buf, int len)
{
    int need = 4 + 4 + PICCO_FLOW_LEVELS + 2 + 2 +
               PICCO_FLOW_MAX_PAIRS +
               PICCO_FLOW_MAX_PAIRS * PICCO_FLOW_MAX_CELLS + 4;
    if (len != need) return 0;
    if (buf[0] != 'F' || buf[1] != 'L' || buf[2] != 1) return 0;
    uint32_t want;
    memcpy(&want, buf + len - 4, 4);
    if (picco_flow_fnv(buf, len - 4) != want) return 0;
    if (buf[3] >= PICCO_FLOW_LEVELS) return 0;

    /* Two-phase validate-then-commit: no stack picco_flow_t
     * (~7.7 KB with undo snapshots) — open_flow runs on the UI
     * task (16 KB, 10 KB reduced fallback) under hub frames, so
     * the old tmp local was a stack-overflow crash class.
     * Validation reads only buf plus the level table; *g is
     * touched only after every check passes, preserving the
     * failure-leaves-*g-unchanged contract. */
    const picco_flow_level_t *lv = &PICCO_FLOW_LEVEL_TABLE[buf[3]];
    int n = lv->n, pairs = lv->pairs;
    uint32_t solved_mask;
    memcpy(&solved_mask, buf + 4, 4);
    if (solved_mask >> PICCO_FLOW_LEVELS) return 0;
    const uint8_t *p = buf + 8 + PICCO_FLOW_LEVELS;
    int active = p[2], won = p[3];
    if (active > pairs || won > 1) return 0;
    const uint8_t *path_len = p + 4;
    const uint8_t *path = path_len + PICCO_FLOW_MAX_PAIRS;

    uint8_t endpoint[PICCO_FLOW_MAX_CELLS];
    memset(endpoint, 0, sizeof(endpoint));
    for (int i = 0; i < n * n; i++)
        if (lv->ends[i] == 'x')
            endpoint[i] =
                (uint8_t)picco_flow_sol_colour(lv->solution[i]);

    /* Validate paths: contiguous, unique, start at an endpoint,
     * no foreign endpoint inside, lengths in range. Range-check
     * the first cell before the endpoint lookup (the old code
     * indexed endpoint[] with an unchecked save byte). */
    uint8_t seen[PICCO_FLOW_MAX_CELLS];
    memset(seen, 0, sizeof(seen));
    int filled = 0, connected = 0;
    for (int c = 0; c < PICCO_FLOW_MAX_PAIRS; c++) {
        if (c >= pairs) {
            if (path_len[c]) return 0;
            continue;
        }
        int l = path_len[c];
        if (l > n * n) return 0;
        if (!l) continue;
        const uint8_t *pc = path + c * PICCO_FLOW_MAX_CELLS;
        if (pc[0] >= n * n || endpoint[pc[0]] != c + 1) return 0;
        for (int i = 0; i < l; i++) {
            int cell = pc[i];
            if (cell >= n * n || seen[cell]) return 0;
            seen[cell] = 1;
            if (endpoint[cell] && endpoint[cell] != c + 1)
                return 0;
            if (i) {
                int prev = pc[i - 1];
                int dist = (cell / n > prev / n
                                ? cell / n - prev / n
                                : prev / n - cell / n) +
                           (cell % n > prev % n
                                ? cell % n - prev % n
                                : prev % n - cell % n);
                if (dist != 1) return 0;
            }
        }
        filled += l;
        /* Colour connected: both path ends on its endpoints.
         * Cells are proven unique above, so filled == n*n is
         * exactly coverage 100. */
        if (l >= 2 && endpoint[pc[l - 1]] == c + 1 &&
            pc[0] != pc[l - 1])
            connected++;
    }
    int should_win = filled == n * n && connected == pairs;
    if (won != should_win) return 0;

    picco_flow_init(g);
    g->solved_mask = solved_mask;
    memcpy(g->best, buf + 8, PICCO_FLOW_LEVELS);
    picco_flow_load_level(g, buf[3]);
    memcpy(&g->moves, p, 2);
    g->active = (uint8_t)active;
    g->won = (uint8_t)won;
    memcpy(g->path_len, path_len, PICCO_FLOW_MAX_PAIRS);
    memcpy(g->path, path, sizeof(g->path));
    picco_flow_rebuild_grid(g);
    return 1;
}

#endif
