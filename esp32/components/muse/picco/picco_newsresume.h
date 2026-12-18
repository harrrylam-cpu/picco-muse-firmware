/* Dash News resume/history/prefetch decisions (pure, host-tested).
 * The UI owns the archive text + SD files; this header owns the
 * arithmetic: batch identity (hash), saved-page validation, and
 * when to prefetch the next doomscroll batch. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* FNV-1a over the batch/archive text: identifies which batch a
 * saved page belongs to. 0 means "no batch". */
static inline uint32_t picco_news_hash(const char *s)
{
    if (!s || !s[0]) return 0;
    uint32_t h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h ^= *p;
        h *= 16777619u;
    }
    return h ? h : 1;
}

/* Page to reopen at: the saved page only if it was saved for this
 * exact batch/archive; a new batch always starts at article 1. */
static inline int picco_news_resume_page(uint32_t saved_hash, int saved_page,
                                         uint32_t batch_hash, int total)
{
    if (!batch_hash || saved_hash != batch_hash) return 0;
    if (saved_page < 0) return 0;
    if (total > 0 && saved_page >= total) return total - 1;
    return saved_page;
}

/* Prefetch the next batch early (Harry: at article 15-18 of 25,
 * not 3 from the end) so it appends seamlessly. Fires once per
 * archive length: after appending, the remaining count is large
 * again, so it cannot chain-fetch batches Harry hasn't reached. */
static inline bool picco_news_should_prefetch(int page, int total,
                                              bool pending, bool busy)
{
    if (pending || busy) return false;
    if (total < 20) return false;          /* follow-up batches: no */
    if (page + 1 < 15) return false;       /* article 15 onwards */
    return total - (page + 1) <= 11;       /* ~10 left: fetch now */
}

/* Thumbs up/down topic preference, clamped so one topic can
 * never dominate every batch. */
static inline int picco_news_pref_apply(int score, int delta)
{
    score += delta;
    if (score > 5) return 5;
    if (score < -5) return -5;
    return score;
}

#ifdef __cplusplus
}
#endif
