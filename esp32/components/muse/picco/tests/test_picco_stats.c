/* Host tests: reading-stats logic.
 * cc -Wall -Wextra -Werror test_picco_stats.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_stats.h"

int main(void)
{
    uint32_t today, total;
    today = 5; total = 100;
    picco_stats_sanitize(&today, &total);
    assert(today == 5 && total == 100);
    today = 50; total = 10;              /* torn total: today wins */
    picco_stats_sanitize(&today, &total);
    assert(today == 50 && total == 50);
    today = 0xFFFFFFFFu; total = 0xFFFFFFFFu;
    picco_stats_sanitize(&today, &total);
    assert(today == PICCO_STATS_PAGES_MAX && total == PICCO_STATS_PAGES_MAX);
    picco_stats_sanitize(NULL, &total);  /* no crash */
    assert(picco_stats_bump(0) == 1);
    assert(picco_stats_bump(PICCO_STATS_PAGES_MAX) == PICCO_STATS_PAGES_MAX);

    /* Day rollover: local days, unset clock never wipes. */
    assert(picco_stats_roll_day(20000, 20001, true));
    assert(!picco_stats_roll_day(20001, 20001, true));
    assert(!picco_stats_roll_day(20002, 20001, true));  /* clock stepped back */
    assert(!picco_stats_roll_day(20000, 20001, false)); /* pre-NTP */
    assert(!picco_stats_roll_day(20000, 0, true));
    assert(picco_stats_roll_day(0, 20001, true));       /* first run */

    char lib[16];
    const char *rest;
    int64_t epoch;
    assert(picco_stats_trash_parse("news-1766000000-Big story.txt",
                                   lib, sizeof(lib), &rest, &epoch));
    assert(strcmp(lib, "news") == 0 && epoch == 1766000000LL);
    assert(strcmp(rest, "Big story.txt") == 0);
    /* Same-second collision marker is stripped... */
    assert(picco_stats_trash_parse("news-1766000000-dup2-Big story.txt",
                                   lib, sizeof(lib), &rest, NULL));
    assert(strcmp(rest, "Big story.txt") == 0);
    /* ...but a name merely starting with dup<digits> without the
     * marker shape stays whole. */
    assert(picco_stats_trash_parse("news-1766000000-dupont.txt",
                                   lib, sizeof(lib), &rest, NULL));
    assert(strcmp(rest, "dupont.txt") == 0);
    assert(picco_stats_trash_parse("books-1766000000-Dune.epub",
                                   lib, sizeof(lib), &rest, NULL));
    assert(strcmp(lib, "books") == 0);
    /* Foreign / hostile names never restore. */
    assert(!picco_stats_trash_parse("README.txt", lib, sizeof(lib), &rest, NULL));
    assert(!picco_stats_trash_parse("..-1766000000-evil.txt",
                                    lib, sizeof(lib), &rest, NULL));
    assert(!picco_stats_trash_parse(".picco_state-1766000000-sync_key.json",
                                    lib, sizeof(lib), &rest, NULL));
    assert(!picco_stats_trash_parse("news-123-old.txt",
                                    lib, sizeof(lib), &rest, NULL));
    assert(!picco_stats_trash_parse("news-99999999999999999999-x.txt",
                                    lib, sizeof(lib), &rest, NULL));
    assert(!picco_stats_trash_parse("news-1766000000-",
                                    lib, sizeof(lib), &rest, NULL));
    assert(!picco_stats_trash_parse("news-1766000000-..",
                                    lib, sizeof(lib), &rest, NULL));
    assert(!picco_stats_trash_parse("news-1766000000-a/b.txt",
                                    lib, sizeof(lib), &rest, NULL));
    assert(!picco_stats_trash_parse(NULL, lib, sizeof(lib), &rest, NULL));
    /* Pending turns counted while NVS was unreadable merge back. */
    {
        uint32_t td = 10, tt = 100;
        int32_t dy = 20001;
        picco_stats_merge_pending(&td, &tt, &dy, 3, 3, 20001);
        assert(td == 13 && tt == 103 && dy == 20001);
        /* Pending day newer: stored "today" was yesterday's. */
        td = 10; tt = 100; dy = 20001;
        picco_stats_merge_pending(&td, &tt, &dy, 2, 5, 20002);
        assert(td == 2 && tt == 105 && dy == 20002);
        /* Unset-clock pending turns join the stored day. */
        td = 10; tt = 100; dy = 20001;
        picco_stats_merge_pending(&td, &tt, &dy, 4, 4, 0);
        assert(td == 14 && tt == 104 && dy == 20001);
        /* Saturates instead of wrapping. */
        td = PICCO_STATS_PAGES_MAX; tt = PICCO_STATS_PAGES_MAX; dy = 1;
        picco_stats_merge_pending(&td, &tt, &dy, 9, 9, 1);
        assert(td == PICCO_STATS_PAGES_MAX &&
               tt == PICCO_STATS_PAGES_MAX);
        picco_stats_merge_pending(NULL, &tt, &dy, 1, 1, 1);  /* no crash */
    }
    puts("stats ok");
    return 0;
}
