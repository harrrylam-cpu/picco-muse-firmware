/* Host tests for Word Tiles logic (picco_wordtiles.h). */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "../picco_wordtiles.h"

static void set_rack(picco_wt_t *g, int p, const char *letters)
{
    g->rack_n[p] = (uint8_t)strlen(letters);
    memcpy(g->rack[p], letters, strlen(letters));
}

static int play_word(picco_wt_t *g, int p, const char *word,
                     int r, int c, int dir)
{
    picco_wt_place_t pl[7];
    int n = 0;
    for (int i = 0; word[i]; i++) {
        int rr = r + (dir ? i : 0), cc = c + (dir ? 0 : i);
        if (!g->board[rr * PICCO_WT_N + cc]) {
            pl[n].r = (uint8_t)rr; pl[n].c = (uint8_t)cc;
            pl[n].letter = (uint8_t)word[i]; n++;
        }
    }
    return picco_wt_play(g, p, pl, n);
}

int main(void)
{
    picco_wt_t g;

    /* Dictionary: curated list + Word Dash 5s, sorted, sane. */
    assert(PICCO_WT_WORD_COUNT > 5000);
    assert(picco_wt_word_valid("CAT", 3));
    assert(picco_wt_word_valid("QI", 2));
    assert(picco_wt_word_valid("ZEBRA", 5));      /* Word Dash list */
    assert(picco_wt_word_valid("ELEPHANT", 8));
    assert(picco_wt_word_valid("CELEBRATION", 11));
    assert(!picco_wt_word_valid("ZZZZ", 4));
    assert(!picco_wt_word_valid("QXJ", 3));
    assert(!picco_wt_word_valid("A", 1));

    /* Premium map symmetric, centre is double-word. */
    for (int r = 0; r < PICCO_WT_N; r++)
        for (int c = 0; c < PICCO_WT_N; c++) {
            assert(picco_wt_premium(r, c) == picco_wt_premium(c, r));
            assert(picco_wt_premium(r, c) ==
                   picco_wt_premium(PICCO_WT_N - 1 - r, c));
        }
    assert(picco_wt_premium(5, 5) == PICCO_WT_DW);
    assert(picco_wt_premium(0, 0) == PICCO_WT_TW);
    assert(picco_wt_letter_value('Q') == 10);
    assert(picco_wt_letter_value('A') == 1);

    /* New game: 7+7 dealt, bag rest, human first. */
    picco_wt_init(&g, 42);
    assert(g.rack_n[0] == 7 && g.rack_n[1] == 7);
    assert(g.bag_n == 98 - 14);
    assert(g.turn == 0 && !g.over);
    {
        picco_wt_t g2;
        picco_wt_init(&g2, 42);
        assert(memcmp(g.rack, g2.rack, sizeof(g.rack)) == 0);
    }

    /* First move must cover centre and be a word from the rack. */
    picco_wt_init(&g, 1);
    set_rack(&g, 0, "CATXXXX");
    assert(play_word(&g, 0, "CAT", 0, 0, 0) < 0);   /* off centre */
    assert(g.turn == 0 && g.score[0] == 0);
    int sc = play_word(&g, 0, "CAT", 5, 4, 0);
    /* C3 A1 T1 = 5, A on centre DW -> 10 */
    assert(sc == 10);
    assert(g.score[0] == 10 && g.turn == 1);
    assert(g.rack_n[0] == 7);                        /* refilled */
    assert(strcmp(g.last_word, "CAT") == 0);

    /* Rack letters enforced; non-word refused; gap refused. */
    picco_wt_init(&g, 1);
    set_rack(&g, 0, "CATXXXX");
    assert(play_word(&g, 0, "DOG", 5, 4, 0) < 0);   /* not in rack */
    set_rack(&g, 0, "ZZZXXXX");
    assert(play_word(&g, 0, "ZZZ", 5, 4, 0) < 0);   /* not a word */
    set_rack(&g, 0, "CATXXXX");
    {
        picco_wt_place_t pl[2] = {{5, 4, 'C'}, {5, 6, 'T'}};
        assert(picco_wt_play(&g, 0, pl, 2) < 0);    /* gap */
    }

    /* Hook + cross word: CAT across centre, then CO down from C
     * making CO (valid) ; cross invalid refused. */
    picco_wt_init(&g, 1);
    set_rack(&g, 0, "CATXXXX");
    assert(play_word(&g, 0, "CAT", 5, 4, 0) == 10);
    set_rack(&g, 1, "OXXXXXX");
    sc = play_word(&g, 1, "CO", 5, 4, 1);           /* C old, O new */
    assert(sc == 8);   /* (C3+O1) x2: O lands on DW */
    /* Hook extension: S after CAT makes CATS. */
    set_rack(&g, 0, "SXXXXXX");
    sc = play_word(&g, 0, "CATS", 5, 4, 0);
    assert(sc == 6);
    /* Invalid cross: QI at row6 col6..7, cross col6 is T over
     * Q = TQ, not a word, even though QI itself is. */
    set_rack(&g, 1, "QIXXXXX");
    assert(play_word(&g, 1, "QI", 6, 6, 0) == -PICCO_WT_ERR_WORD);

    /* Premiums: DL/TL/DW/TW + bingo (all 7 tiles +50). */
    picco_wt_init(&g, 1);
    set_rack(&g, 0, "QUIZXXX");
    sc = play_word(&g, 0, "QUIZ", 5, 3, 0);
    /* Q on (5,3) plain 10, U(5,4) 1, I centre 1, Z(5,6) 10 = 22
     * x2 centre DW = 44 */
    assert(sc == 44);
    picco_wt_init(&g, 1);
    set_rack(&g, 0, "TRAINED");
    sc = play_word(&g, 0, "TRAINED", 5, 2, 0);
    /* T1 R1 A1 I1 N1 E1 D2 = 8, centre DW x2 = 16, bingo +50 */
    assert(sc == 66);
    assert(g.rack_n[0] == 7);

    /* Pass + exchange + scoreless end. */
    picco_wt_init(&g, 5);
    assert(picco_wt_pass(&g, 0) == 0 && g.turn == 1);
    assert(picco_wt_exchange(&g, 1, 0x03) == 0 && g.turn == 0);
    assert(g.rack_n[1] == 7);
    for (int i = 0; i < 4; i++) assert(picco_wt_pass(&g, g.turn) == 0);
    assert(g.over);
    assert(g.played == 1);
    assert(g.wins + g.losses + g.draws == 1);

    /* Rack-out end: bag empty, play last tiles, transfer. */
    picco_wt_init(&g, 1);
    g.bag_n = 0;
    set_rack(&g, 0, "CAT");
    set_rack(&g, 1, "QZ");
    sc = play_word(&g, 0, "CAT", 5, 4, 0);
    assert(sc == 10);
    assert(g.over);
    assert(g.score[0] == 10 + 20);   /* Q10+Z10 transferred */
    assert(g.score[1] == -20);
    assert(g.winner == 0 && g.wins == 1);

    /* AI: legal move from a known rack on empty board, all
     * difficulties; deterministic. */
    for (int diff = 0; diff < 3; diff++) {
        picco_wt_init(&g, 9);
        g.difficulty = (uint8_t)diff;
        g.turn = 1;
        set_rack(&g, 1, "TRAINED");
        int before = g.score[1];
        int mv = picco_wt_ai_move(&g);
        assert(mv > 0);
        assert(g.score[1] > before);
        assert(g.turn == 0);
        assert(g.last_n >= 2);
    }
    {
        picco_wt_t a, b;
        picco_wt_init(&a, 123); picco_wt_init(&b, 123);
        for (int i = 0; i < 40 && !a.over; i++) {
            assert(picco_wt_ai_move(&a) >= 0);
            assert(picco_wt_ai_move(&b) >= 0);
        }
        assert(a.score[0] == b.score[0] && a.score[1] == b.score[1]);
        assert(memcmp(a.board, b.board, sizeof(a.board)) == 0);
    }

    /* Full AI-vs-AI game terminates with a result. */
    picco_wt_init(&g, 777);
    g.difficulty = 2;
    int guard = 0;
    while (!g.over && guard++ < 300) {
        int mv = picco_wt_ai_move(&g);
        assert(mv >= 0);
    }
    assert(g.over);
    assert(g.score[0] > 0 && g.score[1] > 0);

    /* Hint finds a legal play for the human rack. */
    picco_wt_init(&g, 3);
    set_rack(&g, 0, "TRAINED");
    {
        picco_wt_place_t pl[7];
        int n = 0, hs = 0;
        assert(picco_wt_hint(&g, 0, pl, &n, &hs));
        assert(n >= 2 && hs > 0);
        assert(picco_wt_play(&g, 0, pl, n) == hs);
    }

    /* Save roundtrip mid-game + corruption rejection. */
    picco_wt_init(&g, 99);
    set_rack(&g, 0, "CATXXXX");
    assert(play_word(&g, 0, "CAT", 5, 4, 0) == 10);
    {
        uint8_t buf[PICCO_WT_SAVE_MAX];
        int len = picco_wt_pack(&g, buf, sizeof(buf));
        assert(len > 0);
        picco_wt_t h;
        memset(&h, 0, sizeof(h));
        assert(picco_wt_unpack(&h, buf, len));
        assert(h.score[0] == 10 && h.turn == 1);
        assert(memcmp(h.board, g.board, sizeof(g.board)) == 0);
        assert(memcmp(h.rack, g.rack, sizeof(g.rack)) == 0);
        assert(h.bag_n == g.bag_n);
        buf[len / 2] ^= 0xFF;
        assert(!picco_wt_unpack(&h, buf, len));
        assert(!picco_wt_unpack(&h, buf, len - 1));
    }

    printf("all wordtiles tests passed\n");
    return 0;
}
