/* Host tests: Home-screen helpers.
 * cc -Wall -Wextra -Werror test_picco_home.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_home.h"

int main(void)
{
    char buf[16];
    picco_home_badge(buf, sizeof(buf), 0);
    assert(strcmp(buf, "0") == 0);
    picco_home_badge(buf, sizeof(buf), 3079);
    assert(strcmp(buf, "3079") == 0);
    picco_home_badge(buf, sizeof(buf), 9999);
    assert(strcmp(buf, "9999") == 0);
    picco_home_badge(buf, sizeof(buf), 10000);
    assert(strcmp(buf, "9999+") == 0);
    picco_home_badge(buf, sizeof(buf), 123456);
    assert(strcmp(buf, "9999+") == 0);
    picco_home_badge(buf, sizeof(buf), -5);
    assert(strcmp(buf, "0") == 0);
    picco_home_badge(NULL, 0, 5);          /* no crash */
    buf[0] = 'x';
    picco_home_badge(buf, 0, 5);
    assert(buf[0] == 'x');

    assert(picco_home_continue_mins(-1) == 0);
    assert(picco_home_continue_mins(0) == 0);
    assert(picco_home_continue_mins(1) == 1);
    assert(picco_home_continue_mins(900) == 1);
    assert(picco_home_continue_mins(901) == 2);
    assert(picco_home_continue_mins(900 * 60) == 60);
    assert(picco_home_continue_mins(2000000000) == (100000000 + 899) / 900);

    assert(picco_home_doc_gone(true, true, false));
    assert(!picco_home_doc_gone(true, true, true));
    assert(!picco_home_doc_gone(true, false, false));  /* SD out: keep */
    assert(!picco_home_doc_gone(false, true, false));

    assert(picco_home_lib_for_path("/sdcard/news/a.txt") == 0);
    assert(picco_home_lib_for_path("/sdcard/books/A/b.epub") == 1);
    assert(picco_home_lib_for_path("/sdcard/manga/Gantz/Ch 1") == 2);
    assert(picco_home_lib_for_path("/sdcard/manga") == 2);
    assert(picco_home_lib_for_path("/sdcard/manga2/Ch 1") == -1);
    assert(picco_home_lib_for_path("/sdcard/bookshelf/b.epub") == -1);
    assert(picco_home_lib_for_path("/sdcard/comics/xkcd/1.png") == -1);
    assert(picco_home_lib_for_path("") == -1);
    assert(picco_home_lib_for_path(NULL) == -1);

    assert(picco_home_resume_page(true) == -1);   /* .mpos wins */
    assert(picco_home_resume_page(false) == 0);

    assert(picco_home_counts_keep_scan(true, 42, true, true, 42, true));
    assert(!picco_home_counts_keep_scan(true, 42, true, true, 43, true));
    assert(!picco_home_counts_keep_scan(false, 42, true, true, 42, true));
    /* no index: the scan stands, no rescan every trip Home */
    assert(picco_home_counts_keep_scan(true, 0, true, false, 0, true));
    assert(picco_home_counts_keep_scan(true, 0, false, false, 0, false));
    /* card inserted/removed since the scan invalidates it */
    assert(!picco_home_counts_keep_scan(true, 0, false, false, 0, true));
    assert(!picco_home_counts_keep_scan(true, 42, true, true, 42, false));

    assert(!picco_home_badge_visible(0));
    assert(!picco_home_badge_visible(-1));
    assert(picco_home_badge_visible(1));

    assert(picco_home_continue_hours(0) == 0);
    assert(picco_home_continue_hours(120) == 2);
    assert(picco_home_continue_hours(149) == 2);
    assert(picco_home_continue_hours(150) == 3);   /* nearest, not floor */
    assert(picco_home_continue_hours(600) == 10);

    {   /* most-used order: stable, canonical on ties/fresh */
        uint16_t c[5] = {0, 0, 0, 0, 0};
        int o[5];
        picco_home_most_used_order(c, 5, o);
        assert(o[0] == 0 && o[1] == 1 && o[4] == 4);
        c[2] = 9; c[0] = 3; c[4] = 9;
        picco_home_most_used_order(c, 5, o);
        assert(o[0] == 2 && o[1] == 4 && o[2] == 0);
        assert(o[3] == 1 && o[4] == 3);
        picco_home_most_used_order(NULL, 5, o);   /* no crash */
        picco_home_most_used_order(c, 0, o);
    }
    assert(picco_badge_kind(3, true) == PICCO_BADGE_PILL);
    assert(picco_badge_kind(0, true) == PICCO_BADGE_DOT);
    assert(picco_badge_kind(0, false) == PICCO_BADGE_NONE);
    assert(picco_badge_kind(-1, false) == PICCO_BADGE_NONE);

    assert(picco_edge_back(0, 120, 10));
    assert(picco_edge_back(35, 80, 0));
    assert(!picco_edge_back(36, 120, 0));    /* not the edge */
    assert(!picco_edge_back(10, 79, 0));     /* too short */
    assert(!picco_edge_back(10, 100, 100));  /* diagonal */
    assert(!picco_edge_back(10, -120, 0));   /* leftward */

    assert(picco_pull_refresh(200, 10, 160, true));
    assert(!picco_pull_refresh(200, 10, 160, false)); /* mid-list */
    assert(!picco_pull_refresh(40, 10, 160, true));   /* CC zone */
    assert(!picco_pull_refresh(200, 10, 100, true));  /* short */
    assert(!picco_pull_refresh(200, 200, 160, true)); /* diagonal */

    /* Empty shelves hide only on a scanned zero, mounted card. */
    assert(!picco_home_shelf_visible(0, true, true));
    assert(picco_home_shelf_visible(3, true, true));
    assert(picco_home_shelf_visible(0, false, true));   /* unknown */
    assert(picco_home_shelf_visible(0, true, false));   /* card out */

    {   /* Dash picks: unread pins News, time of day, 4 distinct */
        int p[4];
        picco_home_dash_picks(8, 5, p);
        assert(p[0] == 4 && p[1] == 15);
        picco_home_dash_picks(8, 0, p);
        assert(p[0] == 15 && p[1] == 4);
        picco_home_dash_picks(20, 0, p);
        assert(p[0] == 2 && p[3] == 14);
        picco_home_dash_picks(2, 3, p);
        assert(p[0] == 4 && p[1] == 14);
        picco_home_dash_picks(-1, 0, p);
        assert(p[0] == 2);
        for (int h = -2; h < 26; h++)
            for (int u = 0; u < 2; u++) {
                picco_home_dash_picks(h, u, p);
                for (int i = 0; i < 4; i++) {
                    assert(p[i] >= 0 && p[i] < 16);
                    for (int j = i + 1; j < 4; j++)
                        assert(p[i] != p[j]);
                }
            }
    }

    printf("all home tests passed\n");
    return 0;
}
