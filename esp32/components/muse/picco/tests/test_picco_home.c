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

    {   /* Apps = Home page 2 (Harry 2026-12-20): the Apps tile
         * leaves the Home grid, the rest close ranks in order. */
        int order[16], out[16];
        for (int i = 0; i < 16; i++) order[i] = 15 - i;
        int n = picco_home_grid_without(order, 16, 9, out);
        assert(n == 15);
        for (int i = 0; i < n; i++) assert(out[i] != 9);
        assert(out[0] == 15 && out[5] == 10 && out[6] == 8);
        assert(out[14] == 0 && out[15] == -1);
        /* Excluding something absent keeps everything. */
        assert(picco_home_grid_without(order, 16, 99, out) == 16);
        picco_home_grid_without(order, 16, 9, out);
        /* Timer pinned last (Harry 2026-12-21): 12 = HI_TIMER - 1. */
        assert(picco_home_grid_pin_last(out, 16, 12) == 15);
        assert(out[14] == 12 && out[15] == -1);
        for (int i = 0; i < 14; i++) assert(out[i] != 12);
        assert(picco_home_grid_pin_last(out, 16, 12) == 15);  /* idempotent */
        assert(picco_home_grid_pin_last(out, 16, 99) == 15);  /* absent: no-op */
        assert(picco_home_grid_pin_last(NULL, 16, 12) == 0);
        assert(picco_home_grid_without(NULL, 16, 9, out) == 0);
        assert(picco_home_grid_without(order, 0, 9, out) == 0);
    }

    /* Home <-> Apps page swipe: left = next page, right = previous,
     * horizontal and below the Control Center zone; a rightward
     * swipe from the left edge stays Back, not a page turn. */
    assert(picco_home_page_swipe(-120, 10, 200, 300) == 1);
    assert(picco_home_page_swipe(-80, 0, 20, 300) == 1);
    assert(picco_home_page_swipe(120, 10, 200, 300) == -1);
    assert(picco_home_page_swipe(120, 10, 35, 300) == 0);  /* edge Back */
    assert(picco_home_page_swipe(120, 10, 36, 300) == -1);
    assert(picco_home_page_swipe(-120, 10, 200, 79) == 0); /* CC zone */
    assert(picco_home_page_swipe(-79, 0, 200, 300) == 0);  /* too short */
    assert(picco_home_page_swipe(-100, 100, 200, 300) == 0); /* diagonal */
    assert(picco_home_page_swipe(0, -200, 200, 300) == 0); /* vertical */

    {   /* Page dots count Home as page 1. */
        int cur = 0, total = 0;
        picco_home_page_numbers(-1, 3, &cur, &total);   /* Home itself */
        assert(cur == 1 && total == 4);
        picco_home_page_numbers(0, 3, &cur, &total);    /* Apps page 1 */
        assert(cur == 2 && total == 4);
        picco_home_page_numbers(2, 3, &cur, &total);
        assert(cur == 4 && total == 4);
        picco_home_page_numbers(0, 0, &cur, &total);    /* no apps yet */
        assert(cur == 2 && total == 2);
        picco_home_page_numbers(9, 2, &cur, &total);    /* clamped */
        assert(cur == 3 && total == 3);
    }

    {   /* Stale Recent chips after Harry's 2026-12-27 removals
         * (excised 2026-12-29): persisted retired(1)/Fav-Recent(4)/
         * Ask(6)/retired(9)/Apps(10) tiles and askdash app drop;
         * stocks app maps to
         * the Home Stocks tile(22); Daily tile(23) maps to its
         * Play app; live entries keep. */
        assert(picco_recent_sanitize(1, 1, "") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(1, 4, "") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(1, 6, "") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(1, 9, "") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(1, 10, "") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "askdash") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "AskDash") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "words") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "Toddler") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "pentomino") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "cantonese") == PICCO_RECENT_KEEP);
        assert(picco_recent_sanitize(2, 0, "ttt") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "memory") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "climb") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "bubble") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "bomber") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "estates") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "reversi") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "piano") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "corners") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "slide") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "spire") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "pipe") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "flow") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "wordtiles") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "brain") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "hex") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "factory") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "street") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "court") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "packs") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "mahjong") == PICCO_RECENT_KEEP);
        assert(picco_recent_sanitize(2, 0, "headsup") == PICCO_RECENT_KEEP);
        assert(picco_recent_sanitize(2, 0, "stocks") == PICCO_RECENT_TO_STOCKS);
        assert(picco_recent_sanitize(1, 23, "") == PICCO_RECENT_TO_DAILY);
        assert(picco_recent_sanitize(1, 2, "") == PICCO_RECENT_KEEP);
        assert(picco_recent_sanitize(1, 22, "") == PICCO_RECENT_KEEP);
        assert(picco_recent_sanitize(2, 0, "daily") == PICCO_RECENT_KEEP);
        assert(picco_recent_sanitize(2, 0, "weather.json") == PICCO_RECENT_KEEP);
        assert(picco_recent_sanitize(0, 0, "") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(3, 2, "x") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, "") == PICCO_RECENT_DROP);
        assert(picco_recent_sanitize(2, 0, NULL) == PICCO_RECENT_DROP);
        assert(picco_home_tile_removed(1) && picco_home_tile_removed(9));
        assert(picco_home_tile_removed(6));
        assert(!picco_home_tile_removed(2) && !picco_home_tile_removed(22));
        assert(!picco_home_tile_removed(23));
    }

    {   /* Tile quarantine ids: canonical app/hub type where one
         * exists, stable slug otherwise, never the display label
         * (a label suspect orphaned the quarantine entry: no
         * lookup ever matched it). Continue/Sleep record no app
         * suspect: the doc itself / nothing is the risky open.
         * Tile numbers mirror enum HomeItem in picco_ui.cpp. */
        assert(picco_home_tile_qid(0) == NULL);    /* Continue */
        assert(picco_home_tile_qid(1) == NULL);    /* retired tile */
        assert(picco_home_tile_qid(9) == NULL);    /* retired tile */
        assert(picco_home_tile_qid(21) == NULL);   /* Sleep */
        assert(strcmp(picco_home_tile_qid(2), "books") == 0);
        assert(strcmp(picco_home_tile_qid(3), "manga") == 0);
        assert(strcmp(picco_home_tile_qid(5), "dashnews") == 0);
        assert(strcmp(picco_home_tile_qid(7), "pet") == 0);
        assert(strcmp(picco_home_tile_qid(8), "comics") == 0);
        assert(strcmp(picco_home_tile_qid(11), "search") == 0);
        assert(strcmp(picco_home_tile_qid(12), "reddit") == 0);
        assert(strcmp(picco_home_tile_qid(13), "askreddit") == 0);
        assert(strcmp(picco_home_tile_qid(14), "timerhub") == 0);
        assert(strcmp(picco_home_tile_qid(15), "play") == 0);
        assert(strcmp(picco_home_tile_qid(16), "weather") == 0);
        assert(strcmp(picco_home_tile_qid(17), "connect") == 0);
        assert(strcmp(picco_home_tile_qid(18), "settings") == 0);
        assert(strcmp(picco_home_tile_qid(19), "sync") == 0);
        assert(strcmp(picco_home_tile_qid(20), "updates") == 0);
        assert(strcmp(picco_home_tile_qid(22), "stocks") == 0);
        assert(strcmp(picco_home_tile_qid(23), "daily") == 0);
        assert(picco_home_tile_qid(-1) == NULL);
        assert(picco_home_tile_qid(24) == NULL);
        /* No qid carries a space or slash: labels/paths are not ids. */
        for (int t = 0; t < 24; t++) {
            const char *q = picco_home_tile_qid(t);
            if (q) assert(!strchr(q, ' ') && !strchr(q, '/'));
        }
        /* Plain-page boot resume maps to its tile so the resume
         * can quarantine-check it (Dash News=4, Comics=23,
         * Reddit=39 in enum HubPage); other pages have no tile. */
        assert(picco_home_resume_tile(4) == 5);
        assert(picco_home_resume_tile(23) == 8);
        assert(picco_home_resume_tile(39) == 12);
        assert(picco_home_resume_tile(0) == -1);
        assert(picco_home_resume_tile(1) == -1);
        /* Frozen pre-fix display-label suspects for those pages,
         * so an entry quarantined under the old label still
         * blocks auto-resume and forgives on Harry's tap. */
        assert(strcmp(picco_home_resume_legacy_qid(4),
                      "Dash News") == 0);
        assert(strcmp(picco_home_resume_legacy_qid(23),
                      "Comics") == 0);
        assert(strcmp(picco_home_resume_legacy_qid(39),
                      "Reddit") == 0);
        assert(picco_home_resume_legacy_qid(0) == NULL);
    }

    printf("all home tests passed\n");
    return 0;
}
