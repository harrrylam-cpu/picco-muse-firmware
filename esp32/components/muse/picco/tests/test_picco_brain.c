/* Host tests for Brain Training logic (picco_brain.h). */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "../picco_brain.h"

/* Answer the current question correctly, whatever type it is. */
static void answer_right(picco_brain_t *g)
{
    picco_brain_q_t *q = &g->q;
    switch (g->ex) {
    case PICCO_BRAIN_MATHS:
    case PICCO_BRAIN_STROOP:
        assert(picco_brain_answer(g, q->answer, 500) == 1);
        break;
    case PICCO_BRAIN_ODD:
        assert(picco_brain_answer(g, q->odd_pos, 500) == 1);
        break;
    case PICCO_BRAIN_MEMORY:
        while (g->phase == PICCO_BRAIN_SHOW)
            picco_brain_show_step(g);
        for (int i = 0; i < q->seq_len; i++) {
            int r = picco_brain_tap(g, q->seq[i]);
            assert(r == (i == q->seq_len - 1 ? 1 : 2));
        }
        break;
    case PICCO_BRAIN_ORDER:
        for (int want = 1; want <= 6; want++) {
            int pos = -1;
            for (int i = 0; i < 6; i++)
                if (q->tiles[i] == want) pos = i;
            assert(pos >= 0);
            int r = picco_brain_tap(g, pos);
            assert(r == (want == 6 ? 1 : 2));
        }
        break;
    case PICCO_BRAIN_REACT:
        assert(g->phase == PICCO_BRAIN_WAIT);
        picco_brain_react_go(g);
        assert(picco_brain_answer(g, q->answer, 300) == 1);
        break;
    default:
        assert(0);
    }
    assert(g->phase == PICCO_BRAIN_FEEDBACK);
    assert(g->last_correct == 1);
}

static void answer_wrong(picco_brain_t *g)
{
    picco_brain_q_t *q = &g->q;
    switch (g->ex) {
    case PICCO_BRAIN_MATHS:
    case PICCO_BRAIN_STROOP:
    case PICCO_BRAIN_REACT:
        if (g->ex == PICCO_BRAIN_REACT) picco_brain_react_go(g);
        assert(picco_brain_answer(g, (q->answer + 1) % 4, 500) == 0);
        break;
    case PICCO_BRAIN_ODD:
        assert(picco_brain_answer(g, (q->odd_pos + 1) % 6, 500) == 0);
        break;
    case PICCO_BRAIN_MEMORY:
        while (g->phase == PICCO_BRAIN_SHOW)
            picco_brain_show_step(g);
        assert(picco_brain_tap(g, (q->seq[0] + 1) % 4) == 0);
        break;
    case PICCO_BRAIN_ORDER: {
        int pos = -1;
        for (int i = 0; i < 6; i++)
            if (q->tiles[i] == 2) pos = i;
        assert(picco_brain_tap(g, pos) == 0);
        break;
    }
    default:
        assert(0);
    }
    assert(g->phase == PICCO_BRAIN_FEEDBACK);
    assert(g->last_correct == 0);
}

int main(void)
{
    picco_brain_t g, h;

    /* Generation sanity per exercise, many seeds. */
    for (int seed = 1; seed <= 60; seed++) {
        for (int ex = 0; ex < PICCO_BRAIN_EXERCISES; ex++) {
            picco_brain_init(&g);
            picco_brain_practice(&g, ex, (uint32_t)seed * 977u);
            for (int qq = 0; qq < PICCO_BRAIN_QUESTIONS; qq++) {
                picco_brain_q_t *q = &g.q;
                assert(g.ex == ex && g.q_idx == qq);
                if (ex == PICCO_BRAIN_MATHS) {
                    int want = q->op == 0 ? q->a + q->b :
                               q->op == 1 ? q->a - q->b : q->a * q->b;
                    assert(q->choices[q->answer] == want);
                    for (int i = 0; i < 4; i++)
                        for (int j = i + 1; j < 4; j++)
                            assert(q->choices[i] != q->choices[j]);
                } else if (ex == PICCO_BRAIN_MEMORY) {
                    assert(q->seq_len >= 3 && q->seq_len <= 6);
                    for (int i = 0; i < q->seq_len; i++)
                        assert(q->seq[i] < 4);
                    assert(g.phase == PICCO_BRAIN_SHOW);
                } else if (ex == PICCO_BRAIN_ODD) {
                    int same = 0;
                    for (int i = 0; i < 6; i++)
                        if (q->tiles[i] == q->base_shape) same++;
                    assert(same == 5);
                    assert(q->tiles[q->odd_pos] != q->base_shape);
                } else if (ex == PICCO_BRAIN_STROOP) {
                    assert(q->word != q->shade);   /* always a clash */
                    assert(q->answer == q->shade);
                } else if (ex == PICCO_BRAIN_ORDER) {
                    int seen = 0;
                    for (int i = 0; i < 6; i++) {
                        assert(q->tiles[i] >= 1 && q->tiles[i] <= 6);
                        seen |= 1 << q->tiles[i];
                    }
                    assert(seen == 0x7E);
                } else if (ex == PICCO_BRAIN_REACT) {
                    assert(q->wait_ms >= 700 && q->wait_ms <= 2600);
                    assert(g.phase == PICCO_BRAIN_WAIT);
                    /* Tapping early is refused, not scored. */
                    assert(picco_brain_answer(&g, q->answer, 10) == -1);
                }
                answer_right(&g);
                picco_brain_next(&g);
            }
            assert(g.mode == PICCO_BRAIN_DONE);
            assert(g.ex_score[ex] == 100);
        }
    }

    /* Wrong answers score zero; double answer refused. */
    picco_brain_init(&g);
    picco_brain_practice(&g, PICCO_BRAIN_MATHS, 42);
    answer_wrong(&g);
    assert(picco_brain_answer(&g, g.q.answer, 100) == -1);
    picco_brain_next(&g);
    assert(g.ex_score[PICCO_BRAIN_MATHS] == 0);

    /* Reaction speed scales points. */
    picco_brain_init(&g);
    picco_brain_practice(&g, PICCO_BRAIN_REACT, 7);
    picco_brain_react_go(&g);
    assert(picco_brain_answer(&g, g.q.answer, 200) == 1);
    assert(g.last_points == 20);
    picco_brain_next(&g);
    picco_brain_react_go(&g);
    assert(picco_brain_answer(&g, g.q.answer, 1400) == 1);
    assert(g.last_points == 5);
    assert(g.ex_score[PICCO_BRAIN_REACT] == 25);

    /* Daily workout: deterministic for a date, all six
     * exercises in order, rating + streak + history recorded. */
    picco_brain_init(&g);
    picco_brain_init(&h);
    picco_brain_daily(&g, 20261221u);
    picco_brain_daily(&h, 20261221u);
    for (int ex = 0; ex < PICCO_BRAIN_EXERCISES; ex++) {
        assert(g.ex == ex && h.ex == ex);
        for (int qq = 0; qq < PICCO_BRAIN_QUESTIONS; qq++) {
            assert(memcmp(&g.q, &h.q, sizeof(g.q)) == 0);
            answer_right(&g);
            answer_right(&h);
            picco_brain_next(&g);
            picco_brain_next(&h);
        }
    }
    assert(g.mode == PICCO_BRAIN_DONE);
    assert(picco_brain_total(&g) == 100);
    assert(picco_brain_age(&g) == 20);
    assert(g.streak == 1 && g.best_streak == 1);
    assert(g.last_date == 20261221u);
    assert(g.hist_n == 1 && g.hist[0].score == 100);

    /* Same day again: practice-grade, no double streak/history;
     * next day extends the streak, a gap resets it. */
    picco_brain_daily(&g, 20261221u);
    for (int i = 0; i < 30; i++) { answer_wrong(&g); picco_brain_next(&g); }
    assert(g.mode == PICCO_BRAIN_DONE);
    assert(picco_brain_total(&g) == 0);
    assert(picco_brain_age(&g) == 80);
    assert(g.streak == 1 && g.hist_n == 1);
    picco_brain_daily(&g, 20261222u);
    for (int i = 0; i < 30; i++) { answer_right(&g); picco_brain_next(&g); }
    assert(g.streak == 2 && g.hist_n == 2);
    picco_brain_daily(&g, 20261225u);      /* gap */
    for (int i = 0; i < 30; i++) { answer_right(&g); picco_brain_next(&g); }
    assert(g.streak == 1 && g.best_streak == 2 && g.hist_n == 3);

    /* Month boundary counts as consecutive. */
    picco_brain_init(&g);
    picco_brain_daily(&g, 20261231u);
    for (int i = 0; i < 30; i++) { answer_right(&g); picco_brain_next(&g); }
    picco_brain_daily(&g, 20270101u);
    for (int i = 0; i < 30; i++) { answer_right(&g); picco_brain_next(&g); }
    assert(g.streak == 2);

    /* Save roundtrip mid-workout + corruption rejection. */
    picco_brain_init(&g);
    picco_brain_daily(&g, 20261221u);
    for (int i = 0; i < 7; i++) { answer_right(&g); picco_brain_next(&g); }
    uint8_t buf[PICCO_BRAIN_SAVE_MAX];
    int len = picco_brain_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_BRAIN_SAVE_MAX);
    picco_brain_init(&h);
    assert(picco_brain_unpack(&h, buf, len));
    assert(h.mode == g.mode && h.ex == g.ex && h.q_idx == g.q_idx);
    assert(memcmp(&h.q, &g.q, sizeof(g.q)) == 0);
    assert(h.ex_score[0] == 100 && h.hist_n == g.hist_n);
    for (int i = 0; i < 23; i++) { answer_right(&h); picco_brain_next(&h); }
    assert(h.mode == PICCO_BRAIN_DONE && h.streak == 1);
    buf[len / 2] ^= 0xFF;
    assert(!picco_brain_unpack(&h, buf, len));
    assert(!picco_brain_unpack(&h, buf, len - 3));

    /* Quit to menu keeps streak/history. */
    picco_brain_init(&g);
    picco_brain_daily(&g, 20261221u);
    answer_right(&g);
    picco_brain_quit(&g);
    assert(g.mode == PICCO_BRAIN_MENU);

    printf("all brain tests passed\n");
    return 0;
}
