#include "../picco_newsresume.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    /* Batch identity */
    assert(picco_news_hash(NULL) == 0);
    assert(picco_news_hash("") == 0);
    uint32_t a = picco_news_hash("Headline\n- bullet\n");
    uint32_t b = picco_news_hash("Other\n- bullet\n");
    assert(a != 0 && b != 0 && a != b);
    assert(a == picco_news_hash("Headline\n- bullet\n"));

    /* Resume: same batch returns to the article left off at */
    assert(picco_news_resume_page(a, 12, a, 25) == 12);
    assert(picco_news_resume_page(a, 0, a, 25) == 0);
    /* New batch clears the position */
    assert(picco_news_resume_page(a, 12, b, 25) == 0);
    assert(picco_news_resume_page(0, 12, a, 25) == 0);
    assert(picco_news_resume_page(a, 12, 0, 25) == 0);
    /* Clamp torn/out-of-range saves */
    assert(picco_news_resume_page(a, 99, a, 25) == 24);
    assert(picco_news_resume_page(a, -3, a, 25) == 0);
    assert(picco_news_resume_page(a, 12, a, 0) == 12);

    /* Prefetch at article 15 of 25, not before, not chained */
    assert(!picco_news_should_prefetch(13, 25, false, false)); /* art 14 */
    assert(picco_news_should_prefetch(14, 25, false, false));  /* art 15 */
    assert(picco_news_should_prefetch(17, 25, false, false));  /* art 18 */
    assert(!picco_news_should_prefetch(14, 50, false, false)); /* appended */
    assert(picco_news_should_prefetch(39, 50, false, false));  /* next round */
    assert(!picco_news_should_prefetch(14, 25, true, false));  /* pending */
    assert(!picco_news_should_prefetch(14, 25, false, true));  /* busy */
    assert(!picco_news_should_prefetch(14, 6, false, false));  /* follow-up */

    /* Append fits whole or replaces: never a silent drop */
    assert(picco_news_append_fits(8000, 8000, 32768));
    assert(!picco_news_append_fits(26000, 8000, 32768));
    assert(!picco_news_append_fits(32765, 1, 32768));

    /* Orphan rescue: finished ok reply, unseen, not the archive */
    assert(picco_news_orphan_rescue(false, true, b, a, a));
    assert(!picco_news_orphan_rescue(true, true, b, a, a));   /* in flight */
    assert(!picco_news_orphan_rescue(false, false, b, a, a)); /* failed */
    assert(!picco_news_orphan_rescue(false, true, a, a, 0));  /* on screen */
    assert(!picco_news_orphan_rescue(false, true, b, a, b));  /* consumed */
    assert(!picco_news_orphan_rescue(false, true, 0, a, 0));  /* no body */

    /* Thumbs preference clamp */
    assert(picco_news_pref_apply(0, 1) == 1);
    assert(picco_news_pref_apply(5, 1) == 5);
    assert(picco_news_pref_apply(-5, -1) == -5);
    assert(picco_news_pref_apply(2, -1) == 1);

    /* Append-fit overflow cannot wrap into a fit */
    assert(!picco_news_append_fits((size_t)-1, 1, 32768));
    assert(!picco_news_append_fits(0, (size_t)-1, 32768));

    /* UTF-8 cut never splits a sequence (e-acute 2B, CJK 3B) */
    assert(picco_news_utf8_fit("abc", 10) == 3);
    assert(picco_news_utf8_fit("abc", 2) == 2);
    assert(picco_news_utf8_fit("caf\xc3\xa9x", 4) == 3);
    assert(picco_news_utf8_fit("caf\xc3\xa9x", 5) == 5);
    assert(picco_news_utf8_fit("a\xe4\xb8\xadx", 3) == 1);
    assert(picco_news_utf8_fit("a\xe4\xb8\xadx", 4) == 4);
    assert(picco_news_utf8_fit(NULL, 4) == 0);
    assert(picco_news_utf8_fit("", 4) == 0);

    /* Corrupt pref scores/deltas clamp instead of overflowing */
    assert(picco_news_pref_apply(2147483647, 1) == 5);
    assert(picco_news_pref_apply(-2147483647, -1) == -5);

    puts("newsresume ok");
    return 0;
}
