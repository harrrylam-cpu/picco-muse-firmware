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

/* Display page for a saved place against the pages present now.
 * Opening a chapter while sync is partial (or pages are temporarily
 * missing) left the saved page past the current count: the old
 * clamp-to-last then persisted on open and wiped the real place,
 * same bug the book reader had. Clamp the display to the last
 * present page and set *preserve_saved so the caller does not
 * overwrite the stored place (or mark the chapter finished on the
 * clamped page); once the missing pages land, resume is exact. */
static inline int picco_manga_resume_page(int saved, int count,
                                          bool *preserve_saved)
{
    if (preserve_saved) *preserve_saved = false;
    if (count <= 0 || saved <= 0) return 0;
    if (saved < count) return saved;
    if (preserve_saved) *preserve_saved = true;
    return count - 1;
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
    int pct = (int)((long long)(page + 1) * 100 / count);
    return pct < 1 ? 1 : pct;   /* first page of 1000 is not 0% */
}

/* Same parent folder? Chapter siblings must share one: the list a
 * chapter was opened from may be Fav/Recent/Search, where the next
 * folder is a different series, not the next chapter. */
static inline bool picco_manga_same_parent(const char *a, const char *b)
{
    if (!a || !b) return false;
    /* Trailing slashes don't change the folder. */
    size_t na = strlen(a), nb = strlen(b);
    while (na > 1 && a[na - 1] == '/') na--;
    while (nb > 1 && b[nb - 1] == '/') nb--;
    const char *sa = NULL, *sb = NULL;
    for (size_t i = 0; i < na; i++) if (a[i] == '/') sa = a + i;
    for (size_t i = 0; i < nb; i++) if (b[i] == '/') sb = b + i;
    if (!sa || !sb) return false;
    size_t la = (size_t)(sa - a), lb = (size_t)(sb - b);
    if (la != lb || strncmp(a, b, la) != 0) return false;
    /* Shelf-level chapters are not siblings: their parent is the
     * shelf itself, so "next chapter" jumped to a different series. */
    if ((la == 13 && strncmp(a, "/sdcard/manga", 13) == 0) ||
        (la == 13 && strncmp(a, "/sdcard/books", 13) == 0) ||
        (la == 5 && (strncmp(a, "manga", 5) == 0 ||
                     strncmp(a, "books", 5) == 0)))
        return false;
    return true;
}

/* Per-series zoom key match: the key is the series folder (chapter
 * under it) or, for a shelf-level chapter, the chapter itself.
 * A bare prefix must not match a longer sibling name. */
static inline bool picco_manga_zoom_key_matches(const char *key,
                                                const char *chapter)
{
    if (!key || !key[0] || !chapter || !chapter[0]) return false;
    size_t n = strlen(key);
    while (n > 1 && key[n - 1] == '/') n--;   /* trailing slash forgiven */
    /* A shelf/root key (stale zoom.txt, hand edit) would zoom every
     * series; the writer only ever stores a series folder or a
     * shelf-level chapter itself. */
    if ((n == 7 && strncmp(key, "/sdcard", 7) == 0) ||
        (n == 13 && (strncmp(key, "/sdcard/manga", 13) == 0 ||
                     strncmp(key, "/sdcard/books", 13) == 0)) ||
        (n == 5 && (strncmp(key, "manga", 5) == 0 ||
                    strncmp(key, "books", 5) == 0)))
        return false;
    return strncmp(chapter, key, n) == 0 &&
           (chapter[n] == '\0' || chapter[n] == '/');
}

/* A zoom render failure drops (and forgets) the per-series zoom
 * only when the fit retry renders: then zoom really was the
 * problem. A corrupt page failing both must not erase the zoom
 * preference Harry set for the series. */
static inline bool picco_manga_zoom_drop_on_fit(bool zoom_failed,
                                                bool fit_ok)
{
    return zoom_failed && fit_ok;
}

#ifdef __cplusplus
}
#endif
