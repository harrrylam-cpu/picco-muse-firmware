#include <stdio.h>
#include <string.h>
#include "../picco_mem.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int find_pair(const picco_mem_t *g, int sym, int skip)
{
    for (int i = 0; i < picco_mem_cards(g->size); i++)
        if (g->deck[i] == sym && i != skip) return i;
    return -1;
}

int main(void)
{
    /* Sizes: Easy 4x3, Med 4x4, Hard 6x4. */
    CHECK(picco_mem_cols(0) == 4 && picco_mem_rows(0) == 3);
    CHECK(picco_mem_cols(1) == 4 && picco_mem_rows(1) == 4);
    CHECK(picco_mem_cols(2) == 6 && picco_mem_rows(2) == 4);
    CHECK(picco_mem_cards(0) == 12 && picco_mem_pairs(0) == 6);
    CHECK(picco_mem_cards(1) == 16 && picco_mem_pairs(1) == 8);
    CHECK(picco_mem_cards(2) == 24 && picco_mem_pairs(2) == 12);
    CHECK(picco_mem_cards(3) == 0 && picco_mem_cards(-1) == 0);
    for (int s = 0; s < PICCO_MEM_SYMBOLS; s++)
        CHECK(picco_mem_symbol_name(s)[0]);

    /* Deck: every symbol exactly twice, deterministic per seed. */
    for (int size = 0; size < 3; size++) {
        picco_mem_t a, b;
        memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
        picco_mem_new(&a, size, 12345);
        picco_mem_new(&b, size, 12345);
        CHECK(memcmp(a.deck, b.deck, sizeof(a.deck)) == 0);
        int count[PICCO_MEM_SYMBOLS] = {0};
        for (int i = 0; i < picco_mem_cards(size); i++) {
            CHECK(a.deck[i] < PICCO_MEM_SYMBOLS);
            count[a.deck[i]]++;
            CHECK(a.state[i] == PICCO_MEM_DOWN);
        }
        for (int s = 0; s < picco_mem_pairs(size); s++)
            CHECK(count[s] == 2);
        for (int s = picco_mem_pairs(size); s < PICCO_MEM_SYMBOLS; s++)
            CHECK(count[s] == 0);
        CHECK(a.status == PICCO_MEM_PLAYING && a.moves == 0 &&
              a.matches == 0 && a.first == -1 && a.pend_a == -1);
    }
    /* Different seeds shuffle differently (at least one of a few). */
    {
        picco_mem_t a, b;
        memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
        picco_mem_new(&a, 2, 1);
        int diff = 0;
        for (uint32_t seed = 2; seed < 8 && !diff; seed++) {
            picco_mem_new(&b, 2, seed);
            if (memcmp(a.deck, b.deck, sizeof(a.deck)) != 0) diff = 1;
        }
        CHECK(diff);
    }

    /* Flip flow on Easy: first, same-card ignore, mismatch stays
     * up pending, taps ignored while pending, resolve flips down. */
    picco_mem_t g;
    memset(&g, 0, sizeof(g));
    picco_mem_new(&g, 0, 777);
    int a0 = 0;
    int mate = find_pair(&g, g.deck[a0], a0);
    int other = -1;
    for (int i = 0; i < picco_mem_cards(0); i++)
        if (g.deck[i] != g.deck[a0]) { other = i; break; }
    CHECK(mate > 0 && other >= 0);
    CHECK(picco_mem_flip(&g, -1) == PICCO_MEM_IGNORED);
    CHECK(picco_mem_flip(&g, 12) == PICCO_MEM_IGNORED);
    CHECK(picco_mem_flip(&g, a0) == PICCO_MEM_FIRST);
    CHECK(g.state[a0] == PICCO_MEM_UP && g.first == a0);
    CHECK(picco_mem_flip(&g, a0) == PICCO_MEM_IGNORED);  /* same card */
    CHECK(g.moves == 0);
    CHECK(picco_mem_flip(&g, other) == PICCO_MEM_MISMATCH);
    CHECK(g.moves == 1 && g.matches == 0 && g.streak == 0);
    CHECK(g.state[a0] == PICCO_MEM_UP && g.state[other] == PICCO_MEM_UP);
    CHECK(g.pend_a == a0 && g.pend_b == other && g.first == -1);
    CHECK(picco_mem_flip(&g, mate) == PICCO_MEM_IGNORED); /* pending */
    CHECK(picco_mem_resolve(&g) == 1);
    CHECK(g.state[a0] == PICCO_MEM_DOWN &&
          g.state[other] == PICCO_MEM_DOWN);
    CHECK(g.pend_a == -1 && g.pend_b == -1);
    CHECK(picco_mem_resolve(&g) == 0);                    /* nothing */

    /* Match stays, streak/score combo grows, matched tap ignored. */
    CHECK(picco_mem_flip(&g, a0) == PICCO_MEM_FIRST);
    CHECK(picco_mem_flip(&g, mate) == PICCO_MEM_MATCH);
    CHECK(g.matches == 1 && g.streak == 1 && g.best_streak == 1);
    CHECK(g.score == 100);
    CHECK(g.state[a0] == PICCO_MEM_MATCHED &&
          g.state[mate] == PICCO_MEM_MATCHED);
    CHECK(picco_mem_flip(&g, a0) == PICCO_MEM_IGNORED);
    int b0 = -1;
    for (int i = 0; i < picco_mem_cards(0); i++)
        if (g.state[i] == PICCO_MEM_DOWN) { b0 = i; break; }
    int bmate = find_pair(&g, g.deck[b0], b0);
    CHECK(picco_mem_flip(&g, b0) == PICCO_MEM_FIRST);
    CHECK(picco_mem_flip(&g, bmate) == PICCO_MEM_MATCH);
    CHECK(g.streak == 2 && g.score == 100 + 125);  /* combo bonus */
    /* Mismatch resets streak, best_streak kept. */
    int c0 = -1, c1 = -1;
    for (int i = 0; i < picco_mem_cards(0); i++)
        if (g.state[i] == PICCO_MEM_DOWN) {
            if (c0 < 0) c0 = i;
            else if (g.deck[i] != g.deck[c0]) { c1 = i; break; }
        }
    CHECK(picco_mem_flip(&g, c0) == PICCO_MEM_FIRST);
    CHECK(picco_mem_flip(&g, c1) == PICCO_MEM_MISMATCH);
    CHECK(g.streak == 0 && g.best_streak == 2);
    picco_mem_resolve(&g);

    /* Win the rest: status, best moves/time recorded, stats kept
     * across a new game at another size. */
    g.elapsed_s = 95;
    int last = PICCO_MEM_MATCH;
    for (int s = 0; s < picco_mem_pairs(0); s++) {
        int i = find_pair(&g, s, -1);
        if (i < 0 || g.state[i] == PICCO_MEM_MATCHED) continue;
        int j = find_pair(&g, s, i);
        CHECK(picco_mem_flip(&g, i) == PICCO_MEM_FIRST);
        last = picco_mem_flip(&g, j);
    }
    CHECK(last == PICCO_MEM_WIN);
    CHECK(g.status == PICCO_MEM_WON);
    CHECK(g.matches == picco_mem_pairs(0));
    CHECK(g.best_moves[0] == g.moves && g.best_time[0] == 95);
    CHECK(g.played[0] == 1 && g.won[0] == 1);
    CHECK(picco_mem_flip(&g, 0) == PICCO_MEM_IGNORED);
    int moves0 = g.moves;
    picco_mem_new(&g, 2, 42);
    CHECK(g.size == 2 && g.moves == 0 && g.status == PICCO_MEM_PLAYING);
    CHECK(g.best_moves[0] == moves0 && g.best_time[0] == 95);
    CHECK(g.played[0] == 1 && g.won[0] == 1);
    CHECK(g.best_moves[2] == 0 && g.best_time[2] == 0);

    /* Save roundtrip mid-game, including a pending mismatch. */
    picco_mem_new(&g, 1, 31337);
    int x = 0, y = -1;
    for (int i = 1; i < picco_mem_cards(1); i++)
        if (g.deck[i] != g.deck[x]) { y = i; break; }
    picco_mem_flip(&g, x);
    CHECK(picco_mem_flip(&g, y) == PICCO_MEM_MISMATCH);
    g.elapsed_s = 33;
    uint8_t buf[PICCO_MEM_SAVE_MAX];
    int len = picco_mem_pack(&g, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_MEM_SAVE_MAX);
    picco_mem_t r;
    memset(&r, 0, sizeof(r));
    CHECK(picco_mem_unpack(&r, buf, len) == 1);
    CHECK(r.size == 1 && r.moves == 1 && r.elapsed_s == 33);
    CHECK(r.pend_a == x && r.pend_b == y);
    CHECK(memcmp(r.deck, g.deck, sizeof(g.deck)) == 0);
    CHECK(memcmp(r.state, g.state, sizeof(g.state)) == 0);
    CHECK(picco_mem_resolve(&r) == 1);
    /* Corrupt / truncated / forged saves rejected. */
    buf[10] ^= 0xFF;
    CHECK(picco_mem_unpack(&r, buf, len) == 0);
    buf[10] ^= 0xFF;
    CHECK(picco_mem_unpack(&r, buf, len - 1) == 0);
    CHECK(picco_mem_unpack(&r, buf, 0) == 0);
    picco_mem_t forged = g;
    forged.deck[1] = forged.deck[0];       /* symbol x3, another x1 */
    len = picco_mem_pack(&forged, buf, sizeof(buf));
    CHECK(picco_mem_unpack(&r, buf, len) == 0);
    forged = g;
    forged.state[2] = PICCO_MEM_MATCHED;   /* lone matched card */
    len = picco_mem_pack(&forged, buf, sizeof(buf));
    CHECK(picco_mem_unpack(&r, buf, len) == 0);
    forged = g;
    forged.status = PICCO_MEM_WON;         /* won but not matched */
    len = picco_mem_pack(&forged, buf, sizeof(buf));
    CHECK(picco_mem_unpack(&r, buf, len) == 0);

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all memory tests passed\n");
    return 0;
}
