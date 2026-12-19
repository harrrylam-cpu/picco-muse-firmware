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

/* Prefetched batch append: only if it fits whole (with the blank-line
 * joiner + NUL). Overflow must replace, never silently drop the new
 * batch (Harry 2026-12-18: fetched ~50 s, then nothing). */
static inline bool picco_news_append_fits(size_t used, size_t add, size_t cap)
{
    if (cap < 4 || used >= cap || add >= cap) return false;
    return used + add + 3 < cap;   /* no overflow: both < cap */
}

/* Largest cut <= max that does not split a UTF-8 sequence in s
 * (headline/option/suggestion copies: a split sequence renders as
 * tofu and poisons the follow-up prompt). Invalid bytes are left
 * alone; textnorm downstream handles them. */
static inline size_t picco_news_utf8_fit(const char *s, size_t max)
{
    if (!s) return 0;
    size_t len = 0;
    while (len < max && s[len]) len++;
    if (len < max || !s[len]) return len;   /* whole string fits */
    /* Walk back over continuation bytes to the lead byte. */
    size_t i = len;
    int cont = 0;
    while (i > 0 && cont < 3 &&
           ((unsigned char)s[i - 1] & 0xC0) == 0x80) { i--; cont++; }
    if (i == 0) return len;
    unsigned char lead = (unsigned char)s[i - 1];
    size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    if (want == 1) return len;              /* ASCII / invalid lead */
    return (i - 1) + want > len ? i - 1 : len;
}

/* Orphaned-reply rescue: a finished, successful live reply whose body
 * is neither the archive on screen nor a body already consumed must
 * be adopted, even if the expect/append flags were cleared by an
 * overlapping tap while the turn was in flight. The seen hash makes
 * it fire once per body, so Back to an old batch never re-adopts. */
static inline bool picco_news_orphan_rescue(bool busy, bool ok,
                                            uint32_t body_hash,
                                            uint32_t archive_hash,
                                            uint32_t seen_hash)
{
    if (busy || !ok || !body_hash) return false;
    return body_hash != archive_hash && body_hash != seen_hash;
}

/* Thumbs up/down topic preference, clamped so one topic can
 * never dominate every batch. */
static inline int picco_news_pref_apply(int score, int delta)
{
    if (delta > 5) delta = 5;
    if (delta < -5) delta = -5;
    if (score > 5) score = 5;
    if (score < -5) score = -5;
    score += delta;
    if (score > 5) return 5;
    if (score < -5) return -5;
    return score;
}

#ifdef __cplusplus
}
#endif
