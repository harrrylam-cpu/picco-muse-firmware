/* Host tests for Flow Lines logic (picco_flow.h). */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "../picco_flow.h"

static int idx(const picco_flow_t *g, int r, int c) { return r * g->n + c; }

/* Draw one colour's hint (solution) path cell by cell. */
static void draw_hint(picco_flow_t *g, int colour)
{
    uint8_t cells[PICCO_FLOW_MAX_CELLS];
    int len = picco_flow_solution_path(g, colour, cells);
    assert(len >= 3);
    assert(picco_flow_tap(g, cells[0] / g->n, cells[0] % g->n) > 0);
    for (int i = 1; i < len; i++)
        assert(picco_flow_drag_to(g, cells[i] / g->n,
                                  cells[i] % g->n) > 0);
}

int main(void)
{
    picco_flow_t g;
    /* Margin trim: undo depth 8 keeps struct <=7,600B (was 20,768). */
    assert(sizeof(picco_flow_t) <= 7600);
    assert(PICCO_FLOW_UNDO_DEPTH == 8);

    /* Level pack: 20 levels, 5x5..9x9, endpoints pair up, and
     * every stored solution actually solves its level. */
    assert(PICCO_FLOW_LEVELS == 20);
    for (int lv = 0; lv < PICCO_FLOW_LEVELS; lv++) {
        picco_flow_init(&g);
        picco_flow_load_level(&g, lv);
        assert(g.n >= 5 && g.n <= 9);
        assert(g.pairs >= 4 && g.pairs <= PICCO_FLOW_MAX_PAIRS);
        for (int colour = 1; colour <= g.pairs; colour++) {
            int ends = 0, sol = 0;
            for (int i = 0; i < g.n * g.n; i++) {
                if (g.endpoint[i] == colour) ends++;
                if (picco_flow_solution_cell(&g, i) == colour) sol++;
            }
            assert(ends == 2);
            assert(sol >= 3);
        }
        for (int colour = 1; colour <= g.pairs; colour++)
            draw_hint(&g, colour);
        assert(picco_flow_coverage(&g) == 100);
        assert(picco_flow_connected(&g) == g.pairs);
        assert(g.won);
        assert(g.solved_mask & (1u << lv));
    }

    /* Basic drawing on level 1: start at an endpoint, extend,
     * backtrack by tapping an earlier path cell. */
    picco_flow_init(&g);
    picco_flow_load_level(&g, 0);
    uint8_t cells[PICCO_FLOW_MAX_CELLS];
    int len = picco_flow_solution_path(&g, 1, cells);
    assert(len >= 4);
    int r0 = cells[0] / g.n, c0 = cells[0] % g.n;
    int r1 = cells[1] / g.n, c1 = cells[1] % g.n;
    int r2 = cells[2] / g.n, c2 = cells[2] % g.n;
    /* Tapping an empty non-endpoint cell does nothing. */
    int empty = -1;
    for (int i = 0; i < g.n * g.n; i++)
        if (!g.endpoint[i]) { empty = i; break; }
    assert(empty >= 0);
    assert(picco_flow_tap(&g, empty / g.n, empty % g.n) == 0);
    assert(g.moves == 0);
    assert(picco_flow_tap(&g, r0, c0) > 0);       /* start */
    assert(g.active == 1 && g.moves == 1);
    assert(picco_flow_tap(&g, r1, c1) > 0);       /* extend */
    assert(picco_flow_tap(&g, r2, c2) > 0);
    assert(g.path_len[0] == 3);
    /* Non-adjacent empty tap refused. */
    int far = -1;
    for (int i = 0; i < g.n * g.n; i++) {
        int r = i / g.n, c = i % g.n;
        if (!g.grid[i] && !g.endpoint[i] &&
            (r - r2 > 1 || r2 - r > 1 || c - c2 > 1 || c2 - c > 1) &&
            (r == r2 || c == c2) == 0)
            far = i;
    }
    if (far >= 0)
        assert(picco_flow_tap(&g, far / g.n, far % g.n) == 0);
    /* Backtrack: tap the second cell, path truncates to it. */
    assert(picco_flow_tap(&g, r1, c1) > 0);
    assert(g.path_len[0] == 2);
    assert(g.grid[idx(&g, r2, c2)] == 0);
    /* Undo restores the 3-cell path. */
    assert(picco_flow_undo(&g));
    assert(g.path_len[0] == 3);
    /* Clear colour empties it; undo brings it back. */
    assert(picco_flow_clear_colour(&g, 1));
    assert(g.path_len[0] == 0);
    assert(picco_flow_undo(&g));
    assert(g.path_len[0] == 3);

    /* Overwrite: drawing one colour through another's path cuts
     * it back. Search the pack for a layout where walking colour
     * B's solution passes beside colour A's path. */
    int cut = 0;
    for (int lv = 0; lv < PICCO_FLOW_LEVELS && !cut; lv++) {
        picco_flow_init(&g);
        picco_flow_load_level(&g, lv);
        for (int a = 1; a <= g.pairs && !cut; a++)
        for (int b = 1; b <= g.pairs && !cut; b++) {
            if (a == b) continue;
            picco_flow_init(&g);
            picco_flow_load_level(&g, lv);
            draw_hint(&g, a);
            int lenb = picco_flow_solution_path(&g, b, cells);
            assert(picco_flow_tap(&g, cells[0] / g.n,
                                  cells[0] % g.n) > 0);
            for (int i = 1; i < lenb && !cut; i++) {
                int hr = g.path[b - 1][g.path_len[b - 1] - 1] / g.n;
                int hc = g.path[b - 1][g.path_len[b - 1] - 1] % g.n;
                static const int D[4][2] =
                    {{1,0},{-1,0},{0,1},{0,-1}};
                for (int d = 0; d < 4 && !cut; d++) {
                    int r = hr + D[d][0], c = hc + D[d][1];
                    if (r < 0 || c < 0 || r >= g.n || c >= g.n)
                        continue;
                    int cell = idx(&g, r, c);
                    if (g.grid[cell] == a && !g.endpoint[cell]) {
                        int before = g.path_len[a - 1];
                        assert(picco_flow_drag_to(&g, r, c) > 0);
                        assert(g.grid[cell] == b);
                        assert(g.path_len[a - 1] < before);
                        cut = 1;
                    }
                }
                if (!cut)
                    assert(picco_flow_drag_to(&g, cells[i] / g.n,
                                              cells[i] % g.n) > 0);
            }
        }
    }
    assert(cut);

    /* Endpoint of another colour cannot be overwritten: start a
     * colour adjacent to a foreign endpoint and step onto it. */
    picco_flow_init(&g);
    picco_flow_load_level(&g, 0);
    int refused = 0;
    for (int colour = 1; colour <= g.pairs && !refused; colour++) {
        int l = picco_flow_solution_path(&g, colour, cells);
        for (int i = 0; i < l && !refused; i++) {
            int r = cells[i] / g.n, c = cells[i] % g.n;
            static const int D[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
            for (int d = 0; d < 4; d++) {
                int rr = r + D[d][0], cc = c + D[d][1];
                if (rr < 0 || cc < 0 || rr >= g.n || cc >= g.n)
                    continue;
                int cell = idx(&g, rr, cc);
                if (g.endpoint[cell] && g.endpoint[cell] != colour) {
                    /* draw colour up to cells[i], then try step */
                    picco_flow_init(&g);
                    picco_flow_load_level(&g, 0);
                    assert(picco_flow_tap(&g, cells[0] / g.n,
                                          cells[0] % g.n) > 0);
                    for (int k = 1; k <= i; k++)
                        assert(picco_flow_drag_to(
                                   &g, cells[k] / g.n,
                                   cells[k] % g.n) > 0);
                    assert(picco_flow_drag_to(&g, rr, cc) == 0);
                    refused = 1;
                    break;
                }
            }
        }
    }
    assert(refused);

    /* Hint picks a colour that is not yet solution-placed. */
    picco_flow_init(&g);
    picco_flow_load_level(&g, 4);
    int hint = picco_flow_hint(&g, cells);
    assert(hint >= 1 && hint <= g.pairs);
    draw_hint(&g, hint);
    int hint2 = picco_flow_hint(&g, cells);
    assert(hint2 != hint);

    /* Restart keeps solved progress; next/prev wrap levels. */
    picco_flow_init(&g);
    picco_flow_load_level(&g, 0);
    for (int colour = 1; colour <= g.pairs; colour++)
        draw_hint(&g, colour);
    assert(g.won && g.best[0] > 0);
    picco_flow_restart(&g);
    assert(!g.won && g.moves == 0);
    assert(g.solved_mask & 1u);
    picco_flow_load_level(&g, PICCO_FLOW_LEVELS - 1);
    assert(g.level == PICCO_FLOW_LEVELS - 1);
    picco_flow_load_level(&g, PICCO_FLOW_LEVELS);
    assert(g.level == 0);

    /* Save roundtrip mid-level + corruption rejection. */
    picco_flow_init(&g);
    picco_flow_load_level(&g, 9);
    draw_hint(&g, 1);
    draw_hint(&g, 2);
    uint8_t buf[PICCO_FLOW_SAVE_MAX];
    int slen = picco_flow_pack(&g, buf, sizeof(buf));
    assert(slen > 0);
    picco_flow_t h;
    picco_flow_init(&h);
    assert(picco_flow_unpack(&h, buf, slen));
    assert(h.level == g.level && h.moves == g.moves);
    assert(memcmp(h.grid, g.grid, sizeof(g.grid)) == 0);
    assert(h.path_len[0] == g.path_len[0]);
    assert(h.solved_mask == g.solved_mask);
    buf[slen / 2] ^= 0xFF;
    assert(!picco_flow_unpack(&h, buf, slen));
    assert(!picco_flow_unpack(&h, buf, slen - 3));
    assert(!picco_flow_unpack(&h, buf, 4));

    /* Failure leaves *g unchanged (two-phase unpack: validate
     * over the buffer, commit only on success — no stack
     * picco_flow_t tmp on the UI task). Checksum-valid but
     * semantically bad saves must also not clobber. */
    picco_flow_t before = h;
    slen = picco_flow_pack(&g, buf, sizeof(buf));
    assert(slen > 0);
    buf[8 + PICCO_FLOW_LEVELS + 2] = 99;      /* active > pairs */
    uint32_t fnv = picco_flow_fnv(buf, slen - 4);
    memcpy(buf + slen - 4, &fnv, 4);
    assert(!picco_flow_unpack(&h, buf, slen));
    assert(memcmp(&h, &before, sizeof(h)) == 0);
    slen = picco_flow_pack(&g, buf, sizeof(buf));
    int plen_off = 8 + PICCO_FLOW_LEVELS + 4;
    buf[plen_off + PICCO_FLOW_MAX_PAIRS] = 200;  /* path cell OOB */
    if (!buf[plen_off]) buf[plen_off] = 1;
    fnv = picco_flow_fnv(buf, slen - 4);
    memcpy(buf + slen - 4, &fnv, 4);
    assert(!picco_flow_unpack(&h, buf, slen));
    assert(memcmp(&h, &before, sizeof(h)) == 0);

    printf("all flow tests passed\n");
    return 0;
}
