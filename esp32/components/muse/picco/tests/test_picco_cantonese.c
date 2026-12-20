/* Host tests for picco_cantonese.c pure logic. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_cantonese.c \
 *      ../picco_cantonese.c -o /tmp/t && /tmp/t
 */
#include "picco_cantonese.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

/* Answer the current quiz card right (or wrong) and continue. */
static void answer_and_next(picco_cantonese_t *s, bool right)
{
    int pos = right ? s->answer_pos : (s->answer_pos + 1) % PICCO_CAN_CHOICES;
    int r = picco_cantonese_answer(s, pos);
    CHECK(r == (right ? PICCO_CAN_CORRECT : PICCO_CAN_WRONG));
    CHECK(s->phase == PICCO_CAN_PHASE_FEEDBACK);
    picco_cantonese_next(s);
}

int main(void)
{
    /* The table: 40+ items, every category populated, English and
     * Jyutping unique (choices must never look doubly right),
     * Jyutping lowercase syllables each carrying a tone digit,
     * characters present. */
    int n = picco_cantonese_count();
    CHECK(n >= 40);
    {
        int per_cat[PICCO_CAN_CATS] = {0};
        for (int i = 0; i < n; i++) {
            const char *en = picco_cantonese_english(i);
            const char *jp = picco_cantonese_jyutping(i);
            const char *ch = picco_cantonese_chars(i);
            int cat = picco_cantonese_category(i);
            CHECK(en && en[0] && jp && jp[0] && ch && ch[0]);
            CHECK(cat >= 0 && cat < PICCO_CAN_CATS);
            if (cat >= 0 && cat < PICCO_CAN_CATS) per_cat[cat]++;
            CHECK(picco_cantonese_first_tone(i) >= 1 &&
                  picco_cantonese_first_tone(i) <= 6);
            /* Every syllable ends in a tone digit. */
            int syllables = 1;
            for (const char *p = jp; *p; p++) {
                CHECK((*p >= 'a' && *p <= 'z') || (*p >= '1' && *p <= '6') ||
                      *p == ' ');
                if (*p == ' ') {
                    syllables++;
                    CHECK(p > jp && p[-1] >= '1' && p[-1] <= '6');
                }
            }
            CHECK(jp[strlen(jp) - 1] >= '1' && jp[strlen(jp) - 1] <= '6');
            CHECK(syllables >= 1 && syllables <= 3);
            for (int j = i + 1; j < n; j++) {
                CHECK(strcmp(en, picco_cantonese_english(j)) != 0);
                CHECK(strcmp(jp, picco_cantonese_jyutping(j)) != 0);
            }
        }
        for (int c = 0; c < PICCO_CAN_CATS; c++) {
            CHECK(per_cat[c] >= 6);
            CHECK(picco_cantonese_category_name(c)[0]);
        }
    }
    /* Tone guide: six distinct examples si1..si6. */
    for (int t = 1; t <= 6; t++) {
        char want[8];
        snprintf(want, sizeof(want), "si%d", t);
        CHECK(strcmp(picco_cantonese_tone_example(t), want) == 0);
        CHECK(picco_cantonese_tone_chars(t)[0]);
        CHECK(picco_cantonese_tone_meaning(t)[0]);
        CHECK(picco_cantonese_tone_shape(t)[0]);
    }

    /* A clean lesson: 6 learn cards then 6 quiz cards covering all
     * three kinds, choices distinct and containing the answer,
     * full XP, DONE at the end. Many seeds and starts (wrap too). */
    for (uint32_t seed = 1; seed <= 40; seed++) {
        for (int start = 0; start < n; start += 7) {
            picco_cantonese_t s;
            picco_cantonese_init(&s, seed * 2654435761u, start);
            CHECK(picco_cantonese_next_start(&s) ==
                  (start + PICCO_CAN_LESSON_ITEMS) % n);
            int kinds[4] = {0};
            int cards = 0;
            while (s.phase != PICCO_CAN_PHASE_DONE) {
                CHECK(cards++ < 40);
                kinds[s.kind]++;
                if (s.kind == PICCO_CAN_LEARN) {
                    /* Next on an unanswered quiz is refused; learn
                     * advances and pays learn XP. */
                    int xp0 = s.xp;
                    picco_cantonese_next(&s);
                    CHECK(s.xp == xp0 + PICCO_CAN_XP_LEARN);
                } else {
                    CHECK(picco_cantonese_next(&s) ==
                          PICCO_CAN_PHASE_CARD);   /* answer first */
                    /* Choices: distinct, answer present. */
                    for (int i = 0; i < PICCO_CAN_CHOICES; i++)
                        for (int j = i + 1; j < PICCO_CAN_CHOICES; j++)
                            CHECK(s.choices[i] != s.choices[j]);
                    if (s.kind == PICCO_CAN_QUIZ_TONE) {
                        CHECK(s.choices[s.answer_pos] ==
                              picco_cantonese_first_tone(s.item));
                        for (int i = 0; i < PICCO_CAN_CHOICES; i++)
                            CHECK(s.choices[i] >= 1 && s.choices[i] <= 6);
                    } else {
                        CHECK(s.choices[s.answer_pos] == s.item);
                        for (int i = 0; i < PICCO_CAN_CHOICES; i++)
                            CHECK(s.choices[i] >= 0 && s.choices[i] < n);
                    }
                    answer_and_next(&s, true);
                }
            }
            CHECK(kinds[PICCO_CAN_LEARN] == PICCO_CAN_LESSON_ITEMS);
            CHECK(kinds[PICCO_CAN_QUIZ_EN2JP] == 2);
            CHECK(kinds[PICCO_CAN_QUIZ_JP2EN] == 2);
            CHECK(kinds[PICCO_CAN_QUIZ_TONE] == 2);
            CHECK(s.mastered == PICCO_CAN_LESSON_ITEMS);
            CHECK(s.xp == PICCO_CAN_LESSON_ITEMS * PICCO_CAN_XP_LEARN +
                          PICCO_CAN_LESSON_ITEMS * PICCO_CAN_XP_CORRECT);
            CHECK(picco_cantonese_progress_done(&s) ==
                  picco_cantonese_progress_total(&s));
        }
    }

    /* Misses requeue at the end, asked another way, half XP when
     * finally right; the queue grows honestly. */
    {
        picco_cantonese_t s;
        picco_cantonese_init(&s, 42, 0);
        while (s.kind == PICCO_CAN_LEARN) picco_cantonese_next(&s);
        int missed_item = s.item, missed_kind = s.kind;
        int total0 = picco_cantonese_progress_total(&s);
        answer_and_next(&s, false);
        CHECK(picco_cantonese_progress_total(&s) == total0 + 1);
        /* The requeued card is last and a different kind. */
        CHECK(s.queue_item[s.queue_len - 1] == missed_item);
        CHECK(s.queue_kind[s.queue_len - 1] != missed_kind);
        CHECK(s.queue_kind[s.queue_len - 1] != PICCO_CAN_LEARN);
        while (s.phase != PICCO_CAN_PHASE_DONE) {
            if (s.kind == PICCO_CAN_LEARN) { picco_cantonese_next(&s); continue; }
            bool is_retry = s.item == missed_item &&
                            s.queue_pos == s.queue_len - 1;
            int xp0 = s.xp;
            answer_and_next(&s, true);
            if (is_retry) CHECK(s.xp == xp0 + PICCO_CAN_XP_RETRY);
        }
        CHECK(s.mastered == PICCO_CAN_LESSON_ITEMS);
    }

    /* Always wrong: requeues cap out and the session still ends. */
    {
        picco_cantonese_t s;
        picco_cantonese_init(&s, 7, 3);
        int cards = 0;
        while (s.phase != PICCO_CAN_PHASE_DONE) {
            CHECK(cards++ < 60);
            if (s.kind == PICCO_CAN_LEARN) picco_cantonese_next(&s);
            else answer_and_next(&s, false);
        }
        CHECK(s.queue_len == 2 * PICCO_CAN_LESSON_ITEMS +
                             PICCO_CAN_LESSON_ITEMS * PICCO_CAN_MAX_REQUEUE);
        CHECK(s.xp == PICCO_CAN_LESSON_ITEMS * PICCO_CAN_XP_LEARN);
    }

    /* Answer guards: learn cards, bad slots, double answers. */
    {
        picco_cantonese_t s;
        picco_cantonese_init(&s, 0, -5);      /* seed/start clamps */
        CHECK(s.kind == PICCO_CAN_LEARN);
        CHECK(picco_cantonese_answer(&s, 0) == PICCO_CAN_IGNORED);
        while (s.kind == PICCO_CAN_LEARN) picco_cantonese_next(&s);
        CHECK(picco_cantonese_answer(&s, -1) == PICCO_CAN_IGNORED);
        CHECK(picco_cantonese_answer(&s, PICCO_CAN_CHOICES) ==
              PICCO_CAN_IGNORED);
        CHECK(picco_cantonese_answer(&s, s.answer_pos) == PICCO_CAN_CORRECT);
        CHECK(picco_cantonese_answer(&s, s.answer_pos) == PICCO_CAN_IGNORED);
    }

    /* XP + daily goal rollover with the sane-clock guard. */
    {
        picco_cantonese_progress_t p = {0};
        picco_cantonese_add_xp(&p, 30, 20261218);
        CHECK(p.xp_today == 30 && p.xp_total == 30);
        picco_cantonese_add_xp(&p, 25, 20261218);
        CHECK(p.xp_today == 55);   /* past the 50 goal, kept whole */
        CHECK(picco_cantonese_xp_today(&p, 20261219) == 0);
        picco_cantonese_add_xp(&p, 10, 20261219);   /* new day resets */
        CHECK(p.xp_today == 10 && p.xp_total == 65);
        picco_cantonese_add_xp(&p, 5, 0);           /* clock unset: same bucket */
        CHECK(p.xp_today == 15);
        picco_cantonese_add_xp(&p, 5, 20261201);    /* stepped back: no reset */
        CHECK(p.xp_today == 20 && p.xp_day == 20261201);   /* restamped, kept */
        picco_cantonese_add_xp(&p, 5, 20261202);    /* bucket unwedged */
        CHECK(p.xp_today == 5 && p.xp_day == 20261202);
        picco_cantonese_add_xp(&p, -100, 20261220); /* negative ignored */
        CHECK(p.xp_total == 80);
        /* Month/year boundary is one day, not a gap. */
        picco_cantonese_add_xp(&p, 1, 20261231);
        CHECK(p.xp_today == 1);
        picco_cantonese_add_xp(&p, 1, 20270101);
        CHECK(p.xp_today == 1);
    }

    /* Streak math: consecutive, same day, gap, unset/backwards clock. */
    {
        picco_cantonese_progress_t p = {0};
        picco_cantonese_complete_lesson(&p, 20261218);
        CHECK(p.streak == 1 && p.lessons_done == 1);
        picco_cantonese_complete_lesson(&p, 20261218);   /* same day */
        CHECK(p.streak == 1 && p.lessons_done == 2);
        picco_cantonese_complete_lesson(&p, 20261219);
        CHECK(p.streak == 2);
        CHECK(picco_cantonese_effective_streak(&p, 20261220) == 2);
        CHECK(picco_cantonese_effective_streak(&p, 20261221) == 0);
        picco_cantonese_complete_lesson(&p, 20261225);   /* gap restarts */
        CHECK(p.streak == 1);
        picco_cantonese_complete_lesson(&p, 0);          /* no clock */
        CHECK(p.streak == 1 && p.last_day == 20261225);
        picco_cantonese_complete_lesson(&p, 20261220);   /* stepped back */
        CHECK(p.streak == 1 && p.last_day == 20261220);   /* restamped, kept */
        CHECK(picco_cantonese_effective_streak(&p, 0) == 1);
        /* Dec 31 -> Jan 1 is consecutive. */
        picco_cantonese_progress_t q = {0};
        picco_cantonese_complete_lesson(&q, 20261231);
        picco_cantonese_complete_lesson(&q, 20270101);
        CHECK(q.streak == 2);
        /* Stepped-back clock: streak display keeps, doesn't zero. */
        CHECK(picco_cantonese_effective_streak(&q, 20261201) == 2);
        /* Far-future stamp (fast clock): restamped, streak kept,
         * and tomorrow counts again instead of freezing. */
        picco_cantonese_progress_t r2 = {0};
        r2.streak = 5; r2.last_day = 20270115;
        picco_cantonese_complete_lesson(&r2, 20261219);
        CHECK(r2.streak == 5 && r2.last_day == 20261219);
        picco_cantonese_complete_lesson(&r2, 20261220);
        CHECK(r2.streak == 6);
        /* Impossible dates are not sane stamps (Feb 31, Apr 31);
         * Feb 29 counts only in leap years. */
        picco_cantonese_progress_t r = {0};
        picco_cantonese_complete_lesson(&r, 20260231);
        CHECK(r.streak == 0 && r.last_day == 0);
        picco_cantonese_complete_lesson(&r, 20260431);
        CHECK(r.last_day == 0);
        picco_cantonese_complete_lesson(&r, 20260229);   /* 2026: no */
        CHECK(r.last_day == 0);
        picco_cantonese_complete_lesson(&r, 20280229);   /* 2028: yes */
        CHECK(r.last_day == 20280229);
        /* Future xp_day (stepped back): bucket kept, like add_xp. */
        picco_cantonese_progress_t s2 = {0};
        picco_cantonese_add_xp(&s2, 20, 20261219);
        CHECK(picco_cantonese_xp_today(&s2, 20261201) == 20);
    }

    {
        /* Corrupt counters saturate instead of wrapping. */
        picco_cantonese_progress_t p = {0};
        p.xp_today = 2000000000; p.xp_total = 2000000000;
        p.streak = 2000000000; p.lessons_done = 2000000000;
        p.last_day = 20261218;
        picco_cantonese_add_xp(&p, 50, 20261218);
        CHECK(p.xp_today > 0 && p.xp_total > 0);
        picco_cantonese_complete_lesson(&p, 20261219);
        CHECK(p.streak > 0 && p.lessons_done > 0);
        CHECK(picco_cantonese_effective_streak(&p, 20261219) == 36500);
        picco_cantonese_add_xp(NULL, 10, 20261219);
        picco_cantonese_complete_lesson(NULL, 20261219);
        CHECK(picco_cantonese_xp_today(NULL, 20261219) == 0);
        CHECK(picco_cantonese_progress_done(NULL) == 0);
        CHECK(picco_cantonese_progress_total(NULL) == 0);
    }

    /* Corrupt progress clamps to the caps (goal-bar overflow), and
     * corrupt session state ends/sanitises instead of wrapping. */
    {
        picco_cantonese_progress_t p = {0};
        p.xp_today = 2000000000; p.xp_day = 20261219;
        CHECK(picco_cantonese_xp_today(&p, 20261219) == 10000000);
        picco_cantonese_add_xp(&p, 50, 20261219);
        CHECK(p.xp_today == 10000000);
        /* Near-cap XP clamps after the add, never overshoots. */
        p.xp_today = 9999990; p.xp_total = 99999990; p.xp_day = 20261219;
        picco_cantonese_add_xp(&p, 50, 20261219);
        CHECK(p.xp_today == 10000000 && p.xp_total == 100000000);
        p.streak = 2000000000; p.lessons_done = 2000000000;
        p.last_day = 20261218;
        picco_cantonese_complete_lesson(&p, 20261219);
        CHECK(p.streak == 36500 && p.lessons_done == 1000000);

        picco_cantonese_t s;
        picco_cantonese_init(&s, 3, 0);
        s.queue_pos = 2000000000;
        CHECK(picco_cantonese_next(&s) == PICCO_CAN_PHASE_DONE);
        picco_cantonese_init(&s, 3, 0);
        s.phase = 99;
        CHECK(picco_cantonese_next(&s) == PICCO_CAN_PHASE_DONE);
        /* Corrupt kind in the queue asks a plain EN->JP question. */
        picco_cantonese_init(&s, 3, 0);
        s.queue_kind[6] = 99;
        for (int i = 0; i < 6; i++) picco_cantonese_next(&s);
        CHECK(s.kind == PICCO_CAN_QUIZ_EN2JP);
        CHECK(s.choices[s.answer_pos] == s.item);
        /* Item not in the lesson: wrong answer must not touch
         * slot 0's missed count or overflow mastered. */
        s.item = (s.items[0] + 25) % picco_cantonese_count();
        s.mastered = 2000000000; s.xp = 2000000000;
        int wrong = (s.answer_pos + 1) % PICCO_CAN_CHOICES;
        CHECK(picco_cantonese_answer(&s, wrong) == PICCO_CAN_WRONG);
        CHECK(s.missed[0] == 0);
        CHECK(s.mastered <= PICCO_CAN_LESSON_ITEMS && s.xp <= 100000);
    }

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("all cantonese tests passed (%d items)\n", n);
    return 0;
}
