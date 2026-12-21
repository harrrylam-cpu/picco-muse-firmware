/* Host tests for picco_words.c pure logic. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_words.c \
 *      ../picco_words.c -o /tmp/t && /tmp/t
 */
#include "picco_words.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* The table: at least 24 words, every category populated, texts
     * unique, short and uppercase (they render in a 3x5 pixel font). */
    CHECK(picco_words_count() >= 24);
    CHECK(picco_words_count() == PICCO_WORD_COUNT);
    {
        int per_cat[PICCO_WORD_CATS] = {0};
        for (int i = 0; i < picco_words_count(); i++) {
            const char *w = picco_words_text(i);
            int cat = picco_words_category(i);
            CHECK(w && w[0]);
            CHECK(strlen(w) >= 3 && strlen(w) <= 6);
            for (const char *p = w; *p; p++)
                CHECK(*p >= 'A' && *p <= 'Z');
            CHECK(cat >= 0 && cat < PICCO_WORD_CATS);
            if (cat >= 0 && cat < PICCO_WORD_CATS) per_cat[cat]++;
            for (int j = i + 1; j < picco_words_count(); j++)
                CHECK(strcmp(w, picco_words_text(j)) != 0);
        }
        for (int c = 0; c < PICCO_WORD_CATS; c++) {
            CHECK(per_cat[c] >= 3);   /* same-category distractors exist */
            CHECK(picco_words_category_name(c)[0]);
        }
    }
    /* Out-of-range accessors clamp instead of reading past the table. */
    CHECK(picco_words_text(-1) == picco_words_text(0));
    CHECK(picco_words_text(9999) == picco_words_text(0));
    CHECK(picco_words_category_name(-1)[0] == '\0');
    CHECK(picco_words_category_name(99)[0] == '\0');

    /* A long game: rhythm, no immediate learn repeat, quiz asks a
     * just-learned word, choices sane, stars only ever go up. */
    {
        picco_words_t g;
        picco_words_init(&g, 424242, 7);
        CHECK(g.stars == 7);           /* persisted total carried in */
        CHECK(g.mode == PICCO_WORDS_LEARN && g.round == 0 && !g.done);
        int last_learn = -1;
        int learned[2] = {-1, -1};     /* the two before a quiz */
        int stars = g.stars;
        for (int card = 0; card < 3000; card++) {
            int want_mode = (card % 3 == 2) ? PICCO_WORDS_QUIZ
                                            : PICCO_WORDS_LEARN;
            CHECK(g.mode == want_mode);
            CHECK(g.round == card);
            CHECK(g.word >= 0 && g.word < picco_words_count());
            CHECK(!g.done);
            if (g.mode == PICCO_WORDS_LEARN) {
                CHECK(g.word != last_learn);   /* never twice in a row */
                CHECK(picco_words_tap_choice(&g, 0) == PICCO_WORDS_IGNORED);
                CHECK(picco_words_tap_learn(&g));
                CHECK(g.stars == stars + 1);
                CHECK(!picco_words_tap_learn(&g));   /* no double star */
                CHECK(g.stars == stars + 1);
                last_learn = g.word;
                learned[1] = learned[0];
                learned[0] = g.word;
            } else {
                /* The quiz asks for one of the two just learned. */
                CHECK(g.word == learned[0] || g.word == learned[1]);
                /* Choices: answer present once, distractors distinct
                 * and from the answer's category. */
                CHECK(g.answer_pos >= 0 && g.answer_pos < 3);
                CHECK(g.choices[g.answer_pos] == g.word);
                CHECK(g.choices[0] != g.choices[1]);
                CHECK(g.choices[0] != g.choices[2]);
                CHECK(g.choices[1] != g.choices[2]);
                for (int i = 0; i < 3; i++) {
                    CHECK(g.choices[i] >= 0 &&
                          g.choices[i] < picco_words_count());
                    CHECK(picco_words_category(g.choices[i]) ==
                          picco_words_category(g.word));
                }
                CHECK(g.tried_mask == 0);
                CHECK(picco_words_tried_count(&g) == 0);
                /* Choice labels stay hidden until the answer is
                 * found (Harry: "gives away answers lol" -- the
                 * prompt word matched one label exactly). */
                CHECK(!picco_words_label_visible(&g));
                CHECK(!picco_words_tap_learn(&g));
                /* Wrong taps: gentle, marked, repeat tap ignored,
                 * no star lost. */
                for (int i = 0; i < 3; i++) {
                    if (i == g.answer_pos) continue;
                    CHECK(picco_words_tap_choice(&g, i) ==
                          PICCO_WORDS_WRONG);
                    CHECK(g.stars == stars);
                    CHECK(picco_words_tap_choice(&g, i) ==
                          PICCO_WORDS_IGNORED);
                }
                CHECK(picco_words_tried_count(&g) == 2);
                /* Even with both wrong ones tried, no label yet:
                 * elimination is the toddler's own work. */
                CHECK(!picco_words_label_visible(&g));
                CHECK(picco_words_tap_choice(&g, -1) ==
                      PICCO_WORDS_IGNORED);
                CHECK(picco_words_tap_choice(&g, 3) ==
                      PICCO_WORDS_IGNORED);
                /* The right one is still there, and pays a star. */
                CHECK(picco_words_tap_choice(&g, g.answer_pos) ==
                      PICCO_WORDS_CORRECT);
                CHECK(g.stars == stars + 1);
                /* Celebrate: now the labels may show (teaching). */
                CHECK(picco_words_label_visible(&g));
                CHECK(picco_words_tap_choice(&g, g.answer_pos) ==
                      PICCO_WORDS_IGNORED);
            }
            stars = g.stars;
            picco_words_next(&g);
        }
        /* 3000 cards, a star each: nothing was ever taken away. */
        CHECK(g.stars == 7 + 3000);
    }

    /* Answer position and word choice actually vary with the seed. */
    {
        int seen_pos[3] = {0};
        int seen_word[PICCO_WORD_COUNT] = {0};
        for (uint32_t seed = 1; seed <= 200; seed++) {
            picco_words_t g;
            picco_words_init(&g, seed * 2654435761u, 0);
            for (int card = 0; card < 30; card++) {
                seen_word[g.word] = 1;
                if (g.mode == PICCO_WORDS_QUIZ) seen_pos[g.answer_pos] = 1;
                if (g.mode == PICCO_WORDS_LEARN) picco_words_tap_learn(&g);
                else picco_words_tap_choice(&g, g.answer_pos);
                picco_words_next(&g);
            }
        }
        for (int i = 0; i < 3; i++) CHECK(seen_pos[i]);
        int words_seen = 0;
        for (int i = 0; i < PICCO_WORD_COUNT; i++) words_seen += seen_word[i];
        CHECK(words_seen == PICCO_WORD_COUNT);   /* every word comes up */
    }

    /* Seed 0 and negative stars are sanitised, game still deals. */
    {
        picco_words_t g;
        picco_words_init(&g, 0, -5);
        CHECK(g.stars == 0);
        CHECK(g.mode == PICCO_WORDS_LEARN);
        CHECK(picco_words_tap_learn(&g));
        picco_words_next(&g);
        CHECK(picco_words_tap_learn(&g));
        picco_words_next(&g);
        CHECK(g.mode == PICCO_WORDS_QUIZ);
        CHECK(g.choices[g.answer_pos] == g.word);
    }

    {
        /* Uninitialised (zeroed) struct: rng must not stick at 0
         * and spin in pick_learn when last_learn == 0. */
        picco_words_t g = {0};
        g.last_learn = 0;
        picco_words_next(&g);
        CHECK(g.word != 0 || g.mode == PICCO_WORDS_QUIZ);
        picco_words_init(NULL, 1, 0);
        picco_words_next(NULL);
        CHECK(!picco_words_tap_learn(NULL));
        CHECK(picco_words_tried_count(NULL) == 0);
        picco_words_init(&g, 5, 2000000000);
        CHECK(g.stars == 1000000);
    }

    /* Round wraps on the cycle: quiz rhythm survives the cap, and
     * corrupt stars/round sanitise instead of indexing backwards. */
    {
        picco_words_t g;
        picco_words_init(&g, 7, 0);
        g.round = 999997;
        picco_words_next(&g);
        CHECK(g.round == 999998 && g.mode == PICCO_WORDS_QUIZ);
        picco_words_next(&g);
        CHECK(g.round == 0 && g.mode == PICCO_WORDS_LEARN);
        picco_words_next(&g);
        CHECK(g.round == 1 && g.mode == PICCO_WORDS_LEARN);
        picco_words_next(&g);
        CHECK(g.round == 2 && g.mode == PICCO_WORDS_QUIZ);
        g.stars = -50; g.round = -9;
        picco_words_next(&g);
        CHECK(g.stars == 0 && g.round == 1);
        g.mode = PICCO_WORDS_LEARN; g.done = false; g.stars = 2000000000;
        CHECK(picco_words_tap_learn(&g));
        CHECK(g.stars == 1000000);
    }

    /* Parent-skipped learn cards never repeat immediately either:
     * last_learn only sees tapped cards, so the deal must also
     * avoid the card on screen. */
    for (uint32_t seed = 1; seed < 200; seed++) {
        picco_words_t g;
        picco_words_init(&g, seed * 2654435761u, 0);
        int first = g.word;
        picco_words_next(&g);          /* skipped, untapped */
        CHECK(g.mode == PICCO_WORDS_LEARN && g.word != first);
        picco_words_next(&g);          /* quiz */
        int quiz_word = g.word;
        picco_words_next(&g);          /* learn again */
        CHECK(g.mode == PICCO_WORDS_LEARN && g.word != quiz_word);
    }

    /* Corrupt quiz state must not wedge the card: wild answer_pos
     * made every tap wrong with all slots tried. */
    {
        picco_words_t g;
        picco_words_init(&g, 7, 0);
        g.mode = PICCO_WORDS_QUIZ; g.done = false;
        g.answer_pos = 99; g.tried_mask = ~0; g.choices[0] = -5;
        g.choices[1] = 9999; g.last_learn = 12345; g.recent[0] = -99;
        CHECK(picco_words_tap_choice(&g, 0) == PICCO_WORDS_CORRECT);
        CHECK(g.tried_mask == 0x7 || g.done);
        picco_words_next(&g);
        CHECK(g.word >= 0 && g.word < PICCO_WORD_COUNT);
    }

    /* Corrupt quiz choices: the answer slot must show the asked
     * word and all three pictures must differ, or the right
     * picture taps "wrong". */
    {
        picco_words_t g;
        picco_words_init(&g, 7, 0);
        g.mode = PICCO_WORDS_QUIZ; g.done = false;
        g.word = 0; g.answer_pos = 1; g.tried_mask = 0x7;
        g.choices[0] = 0; g.choices[1] = 1; g.choices[2] = 0;
        CHECK(picco_words_tried_count(&g) == 2);   /* answer excluded */
        CHECK(picco_words_tap_choice(&g, 0) == PICCO_WORDS_IGNORED);
        CHECK(g.choices[g.answer_pos] == g.word);
        CHECK(g.choices[0] != g.choices[1] &&
              g.choices[1] != g.choices[2] &&
              g.choices[0] != g.choices[2]);
        CHECK(picco_words_tap_choice(&g, 1) == PICCO_WORDS_CORRECT);
    }
    /* Init on a garbage struct (uninitialised reads before), and
     * a learn card with the -1 sentinel credits the shown word. */
    {
        picco_words_t g;
        memset(&g, 0xA5, sizeof(g));
        picco_words_init(&g, 7, 3);
        CHECK(g.mode == PICCO_WORDS_LEARN && g.stars == 3);
        CHECK(g.word >= 0 && g.word < PICCO_WORD_COUNT);
        g.word = -1; g.done = false;
        CHECK(picco_words_tap_learn(&g));
        CHECK(g.word == 0 && g.recent[0] == 0 && g.last_learn == 0);
    }

    if (failures) {
        printf("%d FAILURES\n", failures);
        return 1;
    }
    printf("all words tests passed\n");
    return 0;
}
