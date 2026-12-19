/* Home-screen pure helpers, host-tested (tests/test_picco_home.c). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Count badge on a Home tile: capped so a five-figure manga-chapter
 * count can't grow the badge left over the tile icon. */
static inline void picco_home_badge(char *out, size_t cap, int count)
{
    if (!out || cap == 0) return;
    if (count < 0) count = 0;
    if (count > 9999) snprintf(out, cap, "9999+");
    else snprintf(out, cap, "%d", count);
}

/* "About N min left" on the Continue card, same ~900 chars/min the
 * chapter-end card uses (Home used /1000+1, so the two disagreed).
 * 0 = unknown / nothing left; caller falls back to plain wording. */
static inline int picco_home_continue_mins(int left_chars)
{
    if (left_chars <= 0) return 0;
    if (left_chars > 100000000) left_chars = 100000000;
    return (left_chars + 899) / 900;
}

/* The Continue doc is gone (deleted over USB, mirror-synced away,
 * read-news cleanup) only when the card is actually mounted: with
 * the SD out every path stats missing, and forgetting the book then
 * would lose Harry's place for good. */
static inline bool picco_home_doc_gone(bool has_doc, bool sd_mounted,
                                       bool exists)
{
    return has_doc && sd_mounted && !exists;
}

/* Which shelf a Continue doc belongs to, from its path (values match
 * picco_lib_t: 0 news, 1 books, 2 manga; -1 = none of them). The
 * Continue tap lists the doc's parent folder for Back, but left
 * s_cur_lib at whatever shelf Harry visited last, so Back from a
 * manga chapter could land in a list titled "Today - News" with
 * news lane rules. Component-boundary match: "manga2" is not manga. */
static inline int picco_home_lib_for_path(const char *path)
{
    static const char *const roots[3] = {
        "/sdcard/news", "/sdcard/books", "/sdcard/manga",
    };
    if (!path) return -1;
    for (int i = 0; i < 3; i++) {
        size_t n = strlen(roots[i]);
        if (strncmp(path, roots[i], n) == 0 &&
            (path[n] == '\0' || path[n] == '/'))
            return i;
    }
    return -1;
}

/* Page argument for reopening the Continue doc: manga resumes from
 * its .mpos (written every page turn), never the NVS copy (written
 * at open/sleep only) -- after a crash mid-chapter the NVS page is
 * where the chapter started, and passing it explicitly overrode
 * the newer .mpos, sending Harry back to chapter-open page. */
static inline int picco_home_resume_page(bool doc_manga)
{
    return doc_manga ? -1 : 0;
}

/* Badge counts scanned from the card after a local add/delete (the
 * sync-built index doesn't know about either) stay in force until
 * the index itself changes; a plain refresh must not resurrect the
 * index's ghost counts over them. With no usable index the scan is
 * the only truth there is: keep it too, or every trip Home rescans
 * the whole card (8192-entry walk) just to recount an empty or
 * never-synced library. A card inserted/removed since the scan
 * invalidates it either way. */
static inline bool picco_home_counts_keep_scan(bool scanned,
                                               int64_t scan_stamp,
                                               bool scan_mounted,
                                               bool index_ok,
                                               int64_t index_stamp,
                                               bool mounted)
{
    if (!scanned || scan_mounted != mounted) return false;
    return !index_ok || scan_stamp == index_stamp;
}

/* A zero badge is noise (Dash News already hid its zero; Today /
 * Books / Manga showed a black "0" pill). Negative = unknown. */
static inline bool picco_home_badge_visible(int count)
{
    return count > 0;
}

/* "about N h left" rounded to the nearest hour: 150 min read as
 * "about 2 h" (truncation) understated it by half an hour. */
static inline int picco_home_continue_hours(int mins)
{
    if (mins <= 0) return 0;
    return (mins + 30) / 60;
}
