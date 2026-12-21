#include <stdio.h>
#include <string.h>
#include "../picco_hang.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    /* Word lists: 5 categories, sane words, no duplicates per cat. */
    CHECK(PICCO_HM_CATS == 5);
    int total = 0;
    for (int c = 0; c < PICCO_HM_CATS; c++) {
        int n = picco_hm_cat_count(c);
        CHECK(n >= 20);
        CHECK(picco_hm_cat_name(c)[0]);
        total += n;
        for (int i = 0; i < n; i++) {
            const char *w = picco_hm_word(c, i);
            int len = (int)strlen(w);
            CHECK(len >= 4 && len <= PICCO_HM_MAXLEN);
            for (int k = 0; k < len; k++)
                CHECK(w[k] >= 'A' && w[k] <= 'Z');
            for (int j = i + 1; j < n; j++)
                CHECK(strcmp(w, picco_hm_word(c, j)) != 0);
        }
    }
    CHECK(total >= 120);

    /* Daily is deterministic; endless seed picks a listed word. */
    picco_hm_t a, b;
    memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
    picco_hm_new(&a, PICCO_HM_DAILY, 20400, 0);
    picco_hm_new(&b, PICCO_HM_DAILY, 20400, 999);
    CHECK(strcmp(a.word, b.word) == 0 && a.cat == b.cat);
    CHECK(a.status == PICCO_HM_PLAYING && a.wrong == 0 && !a.guessed);
    picco_hm_new(&b, PICCO_HM_ENDLESS, 20400, 12345);
    int found = 0;
    for (int i = 0; i < picco_hm_cat_count(b.cat); i++)
        if (strcmp(b.word, picco_hm_word(b.cat, i)) == 0) found = 1;
    CHECK(found);

    /* Guess reveals every duplicate at once (BANANA: A x3, N x2). */
    picco_hm_t g;
    memset(&g, 0, sizeof(g));
    picco_hm_new_word(&g, PICCO_HM_ENDLESS, 20400, 0, "BANANA");
    CHECK(picco_hm_guess(&g, 'a') == PICCO_HM_HIT);   /* lowercase ok */
    CHECK(picco_hm_revealed(&g) == 3);
    CHECK(picco_hm_guess(&g, 'N') == PICCO_HM_HIT);
    CHECK(picco_hm_revealed(&g) == 5);
    CHECK(g.wrong == 0 && g.status == PICCO_HM_PLAYING);

    /* Repeat guess: no penalty, hit or miss. */
    CHECK(picco_hm_guess(&g, 'A') == PICCO_HM_REPEAT);
    CHECK(picco_hm_guess(&g, 'Z') == PICCO_HM_MISS);
    CHECK(g.wrong == 1);
    CHECK(picco_hm_guess(&g, 'Z') == PICCO_HM_REPEAT);
    CHECK(g.wrong == 1);
    CHECK(picco_hm_guess(&g, '1') == PICCO_HM_INVALID);
    CHECK(g.wrong == 1);
    CHECK(picco_hm_key_state(&g, 'A') == 2);
    CHECK(picco_hm_key_state(&g, 'Z') == 0);
    CHECK(picco_hm_key_state(&g, 'Q') == -1);

    /* Win: last letter, stats + streak counted once. */
    CHECK(picco_hm_guess(&g, 'B') == PICCO_HM_WIN);
    CHECK(g.status == PICCO_HM_WON);
    CHECK(g.stats.played == 1 && g.stats.wins == 1);
    CHECK(g.stats.streak == 1 && g.stats.best_streak == 1);
    CHECK(picco_hm_guess(&g, 'C') == PICCO_HM_OVER);
    CHECK(g.stats.played == 1);

    /* Lose at the wrong limit; word fully shown after. */
    picco_hm_new_word(&g, PICCO_HM_ENDLESS, 20400, 0, "MOOSE");
    const char *misses = "ABCDFGH";   /* 7 letters, none in MOOSE */
    int r = 0;
    for (int i = 0; misses[i]; i++) r = picco_hm_guess(&g, misses[i]);
    CHECK(r == PICCO_HM_LOSE);
    CHECK(g.wrong == PICCO_HM_MAX_WRONG);
    CHECK(g.status == PICCO_HM_LOST);
    CHECK(g.stats.played == 2 && g.stats.wins == 1);
    CHECK(g.stats.streak == 0 && g.stats.best_streak == 1);
    CHECK(picco_hm_guess(&g, 'M') == PICCO_HM_OVER);

    /* Hint reveals a letter and costs one wrong stage; refused
     * when it would leave no margin, and after the game ends. */
    picco_hm_new_word(&g, PICCO_HM_ENDLESS, 20400, 0, "PENGUIN");
    int before = picco_hm_revealed(&g);
    char hint = picco_hm_hint(&g);
    CHECK(hint >= 'A' && hint <= 'Z');
    CHECK(strchr(g.word, hint) != NULL);
    CHECK(picco_hm_revealed(&g) > before);
    CHECK(g.wrong == 1 && g.hints == 1);
    CHECK(picco_hm_guess(&g, hint) == PICCO_HM_REPEAT);
    /* Burn to one stage from losing: hint must refuse. */
    const char *burn = "ABCDF";       /* none in PENGUIN */
    for (int i = 0; burn[i]; i++) picco_hm_guess(&g, burn[i]);
    CHECK(g.wrong == PICCO_HM_MAX_WRONG - 1);
    CHECK(picco_hm_hint(&g) == 0);
    CHECK(g.wrong == PICCO_HM_MAX_WRONG - 1);

    /* Hint can finish the word and counts as a win. */
    picco_hm_new_word(&g, PICCO_HM_ENDLESS, 20400, 0, "IGLOO");
    picco_hm_guess(&g, 'I'); picco_hm_guess(&g, 'G');
    picco_hm_guess(&g, 'L');
    CHECK(picco_hm_hint(&g) == 'O');
    CHECK(g.status == PICCO_HM_WON);

    /* Daily stats counted once per day even if replayed in RAM. */
    picco_hm_t d;
    memset(&d, 0, sizeof(d));
    picco_hm_new_word(&d, PICCO_HM_DAILY, 20401, 0, "MAPLE");
    for (const char *p = "MAPLE"; *p; p++) picco_hm_guess(&d, *p);
    CHECK(d.stats.played == 1 && d.stats.streak == 1);
    picco_hm_new_word(&d, PICCO_HM_DAILY, 20401, 0, "MAPLE");
    for (const char *p = "MAPLE"; *p; p++) picco_hm_guess(&d, *p);
    CHECK(d.stats.played == 1);       /* same day: not double-counted */
    picco_hm_new_word(&d, PICCO_HM_DAILY, 20402, 0, "MAPLE");
    for (const char *p = "MAPLE"; *p; p++) picco_hm_guess(&d, *p);
    CHECK(d.stats.played == 2 && d.stats.streak == 2);

    /* Save roundtrip mid-game, incl. hints/wrong/stats; corrupt
     * and truncated blobs rejected. */
    picco_hm_new_word(&g, PICCO_HM_ENDLESS, 20403, 2, "OCTOPUS");
    picco_hm_guess(&g, 'O'); picco_hm_guess(&g, 'Z');
    picco_hm_hint(&g);
    uint8_t buf[PICCO_HM_SAVE_MAX];
    int len = picco_hm_pack(&g, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_HM_SAVE_MAX);
    picco_hm_t back;
    memset(&back, 0, sizeof(back));
    CHECK(picco_hm_unpack(&back, buf, len) == 1);
    CHECK(strcmp(back.word, "OCTOPUS") == 0);
    CHECK(back.guessed == g.guessed && back.wrong == g.wrong);
    CHECK(back.hints == g.hints && back.cat == g.cat);
    CHECK(back.stats.played == g.stats.played);
    CHECK(back.status == PICCO_HM_PLAYING);
    buf[len / 2] ^= 0xFF;
    CHECK(picco_hm_unpack(&back, buf, len) == 0);
    CHECK(picco_hm_unpack(&back, buf, len - 1) == 0);
    CHECK(picco_hm_pack(&g, buf, 8) < 0);

    if (fails) { printf("%d FAILS\n", fails); return 1; }
    printf("all hangman tests passed (%d words)\n", total);
    return 0;
}
