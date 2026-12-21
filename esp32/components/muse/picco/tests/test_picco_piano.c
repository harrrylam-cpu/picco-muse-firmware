/* Host tests for Piano Notes logic (picco_piano.h). */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "../picco_piano.h"

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); fails++; } } while (0)

int main(void)
{
    /* Note mapping: C4=60 .. B5=83, 14 white keys. */
    CHECK(PICCO_PN_LO == 60 && PICCO_PN_HI == 83);
    CHECK(picco_pn_is_black(60) == 0);          /* C */
    CHECK(picco_pn_is_black(61) == 1);          /* C# */
    CHECK(picco_pn_is_black(64) == 0);          /* E */
    CHECK(picco_pn_is_black(65) == 0);          /* F, no E# */
    CHECK(picco_pn_is_black(70) == 1);          /* A# */
    CHECK(picco_pn_is_black(71) == 0);          /* B */
    CHECK(picco_pn_is_black(72) == 0);          /* C5 */
    int whites = 0;
    for (int m = PICCO_PN_LO; m <= PICCO_PN_HI; m++)
        if (!picco_pn_is_black(m)) whites++;
    CHECK(whites == 14);
    CHECK(picco_pn_white_index(60) == 0);
    CHECK(picco_pn_white_index(61) == -1);
    CHECK(picco_pn_white_index(72) == 7);
    CHECK(picco_pn_white_index(83) == 13);

    char buf[8];
    picco_pn_name(60, buf, sizeof(buf)); CHECK(strcmp(buf, "C4") == 0);
    picco_pn_name(61, buf, sizeof(buf)); CHECK(strcmp(buf, "C#4") == 0);
    picco_pn_name(70, buf, sizeof(buf)); CHECK(strcmp(buf, "A#4") == 0);
    picco_pn_name(83, buf, sizeof(buf)); CHECK(strcmp(buf, "B5") == 0);
    picco_pn_name(59, buf, sizeof(buf)); CHECK(buf[0] == '\0');
    picco_pn_name(84, buf, sizeof(buf)); CHECK(buf[0] == '\0');

    /* Staff positions (half-spaces above bottom line). */
    CHECK(picco_pn_staff_pos(64, PICCO_PN_TREBLE) == 0);   /* E4 bottom line */
    CHECK(picco_pn_staff_pos(65, PICCO_PN_TREBLE) == 1);   /* F4 space */
    CHECK(picco_pn_staff_pos(67, PICCO_PN_TREBLE) == 2);   /* G4 line */
    CHECK(picco_pn_staff_pos(60, PICCO_PN_TREBLE) == -2);  /* middle C ledger */
    CHECK(picco_pn_staff_pos(77, PICCO_PN_TREBLE) == 8);   /* F5 top line */
    CHECK(picco_pn_staff_pos(61, PICCO_PN_TREBLE) == -2);  /* C#4 same slot */
    CHECK(picco_pn_staff_pos(43, PICCO_PN_BASS) == 0);     /* G2 bottom line */
    CHECK(picco_pn_staff_pos(55, PICCO_PN_BASS) == 7);     /* G3 top space */
    CHECK(picco_pn_staff_pos(60, PICCO_PN_BASS) == 10);    /* middle C above */
    CHECK(picco_pn_staff_pos(57, PICCO_PN_BASS) == 8);     /* A3 top line */
    CHECK(picco_pn_staff_pos(59, PICCO_PN_BASS) == 9);     /* B3 space above */

    /* Init: free mode, lesson 1, labels on. */
    picco_pn_t g;
    picco_pn_init(&g, 12345);
    CHECK(g.mode == PICCO_PN_FREE);
    CHECK(g.lesson == 0 && g.unlocked == 0);
    CHECK(g.labels == 1);
    CHECK(g.streak == 0 && g.score == 0);

    /* Lesson pools: L1 white one octave, L3 black keys only range. */
    CHECK(picco_pn_in_pool(0, 60) && picco_pn_in_pool(0, 71));
    CHECK(!picco_pn_in_pool(0, 61));            /* no sharps in L1 */
    CHECK(!picco_pn_in_pool(0, 72));            /* one octave only */
    CHECK(picco_pn_in_pool(1, 83) && !picco_pn_in_pool(1, 70));
    CHECK(picco_pn_in_pool(2, 61) && picco_pn_in_pool(2, 70));
    CHECK(picco_pn_in_pool(5, 61) && picco_pn_in_pool(5, 83));

    /* Name quiz: choices contain target once, all distinct, in pool-ish. */
    picco_pn_set_mode(&g, PICCO_PN_NAME);
    for (int i = 0; i < 200; i++) {
        CHECK(g.target >= PICCO_PN_LO && g.target <= PICCO_PN_HI);
        CHECK(picco_pn_in_pool(g.lesson, g.target));
        int seen = 0;
        for (int c = 0; c < 4; c++) {
            if (g.choices[c] == g.target) seen++;
            for (int d = c + 1; d < 4; d++)
                CHECK(g.choices[c] != g.choices[d]);
        }
        CHECK(seen == 1);
        CHECK(g.choices[g.correct_idx] == g.target);
        int prev = g.target;
        CHECK(picco_pn_answer_choice(&g, g.correct_idx) == 1);
        CHECK(g.feedback == 1);
        picco_pn_next(&g);
        CHECK(g.target != prev);                /* no immediate repeat */
        CHECK(g.feedback == 0);
    }
    CHECK(g.streak == 200);
    CHECK(g.correct == 200 && g.asked == 200);
    CHECK(g.best_streak == 200);
    CHECK(g.score > 0);
    /* 10 correct in lesson 1 unlocked lesson 2 (and beyond cap). */
    CHECK(g.unlocked >= 1);

    /* Wrong answer resets streak, feedback=2. */
    int wrong = (g.correct_idx + 1) % 4;
    CHECK(picco_pn_answer_choice(&g, wrong) == 0);
    CHECK(g.streak == 0 && g.feedback == 2);
    CHECK(g.best_streak == 200);
    picco_pn_next(&g);

    /* Double answer on same question refused. */
    CHECK(picco_pn_answer_choice(&g, g.correct_idx) == 1);
    uint32_t asked = g.asked;
    CHECK(picco_pn_answer_choice(&g, g.correct_idx) == -1);
    CHECK(g.asked == asked);
    picco_pn_next(&g);

    /* Find quiz: tap the key. */
    picco_pn_set_mode(&g, PICCO_PN_FIND);
    CHECK(picco_pn_answer_key(&g, g.target) == 1);
    picco_pn_next(&g);
    int other = g.target == 60 ? 62 : 60;
    CHECK(picco_pn_answer_key(&g, other) == 0);
    CHECK(g.tapped == other);
    picco_pn_next(&g);
    CHECK(picco_pn_answer_key(&g, 30) == -1);   /* out of range */

    /* Staff quiz: clef follows lesson (L4 treble, L5 bass). */
    g.unlocked = PICCO_PN_LESSONS - 1;
    CHECK(picco_pn_set_lesson(&g, 3) == 1);
    picco_pn_set_mode(&g, PICCO_PN_STAFF);
    CHECK(g.clef == PICCO_PN_TREBLE);
    CHECK(picco_pn_set_lesson(&g, 4) == 1);
    CHECK(g.clef == PICCO_PN_BASS);
    for (int i = 0; i < 100; i++) {
        CHECK(picco_pn_answer_key(&g, g.target) == 1);
        picco_pn_next(&g);
    }

    /* Locked lesson refused. */
    picco_pn_t g2;
    picco_pn_init(&g2, 999);
    CHECK(picco_pn_set_lesson(&g2, 3) == 0);
    CHECK(g2.lesson == 0);
    CHECK(picco_pn_set_lesson(&g2, -1) == 0);
    CHECK(picco_pn_set_lesson(&g2, PICCO_PN_LESSONS) == 0);

    /* Unlock progression: exactly at 10 correct in current lesson. */
    picco_pn_set_mode(&g2, PICCO_PN_FIND);
    for (int i = 0; i < 9; i++) {
        picco_pn_answer_key(&g2, g2.target);
        picco_pn_next(&g2);
    }
    CHECK(g2.unlocked == 0);
    picco_pn_answer_key(&g2, g2.target);
    CHECK(g2.unlocked == 1);
    CHECK(g2.just_unlocked == 1);
    picco_pn_next(&g2);
    CHECK(g2.just_unlocked == 0);

    /* Determinism: same seed, same question sequence. */
    picco_pn_t a, b;
    picco_pn_init(&a, 4242); picco_pn_init(&b, 4242);
    picco_pn_set_mode(&a, PICCO_PN_NAME);
    picco_pn_set_mode(&b, PICCO_PN_NAME);
    for (int i = 0; i < 50; i++) {
        CHECK(a.target == b.target);
        CHECK(memcmp(a.choices, b.choices, sizeof(a.choices)) == 0);
        picco_pn_answer_choice(&a, a.correct_idx);
        picco_pn_answer_choice(&b, b.correct_idx);
        picco_pn_next(&a); picco_pn_next(&b);
    }

    /* Free play tap records note, no scoring. */
    picco_pn_t f;
    picco_pn_init(&f, 7);
    CHECK(picco_pn_tap_free(&f, 66) == 1);
    CHECK(f.last == 66 && f.asked == 0);
    CHECK(picco_pn_tap_free(&f, 20) == 0);

    /* Save roundtrip + corruption rejection. */
    uint8_t save[PICCO_PN_SAVE_MAX];
    int len = picco_pn_pack(&g, save, sizeof(save));
    CHECK(len > 0 && len <= PICCO_PN_SAVE_MAX);
    picco_pn_t h;
    memset(&h, 0, sizeof(h));
    CHECK(picco_pn_unpack(&h, save, len) == 1);
    CHECK(h.mode == g.mode && h.lesson == g.lesson);
    CHECK(h.unlocked == g.unlocked && h.labels == g.labels);
    CHECK(h.score == g.score && h.streak == g.streak);
    CHECK(h.best_streak == g.best_streak);
    CHECK(h.asked == g.asked && h.correct == g.correct);
    CHECK(h.target >= PICCO_PN_LO && h.target <= PICCO_PN_HI);
    /* resume deals a fresh question, stats carry over */
    save[len / 2] ^= 0xFF;
    CHECK(picco_pn_unpack(&h, save, len) == 0);
    CHECK(picco_pn_unpack(&h, save, len - 1) == 0);
    CHECK(picco_pn_unpack(&h, save, 0) == 0);

    if (fails) { printf("%d piano failures\n", fails); return 1; }
    printf("all piano tests passed\n");
    return 0;
}
