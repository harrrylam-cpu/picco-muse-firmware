/* Host test: Big 2 (Tien Len) pure logic. */
#include <stdio.h>
#include <string.h>
#include "../picco_big2.h"

static int fails;
#define CHECK(c) do { if (!(c)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* rank 3..13, 14=A, 15=2 ; suit order 0=spade 1=club 2=diamond 3=heart */
static int mk(int r, int s)
{
    static const int suit_id[4] = {0, 3, 2, 1};
    int rid = r == 14 ? 1 : r == 15 ? 2 : r;
    return suit_id[s] * 13 + (rid - 1);
}
static picco_big2_combo_t cls(const int *c, int n, int *ok)
{
    picco_big2_combo_t o;
    *ok = picco_big2_classify(c, n, &o);
    return o;
}

static void test_classify(void)
{
    int ok;
    int single[] = {mk(15, 3)};
    picco_big2_combo_t c = cls(single, 1, &ok);
    CHECK(ok && c.type == PICCO_BIG2_SINGLE);
    int pair[] = {mk(9, 0), mk(9, 3)};
    c = cls(pair, 2, &ok); CHECK(ok && c.type == PICCO_BIG2_PAIR);
    int trip[] = {mk(9, 0), mk(9, 1), mk(9, 3)};
    c = cls(trip, 3, &ok); CHECK(ok && c.type == PICCO_BIG2_TRIPLE);
    int seq[] = {mk(3, 0), mk(4, 1), mk(5, 2), mk(6, 3)};
    c = cls(seq, 4, &ok); CHECK(ok && c.type == PICCO_BIG2_SEQ && c.n == 4);
    int seq2[] = {mk(12, 0), mk(13, 1), mk(14, 2), mk(15, 3)};
    cls(seq2, 4, &ok); CHECK(!ok);            /* no 2 in a sequence */
    int junk[] = {mk(9, 0), mk(9, 3), mk(7, 1)};
    cls(junk, 3, &ok); CHECK(!ok);
    int bomb[] = {mk(8, 0), mk(8, 1), mk(8, 2), mk(8, 3)};
    c = cls(bomb, 4, &ok); CHECK(ok && c.type == PICCO_BIG2_BOMB4);
    int ps[] = {mk(5, 0), mk(5, 3), mk(6, 1), mk(6, 2), mk(7, 0), mk(7, 3)};
    c = cls(ps, 6, &ok); CHECK(ok && c.type == PICCO_BIG2_PAIRS && c.n == 6);
    int ps2[] = {mk(13, 0), mk(13, 3), mk(14, 1), mk(14, 2),
                 mk(15, 0), mk(15, 3)};
    cls(ps2, 6, &ok); CHECK(!ok);             /* pairs run cannot hold 2s */
    int dup[] = {mk(9, 0), mk(9, 0)};
    cls(dup, 2, &ok); CHECK(!ok);
}

static void test_beats(void)
{
    int ok;
    int p_lo[] = {mk(9, 0), mk(9, 1)};
    int p_hi[] = {mk(9, 2), mk(9, 3)};
    picco_big2_combo_t a = cls(p_hi, 2, &ok), b = cls(p_lo, 2, &ok);
    CHECK(picco_big2_beats(&a, &b));         /* hearts pair tops */
    CHECK(!picco_big2_beats(&b, &a));
    int s1[] = {mk(3, 0), mk(4, 0), mk(5, 0)};
    int s2[] = {mk(3, 3), mk(4, 3), mk(5, 3)};
    int s3[] = {mk(4, 0), mk(5, 0), mk(6, 0), mk(7, 0)};
    a = cls(s2, 3, &ok); b = cls(s1, 3, &ok);
    CHECK(picco_big2_beats(&a, &b));         /* top-card suit */
    a = cls(s3, 4, &ok);
    CHECK(!picco_big2_beats(&a, &b));        /* length must match */
    /* Bombs chop 2s. */
    int two[] = {mk(15, 0)};
    int twos[] = {mk(15, 0), mk(15, 3)};
    int bomb[] = {mk(8, 0), mk(8, 1), mk(8, 2), mk(8, 3)};
    int ps3[] = {mk(5, 0), mk(5, 3), mk(6, 1), mk(6, 2), mk(7, 0), mk(7, 3)};
    int ps4[] = {mk(5, 0), mk(5, 3), mk(6, 1), mk(6, 2),
                 mk(7, 0), mk(7, 3), mk(8, 1), mk(8, 2)};
    picco_big2_combo_t c_two = cls(two, 1, &ok);
    picco_big2_combo_t c_twos = cls(twos, 2, &ok);
    picco_big2_combo_t c_bomb = cls(bomb, 4, &ok);
    picco_big2_combo_t c_ps3 = cls(ps3, 6, &ok);
    picco_big2_combo_t c_ps4 = cls(ps4, 8, &ok);
    CHECK(picco_big2_beats(&c_bomb, &c_two));
    CHECK(picco_big2_beats(&c_ps3, &c_two));
    CHECK(!picco_big2_beats(&c_bomb, &c_twos));  /* four cannot chop pair */
    CHECK(!picco_big2_beats(&c_ps3, &c_twos));
    CHECK(picco_big2_beats(&c_ps4, &c_twos));    /* 4 pairs chops pair 2s */
    CHECK(picco_big2_beats(&c_bomb, &c_ps3));    /* hierarchy */
    CHECK(picco_big2_beats(&c_ps4, &c_bomb));
    CHECK(!picco_big2_beats(&c_ps3, &c_bomb));
    /* A bomb does not beat an ordinary non-2 play. */
    int king[] = {mk(13, 3)};
    picco_big2_combo_t c_k = cls(king, 1, &ok);
    CHECK(!picco_big2_beats(&c_bomb, &c_k));
}

static void test_deal_first(void)
{
    picco_big2_t g;
    picco_big2_new_match(&g, 12345);
    int seen[52] = {0};
    for (int p = 0; p < 4; p++) {
        CHECK(g.n[p] == 13);
        for (int i = 0; i < g.n[p]; i++) {
            CHECK(g.hand[p][i] >= 0 && g.hand[p][i] < 52);
            CHECK(!seen[g.hand[p][i]]);
            seen[g.hand[p][i]] = 1;
        }
    }
    int starter = g.turn;
    int has3 = 0, idx3 = -1;
    for (int i = 0; i < 13; i++)
        if (g.hand[starter][i] == mk(3, 0)) { has3 = 1; idx3 = i; }
    CHECK(has3);                              /* 3 of spades starts */
    /* First play must include the 3 of spades. */
    int other = idx3 == 0 ? 1 : 0;
    CHECK(picco_big2_play(&g, starter, 1u << other) != PICCO_BIG2_OK);
    CHECK(g.n[starter] == 13);
    CHECK(picco_big2_play(&g, starter, 1u << idx3) == PICCO_BIG2_OK);
    CHECK(g.n[starter] == 12 && g.trick_n == 1);
    CHECK(g.turn == (starter + 1) % 4);
}

/* Hand-built position helper. */
static void setup(picco_big2_t *g)
{
    memset(g, 0, sizeof(*g));
    g->round_no = 1;
    g->trick_owner = -1;
    g->winner = -1;
}
static void set_hand(picco_big2_t *g, int p, const int *c, int n)
{
    g->n[p] = n;
    for (int i = 0; i < n; i++) g->hand[p][i] = c[i];
    picco_big2_sort_hand(g, p);
}
static unsigned mask_of(picco_big2_t *g, int p, int card)
{
    for (int i = 0; i < g->n[p]; i++)
        if (g->hand[p][i] == card) return 1u << i;
    return 0;
}

static void test_pass_locks(void)
{
    picco_big2_t g; setup(&g);
    int h0[] = {mk(5, 0), mk(9, 0)};
    int h1[] = {mk(6, 0), mk(10, 0)};
    int h2[] = {mk(7, 0), mk(11, 0)};
    int h3[] = {mk(8, 0), mk(12, 0)};
    set_hand(&g, 0, h0, 2); set_hand(&g, 1, h1, 2);
    set_hand(&g, 2, h2, 2); set_hand(&g, 3, h3, 2);
    g.turn = 0;
    CHECK(picco_big2_pass(&g, 0) != PICCO_BIG2_OK);   /* leader cannot pass */
    CHECK(picco_big2_play(&g, 0, mask_of(&g, 0, mk(5, 0))) == PICCO_BIG2_OK);
    CHECK(picco_big2_pass(&g, 1) == PICCO_BIG2_OK);
    CHECK(picco_big2_play(&g, 2, mask_of(&g, 2, mk(7, 0))) == PICCO_BIG2_OK);
    CHECK(picco_big2_pass(&g, 3) == PICCO_BIG2_OK);
    /* Turn returns to 0; 1 and 3 passed and stay out of this trick. */
    CHECK(g.turn == 0);
    CHECK(picco_big2_pass(&g, 0) == PICCO_BIG2_OK);
    /* All others passed: trick closes, 2 leads fresh. */
    CHECK(g.trick_n == 0 && g.turn == 2 && !g.passed[1]);
    CHECK(picco_big2_play(&g, 2, mask_of(&g, 2, mk(11, 0))) == PICCO_BIG2_OK);
}

static void test_scoring(void)
{
    picco_big2_t g; setup(&g);
    int h0[] = {mk(5, 0)};
    int h1[] = {mk(6, 0), mk(15, 3), mk(9, 0), mk(10, 0), mk(11, 0)};
    int h2[10], h3[] = {mk(8, 0), mk(12, 0), mk(13, 0)};
    for (int i = 0; i < 10; i++) h2[i] = mk(3 + i, i % 4);
    set_hand(&g, 0, h0, 1); set_hand(&g, 1, h1, 5);
    set_hand(&g, 2, h2, 10); set_hand(&g, 3, h3, 3);
    g.turn = 0;
    CHECK(picco_big2_play(&g, 0, 1u) == PICCO_BIG2_OK);
    CHECK(g.over && g.winner == 0);
    /* P1: 5 cards + 2 for the held 2 = 7. P2: 10 cards doubled = 20.
     * P3: 3. Winner gains 30. */
    CHECK(g.last_penalty[1] == 7);
    CHECK(g.last_penalty[2] == 20);
    CHECK(g.last_penalty[3] == 3);
    CHECK(g.score[0] == 30 && g.score[1] == -7);
}

static void test_instant(void)
{
    int four2[] = {mk(15,0),mk(15,1),mk(15,2),mk(15,3),mk(3,0),mk(4,0),
                   mk(5,0),mk(6,0),mk(7,0),mk(8,0),mk(9,0),mk(10,0),mk(11,0)};
    CHECK(picco_big2_instant(four2, 13));
    int dragon[] = {mk(3,0),mk(4,1),mk(5,2),mk(6,3),mk(7,0),mk(8,1),
                    mk(9,2),mk(10,3),mk(11,0),mk(12,1),mk(13,2),mk(14,3),
                    mk(15,0)};
    CHECK(picco_big2_instant(dragon, 13));
    int pairs[] = {mk(3,0),mk(3,3),mk(5,0),mk(5,3),mk(7,0),mk(7,3),
                   mk(9,0),mk(9,3),mk(11,0),mk(11,3),mk(13,0),mk(13,3),
                   mk(15,0)};
    CHECK(picco_big2_instant(pairs, 13));
    int plain[] = {mk(3,0),mk(4,0),mk(6,0),mk(8,0),mk(10,0),mk(12,0),
                   mk(6,1),mk(5,1),mk(7,1),mk(9,1),mk(11,1),mk(13,1),
                   mk(15,1)};
    CHECK(!picco_big2_instant(plain, 13));
}

static void test_ai_full_rounds(void)
{
    for (int seed = 1; seed <= 60; seed++) {
        picco_big2_t g;
        picco_big2_new_match(&g, (uint32_t)seed * 7919u);
        int steps = 0;
        while (!g.over && steps < 2000) {
            unsigned mask = 0, mask2 = 0;
            int p = g.turn;
            int act = picco_big2_ai_choose(&g, p, &mask);
            int act2 = picco_big2_ai_choose(&g, p, &mask2);
            CHECK(act == act2 && mask == mask2);   /* deterministic */
            if (act) CHECK(picco_big2_play(&g, p, mask) == PICCO_BIG2_OK);
            else CHECK(picco_big2_pass(&g, p) == PICCO_BIG2_OK);
            steps++;
        }
        CHECK(g.over && steps < 2000);
        CHECK(g.n[g.winner] == 0 || g.instant_win);
        int total = 0;
        for (int p = 0; p < 4; p++) total += g.n[p];
        CHECK(total <= 39 || g.instant_win);
    }
}

static void test_save(void)
{
    picco_big2_t g;
    picco_big2_new_match(&g, 999);
    /* Play a few AI moves so state is mid-round. */
    for (int i = 0; i < 6 && !g.over; i++) {
        unsigned mask = 0;
        if (picco_big2_ai_choose(&g, g.turn, &mask))
            picco_big2_play(&g, g.turn, mask);
        else
            picco_big2_pass(&g, g.turn);
    }
    uint8_t buf[PICCO_BIG2_SAVE_LEN];
    int len = picco_big2_pack(&g, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_BIG2_SAVE_LEN);
    picco_big2_t h;
    CHECK(picco_big2_unpack(&h, buf, len));
    CHECK(h.turn == g.turn && h.trick_n == g.trick_n);
    for (int p = 0; p < 4; p++) {
        CHECK(h.n[p] == g.n[p] && h.score[p] == g.score[p]);
        CHECK(memcmp(h.hand[p], g.hand[p],
                     sizeof(int) * (size_t)g.n[p]) == 0);
    }
    buf[10] ^= 0xFF;
    CHECK(!picco_big2_unpack(&h, buf, len));       /* corruption */
    CHECK(!picco_big2_unpack(&h, buf, len - 3));   /* truncated */
}

int main(void)
{
    test_classify();
    test_beats();
    test_deal_first();
    test_pass_locks();
    test_scoring();
    test_instant();
    test_ai_full_rounds();
    test_save();
    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all big2 tests passed\n");
    return 0;
}
