/* Host tests for Heads Up charades pure logic (picco_headsup.h).
 * Build: cc -std=c99 -Wall -Wextra -Werror test_picco_headsup.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_headsup.h"

static int word_ok(const char *w)
{
    int n = (int)strlen(w);
    if (n < 2 || n > 16) return 0;
    for (int i = 0; i < n; i++) {
        char c = w[i];
        if (!((c >= 'A' && c <= 'Z') || c == ' ' || c == '-'))
            return 0;
    }
    return 1;
}

int main(void)
{
    picco_hu_t g, h;

    /* Categories and embedded word lists: 6 x 30, clean, unique. */
    assert(PICCO_HU_CATS == 6);
    assert(PICCO_HU_WORDS == 30);
    for (int c = 0; c < PICCO_HU_CATS; c++) {
        assert(picco_hu_cat_name(c) != NULL);
        assert(picco_hu_cat_name(c)[0]);
        for (int i = 0; i < PICCO_HU_WORDS; i++) {
            const char *w = picco_hu_word(c, i);
            assert(w != NULL && word_ok(w));
            for (int c2 = 0; c2 < PICCO_HU_CATS; c2++)
                for (int j = 0; j < PICCO_HU_WORDS; j++) {
                    if (c2 == c && j == i) continue;
                    assert(strcmp(w, picco_hu_word(c2, j)) != 0);
                }
        }
    }
    assert(picco_hu_cat_name(-1) == NULL);
    assert(picco_hu_cat_name(6) == NULL);
    assert(picco_hu_word(0, -1) == NULL);
    assert(picco_hu_word(0, 30) == NULL);
    assert(picco_hu_word(6, 0) == NULL);

    /* Defaults: animals, 2 teams, 60 seconds, idle. */
    picco_hu_init(&g, 12345);
    assert(g.phase == PICCO_HU_IDLE);
    assert(g.cat == 0 && g.teams == 2 && g.duration == 60);
    assert(g.team == 0 && g.round_no == 1);
    assert(picco_hu_current_word(&g) == NULL);
    assert(!picco_hu_got(&g) && !picco_hu_pass(&g));
    assert(!picco_hu_tick(&g, 1));

    /* Setup guards: only sane values, category reshuffles deck. */
    assert(picco_hu_set_category(&g, 3));
    assert(g.cat == 3);
    assert(!picco_hu_set_category(&g, 6));
    assert(picco_hu_set_teams(&g, 4) && g.teams == 4);
    assert(!picco_hu_set_teams(&g, 0));
    assert(!picco_hu_set_teams(&g, 5));
    assert(picco_hu_set_teams(&g, 2));
    assert(picco_hu_set_duration(&g, 30) && g.duration == 30);
    assert(picco_hu_set_duration(&g, 90) && g.duration == 90);
    assert(!picco_hu_set_duration(&g, 45));
    assert(picco_hu_set_duration(&g, 60));

    /* A round: deck draws without repeats until exhausted. */
    assert(picco_hu_start(&g));
    assert(g.phase == PICCO_HU_PLAYING);
    assert(g.time_left == 60);
    assert(picco_hu_current_word(&g) != NULL);
    assert(!picco_hu_start(&g));            /* already playing */
    assert(!picco_hu_set_category(&g, 1));  /* locked mid-round */
    int seen[PICCO_HU_WORDS] = {0};
    for (int i = 0; i < PICCO_HU_WORDS; i++) {
        int w = g.current;
        assert(w >= 0 && w < PICCO_HU_WORDS && !seen[w]);
        seen[w] = 1;
        if (i % 3 == 2) assert(picco_hu_pass(&g));
        else assert(picco_hu_got(&g));
    }
    assert(g.got == 20 && g.passed == 10);
    assert(g.hist_n == 30);
    /* Deck reshuffled: next word differs from the one just used. */
    int last = g.hist_word[g.hist_n - 1];
    assert(g.current != last);
    assert(picco_hu_got(&g));
    assert(g.got == 21);

    /* Timer: ticks down, pause freezes, zero ends the round once. */
    assert(!picco_hu_tick(&g, 59));
    assert(g.time_left == 1 && g.phase == PICCO_HU_PLAYING);
    assert(picco_hu_pause(&g));
    assert(g.phase == PICCO_HU_PAUSED);
    assert(!picco_hu_tick(&g, 10));         /* frozen */
    assert(g.time_left == 1);
    assert(!picco_hu_got(&g));              /* no scoring paused */
    assert(picco_hu_resume(&g));
    assert(picco_hu_tick(&g, 1));           /* round ends */
    assert(g.phase == PICCO_HU_DONE);
    assert(g.time_left == 0);
    assert(!picco_hu_tick(&g, 5));          /* ends only once */
    assert(!picco_hu_got(&g) && !picco_hu_pass(&g));
    /* Team 0 banked 21, turn passes to team 1, stats kept. */
    assert(g.scores[0] == 21 && g.scores[1] == 0);
    assert(g.team == 1 && g.round_no == 2);
    assert(g.rounds == 1 && g.got_total == 21 && g.pass_total == 10);
    assert(g.best_round == 21);
    assert(picco_hu_winner(&g) == 0);

    /* Next round for team 1, early end via finish. */
    assert(picco_hu_start(&g));
    assert(g.got == 0 && g.passed == 0 && g.hist_n == 0);
    assert(picco_hu_got(&g) && picco_hu_got(&g));
    assert(picco_hu_finish(&g));
    assert(g.phase == PICCO_HU_DONE && g.scores[1] == 2);
    assert(g.team == 0 && g.rounds == 2);
    assert(!picco_hu_finish(&g));
    assert(picco_hu_to_menu(&g));
    assert(g.phase == PICCO_HU_IDLE && g.scores[1] == 2);
    assert(!picco_hu_to_menu(&g));

    /* Tie and reset match (stats survive, scores do not). */
    picco_hu_init(&h, 777);
    assert(picco_hu_winner(&h) == -1);
    h.scores[0] = 5; h.scores[1] = 5;
    assert(picco_hu_winner(&h) == -1);
    h.scores[1] = 6;
    assert(picco_hu_winner(&h) == 1);
    picco_hu_reset_match(&g);
    assert(g.scores[0] == 0 && g.scores[1] == 0);
    assert(g.team == 0 && g.round_no == 1 && g.phase == PICCO_HU_IDLE);
    assert(g.rounds == 2 && g.best_round == 21);

    /* Determinism: same seed, same deck order. */
    picco_hu_t a, b;
    picco_hu_init(&a, 4242);
    picco_hu_init(&b, 4242);
    assert(picco_hu_start(&a) && picco_hu_start(&b));
    for (int i = 0; i < 10; i++) {
        assert(a.current == b.current);
        assert(picco_hu_got(&a) && picco_hu_got(&b));
    }

    /* Save roundtrip mid-round: resumes paused, exact state. */
    assert(!picco_hu_tick(&a, 17));
    uint8_t buf[PICCO_HU_SAVE_MAX];
    int len = picco_hu_pack(&a, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_HU_SAVE_MAX);
    picco_hu_t r;
    memset(&r, 0xA5, sizeof(r));
    assert(picco_hu_unpack(&r, buf, len));
    assert(r.phase == PICCO_HU_PAUSED);     /* never resumes live */
    assert(r.cat == a.cat && r.current == a.current);
    assert(r.time_left == a.time_left && r.got == a.got);
    assert(r.hist_n == a.hist_n && r.deck_pos == a.deck_pos);
    assert(memcmp(r.deck, a.deck, sizeof(a.deck)) == 0);
    assert(picco_hu_resume(&r));
    assert(picco_hu_got(&r));

    /* Corruption, truncation and forged decks are rejected. */
    uint8_t bad[PICCO_HU_SAVE_MAX];
    memcpy(bad, buf, (size_t)len);
    bad[len / 2] ^= 0xFF;
    assert(!picco_hu_unpack(&r, bad, len));
    assert(!picco_hu_unpack(&r, buf, len - 1));
    assert(!picco_hu_unpack(&r, buf, 0));
    assert(picco_hu_pack(&a, buf, 4) == 0);

    printf("all headsup tests passed\n");
    return 0;
}
