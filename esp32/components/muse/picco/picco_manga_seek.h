/* Manga slider seek arithmetic (pure, host-tested). */
#pragma once

#include <stdbool.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_MANGA_SLIDER_STEPS 40

/* Tap step 0..39 -> page, clamped. */
static inline int picco_manga_page_for_step(int step, int count)
{
    if (count <= 1) return 0;
    if (step < 0) step = 0;
    if (step >= PICCO_MANGA_SLIDER_STEPS)
        step = PICCO_MANGA_SLIDER_STEPS - 1;
    return (int)((long long)step * (count - 1) /
                 (PICCO_MANGA_SLIDER_STEPS - 1));
}

/* Jump by delta pages (Harry: -10/+10), clamped to the chapter. */
static inline int picco_manga_jump(int page, int delta, int count)
{
    if (count <= 0) return 0;
    long long t = (long long)page + delta;   /* no int overflow */
    if (t < 0) t = 0;
    if (t >= count) t = count - 1;
    return (int)t;
}

/* Reading percent for footer/toast: page 1 of 44 is 2%, not 0%
 * (the old page/(count-1) gauge formula labelled the first page
 * 0% and only reached 100% on the last). Clamped, wild-safe. */
static inline int picco_manga_pct(int page, int count)
{
    if (count <= 0) return 0;
    if (page < 0) page = 0;
    if (page >= count) page = count - 1;
    return (int)((long long)(page + 1) * 100 / count);
}

/* Same parent folder? Chapter siblings must share one: the list a
 * chapter was opened from may be Fav/Recent/Search, where the next
 * folder is a different series, not the next chapter. */
static inline bool picco_manga_same_parent(const char *a, const char *b)
{
    if (!a || !b) return false;
    const char *sa = strrchr(a, '/');
    const char *sb = strrchr(b, '/');
    if (!sa || !sb) return false;
    size_t la = (size_t)(sa - a), lb = (size_t)(sb - b);
    return la == lb && strncmp(a, b, la) == 0;
}

/* Per-series zoom key match: the key is the series folder (chapter
 * under it) or, for a shelf-level chapter, the chapter itself.
 * A bare prefix must not match a longer sibling name. */
static inline bool picco_manga_zoom_key_matches(const char *key,
                                                const char *chapter)
{
    if (!key || !key[0] || !chapter || !chapter[0]) return false;
    size_t n = strlen(key);
    return strncmp(chapter, key, n) == 0 &&
           (chapter[n] == '\0' || chapter[n] == '/');
}

#ifdef __cplusplus
}
#endif
