/* Host tests: keyboard input hygiene.
 * cc -Wall -Wextra -Werror test_picco_keyboard.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_keyboard.h"

int main(void)
{
    assert(picco_kb_blank(NULL));
    assert(picco_kb_blank(""));
    assert(picco_kb_blank("  \t\r\n "));
    assert(!picco_kb_blank(" a "));
    assert(!picco_kb_blank("\xe4\xb8\xad"));   /* CJK is content */

    char buf[64];
    strcpy(buf, "  hello world  ");
    assert(picco_kb_trim(buf) == 11 && strcmp(buf, "hello world") == 0);
    strcpy(buf, "   ");
    assert(picco_kb_trim(buf) == 0 && buf[0] == '\0');
    strcpy(buf, "one");
    assert(picco_kb_trim(buf) == 3 && strcmp(buf, "one") == 0);
    strcpy(buf, "\t\xe4\xb8\xad\xe6\x96\x87 ");
    assert(picco_kb_trim(buf) == 6 && strlen(buf) == 6);
    assert(picco_kb_trim(NULL) == 0);

    assert(picco_kb_has_space("a b"));
    assert(picco_kb_has_space("a\tb"));
    assert(!picco_kb_has_space("https://example.com/feed.xml"));
    assert(!picco_kb_has_space(NULL));

    char out[24];
    assert(picco_kb_subreddit("pics", out, sizeof(out)) &&
           strcmp(out, "pics") == 0);
    assert(picco_kb_subreddit("r/pics", out, sizeof(out)) &&
           strcmp(out, "pics") == 0);
    assert(picco_kb_subreddit(" /R/AskReddit/ ", out, sizeof(out)) &&
           strcmp(out, "AskReddit") == 0);
    assert(picco_kb_subreddit("a_b2", out, sizeof(out)));
    assert(picco_kb_subreddit("abcdefghijklmnopqrstu", out, sizeof(out)));
    /* Longest typed forms the parser forgives (kb_limit is 25):
     * a shorter limit truncated these into a different valid name. */
    assert(picco_kb_subreddit("/r/abcdefghijklmnopqrstu/", out, sizeof(out)) &&
           strcmp(out, "abcdefghijklmnopqrstu") == 0);
    assert(picco_kb_subreddit("r/abcdefghijklmnopqrstu/", out, sizeof(out)) &&
           strcmp(out, "abcdefghijklmnopqrstu") == 0);
    assert(!picco_kb_subreddit("a", out, sizeof(out)));          /* too short */
    assert(!picco_kb_subreddit("abcdefghijklmnopqrstuv", out, sizeof(out)));
    assert(!picco_kb_subreddit("has space", out, sizeof(out)));
    assert(!picco_kb_subreddit("dot.name", out, sizeof(out)));
    assert(!picco_kb_subreddit("r/", out, sizeof(out)));
    assert(!picco_kb_subreddit("", out, sizeof(out)));
    assert(!picco_kb_subreddit(NULL, out, sizeof(out)));
    assert(!picco_kb_subreddit("pics", out, 4));                 /* no room */
    assert(!picco_kb_subreddit("pics", NULL, 24));

    /* Draft slot: blank on another target keeps the stored draft,
     * blank on its own target clears it, text always saves. */
    assert(picco_kb_draft_on_leave(true, 3, 5) == PICCO_KB_DRAFT_KEEP);
    assert(picco_kb_draft_on_leave(true, 3, 3) == PICCO_KB_DRAFT_CLEAR);
    assert(picco_kb_draft_on_leave(false, 3, 5) == PICCO_KB_DRAFT_SAVE);
    assert(picco_kb_draft_on_leave(false, 3, 3) == PICCO_KB_DRAFT_SAVE);
    assert(picco_kb_draft_clearable(3, 3));
    assert(!picco_kb_draft_clearable(3, 5));

    puts("all keyboard tests passed");
    return 0;
}
