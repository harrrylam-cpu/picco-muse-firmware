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

    printf("all home tests passed\n");
    return 0;
}
