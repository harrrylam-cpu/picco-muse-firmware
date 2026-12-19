/* Home-screen pure helpers, host-tested (tests/test_picco_home.c). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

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
