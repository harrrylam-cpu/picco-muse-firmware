/* Host tests for picco_focus.c pure logic. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_focus.c \
 *      ../picco_focus.c -o /tmp/t && /tmp/t
 */
#include "picco_focus.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    picco_manga_order_t a, b;

    /* Night schedule: wrapping window, half-set never dims. */
    CHECK(picco_night_active(true, 22 * 60, 7 * 60, 23 * 60));
    CHECK(picco_night_active(true, 22 * 60, 7 * 60, 6 * 60 + 59));
    CHECK(!picco_night_active(true, 22 * 60, 7 * 60, 7 * 60));
    CHECK(!picco_night_active(true, 22 * 60, 7 * 60, 12 * 60));
    CHECK(picco_night_active(true, 13 * 60, 15 * 60, 14 * 60));
    CHECK(!picco_night_active(true, 13 * 60, 15 * 60, 15 * 60));
    CHECK(!picco_night_active(true, 22 * 60, 22 * 60, 22 * 60));
    CHECK(!picco_night_active(false, 22 * 60, 7 * 60, 23 * 60));
    CHECK(picco_night_active(true, -120, 7 * 60, 23 * 60));
    /* Night brightness: off stays off, dim-but-readable cap. */
    CHECK(picco_night_brightness(0) == 0);
    CHECK(picco_night_brightness(-5) == 0);
    CHECK(picco_night_brightness(10) == 10);
    CHECK(picco_night_brightness(15) == 15);
    CHECK(picco_night_brightness(80) == 15);
    CHECK(picco_night_brightness(100) == 15);

    /* Normal Vol/Ch keys still parse, earliest first. */
    CHECK(picco_manga_order_key("manga/Gantz/Vol.01 Ch.0001/001.jpg", &a));
    CHECK(a.vol_x100 == 100 && a.chap_x100 == 100);
    CHECK(picco_manga_order_key("manga/Gantz/Vol.01 Ch.0002/001.jpg", &b));
    CHECK(picco_manga_order_cmp(&a, &b) < 0);

    /* Partial keyword at end of string: no past-NUL match, no crash. */
    CHECK(picco_manga_order_key("manga/Series/Ch", &a));
    CHECK(a.chap_x100 == -1);
    CHECK(picco_manga_order_key("manga/Series/Extr", &a));
    CHECK(a.special == 0);
    CHECK(picco_manga_order_key("manga/Series/Extra Ch.1/001.jpg", &a));
    CHECK(a.special == 1);

    /* Long digit runs clamp instead of overflowing int. */
    CHECK(picco_manga_order_key(
        "manga/Series/Ch.99999999999999999999/001.jpg", &a));
    CHECK(a.chap_x100 > 0 && a.chap_x100 <= 99999999);
    CHECK(picco_manga_order_key(
        "manga/Series/Vol.99999999999999999 Ch.1/001.jpg", &a));
    CHECK(a.vol_x100 > 0 && a.vol_x100 <= 99999900);

    /* NULL-safe compare; UTF-8 series order by unsigned byte. */
    CHECK(picco_manga_order_cmp(NULL, NULL) == 0);
    CHECK(picco_manga_order_cmp(&a, NULL) > 0);
    CHECK(picco_manga_order_cmp(NULL, &a) < 0);
    CHECK(picco_manga_order_key("manga/Zoo/Ch.1/001.jpg", &a));
    CHECK(picco_manga_order_key("manga/\xc3\xa9" "clair/Ch.1/001.jpg", &b));
    CHECK(picco_manga_order_cmp(&a, &b) < 0);   /* 'Z'(0x5A) < 0xC3 */

    /* Highlight: spaceless long quote keeps prefix, not just "...". */
    {
        char out[32];
        char in[128];
        memset(in, 'x', sizeof(in) - 1);
        in[sizeof(in) - 1] = '\0';
        size_t n = picco_highlight_clean(in, out, sizeof(out));
        CHECK(n > 10);
        CHECK(strcmp(out + n - 3, "...") == 0);
    }
    /* Highlight: cap cutting a UTF-8 sequence drops the partial. */
    {
        char out[16];
        /* 10 ASCII + U+3042 (3 bytes) repeated; cap lands mid-seq. */
        const char *in = "aaaaaaaaaa\xe3\x81\x82\xe3\x81\x82"
                         "\xe3\x81\x82\xe3\x81\x82\xe3\x81\x82";
        size_t n = picco_highlight_clean(in, out, sizeof(out));
        CHECK(n == strlen(out));
        /* No trailing lead/continuation byte before the ellipsis. */
        CHECK(n >= 3 && strcmp(out + n - 3, "...") == 0);
        CHECK(((unsigned char)out[n - 4] & 0xC0) != 0x80);
        CHECK((unsigned char)out[n - 4] < 0xC0);
    }
    /* Highlight: word-boundary backoff unchanged. */
    {
        char out[24];
        picco_highlight_clean("the quick brown fox jumps over", out,
                              sizeof(out));
        CHECK(strcmp(out, "the quick brown...") == 0);
    }

    /* Highlight format: separator/newlines in fields can't break
     * the record; truncation fails instead of clipping the quote. */
    {
        char out[128];
        size_t n = picco_highlight_format("A | B\nC", 42,
                                          "quote\nwith\tlines", out,
                                          sizeof(out));
        CHECK(n == strlen(out));
        CHECK(strcmp(out, "A B C | 42% | quote with lines") == 0);
        CHECK(picco_highlight_format("Book", 42,
                                     "a very long quote that will not fit",
                                     out, 24) == 0);
        CHECK(picco_highlight_format(" | ", 42, "quote", out,
                                     sizeof(out)) == 0);
        n = picco_highlight_format("Book", -1, "quote", out, sizeof(out));
        CHECK(strcmp(out, "Book | quote") == 0);
    }
    /* Highlight clean: DEL and invalid UTF-8 don't reach the file. */
    {
        char out[64];
        picco_highlight_clean("ab\x7f\xff\xfe cd \xe3\x81", out,
                              sizeof(out));
        CHECK(strcmp(out, "ab? cd ?") == 0);
        picco_highlight_clean("valid \xe3\x81\x82 text", out, sizeof(out));
        CHECK(strcmp(out, "valid \xe3\x81\x82 text") == 0);
    }

    /* Pomodoro: corrupt state sanitizes instead of running wild. */
    {
        picco_pomo_t p = {99, -50, -3, true};
        CHECK(picco_pomo_tick(&p, 10) == 0);
        CHECK(p.phase == PICCO_POMO_IDLE && !p.running && p.cycles == 0);
        CHECK(p.remaining_s == PICCO_POMO_FOCUS_S);
        p = (picco_pomo_t){PICCO_POMO_FOCUS, 999999, 100000, true};
        CHECK(picco_pomo_tick(&p, 1) == 0);
        CHECK(p.remaining_s == PICCO_POMO_FOCUS_S - 1);
        p.remaining_s = 1;
        CHECK(picco_pomo_tick(&p, 5) == 1);
        CHECK(p.cycles == 100000);   /* saturated, not wrapped */
        CHECK(p.phase == PICCO_POMO_BREAK);
        p = (picco_pomo_t){PICCO_POMO_BREAK, -2147483647, 2, true};
        CHECK(picco_pomo_tick(&p, 1) == 2);   /* no leftover overflow */
        CHECK(p.phase == PICCO_POMO_FOCUS);
        picco_pomo_reset(&p);
        CHECK(p.cycles == 2 && p.phase == PICCO_POMO_IDLE);
        /* Short break clamps to 5 min, long break (4th) to 15. */
        p = (picco_pomo_t){PICCO_POMO_BREAK, 999999, 2, true};
        CHECK(picco_pomo_tick(&p, 1) == 0);
        CHECK(p.remaining_s == PICCO_POMO_BREAK_S - 1);
        p = (picco_pomo_t){PICCO_POMO_BREAK, 999999, 4, true};
        CHECK(picco_pomo_tick(&p, 1) == 0);
        CHECK(p.remaining_s == PICCO_POMO_LONG_BREAK_S - 1);
    }

    if (failures) {
        printf("picco_focus: %d failures\n", failures);
        return 1;
    }
    printf("picco_focus: all ok\n");
    return 0;
}
