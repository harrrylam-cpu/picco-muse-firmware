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

/* A reply/archive/briefing with only whitespace is no batch at
 * all: adopting it blocked the briefing fallback, and rendering
 * it computed zero articles and indexed starts[-1]. */
static inline bool picco_news_has_text(const char *s)
{
    if (!s) return false;
    for (; *s; s++)
        if ((unsigned char)*s > ' ') return true;
    return false;
}

/* Seen-headline extraction from one reply line: cleaned headline
 * in out (markdown/bold stripped, CRLF/space trimmed, whole UTF-8
 * at the cap), false for bullets, OPTIONS/SUGGESTIONS markers and
 * fragments. Long headlines truncate instead of being skipped
 * (a skipped headline could repeat next batch). */
static inline bool picco_news_seen_headline(const char *line, size_t len,
                                            char *out, size_t cap)
{
    if (!line || !out || cap < 16) return false;
    out[0] = '\0';
    size_t a = 0, b = len;
    while (a < b && (line[a] == ' ' || line[a] == '\t')) a++;
    while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t' ||
                     line[b - 1] == '\r' || line[b - 1] == '\n' ||
                     line[b - 1] == '\0')) b--;
    while (a < b && line[a] == '#') a++;            /* markdown heading */
    while (a < b && (line[a] == ' ' || line[a] == '\t')) a++;
    if (b - a >= 4 && line[a] == '*' && line[a + 1] == '*' &&
        line[b - 2] == '*' && line[b - 1] == '*') { a += 2; b -= 2; }
    while (a < b && (line[a] == ' ' || line[a] == '\t')) a++;
    while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t')) b--;
    if (b - a < 8) return false;
    if (line[a] == '-' || line[a] == '*') return false;   /* bullet */
    static const char *const markers[2] = {"OPTIONS", "SUGGESTIONS"};
    for (int m = 0; m < 2; m++) {
        size_t wl = m == 0 ? 7 : 11;
        if (b - a < wl) continue;
        bool same = true;
        for (size_t i = 0; i < wl; i++) {
            char c = line[a + i];
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            if (c != markers[m][i]) same = false;
        }
        /* Colon/end/bold-close only: "Options trading..." is a
         * headline, not the marker. */
        if (same && (b - a == wl || line[a + wl] == ':' ||
                     line[a + wl] == '*'))
            return false;
    }
    size_t n = b - a;
    if (n >= cap) {
        /* utf8_fit needs a NUL-terminated view of the slice: the
         * byte at a+cap-1 may be mid-sequence, walk back here. */
        n = cap - 1;
        size_t i = n;
        int cont = 0;
        while (i > 0 && cont < 3 &&
               ((unsigned char)line[a + i - 1] & 0xC0) == 0x80) {
            i--; cont++;
        }
        if (i > 0) {
            unsigned char lead = (unsigned char)line[a + i - 1];
            size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                        : lead >= 0xC0 ? 2 : 1;
            if (want > 1 && (i - 1) + want > n) n = i - 1;
        }
    }
    if (n < 8) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)line[a + i];
        out[i] = c < ' ' ? ' ' : (char)c;   /* tab/control: one line */
    }
    out[n] = '\0';
    return true;
}

/* Is headline already a whole line in the seen-headlines text?
 * Cancel/partial saves record seen headlines, then the retry of
 * the same batch saved them again: duplicates burned the tail
 * exclusion budget (~25 headlines) with repeats. Case-insensitive,
 * CRLF-tolerant; a headline that is only a substring of a longer
 * line does not count. */
static inline bool picco_news_seen_contains(const char *text,
                                            const char *headline)
{
    if (!text || !headline || !headline[0]) return false;
    size_t hl = 0;
    while (headline[hl]) hl++;
    for (const char *line = text; *line;) {
        const char *nl = line;
        while (*nl && *nl != '\n') nl++;
        size_t len = (size_t)(nl - line);
        if (len && line[len - 1] == '\r') len--;
        if (len == hl) {
            bool same = true;
            for (size_t i = 0; i < hl; i++) {
                char a = line[i], b = headline[i];
                if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
                if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
                if (a != b) { same = false; break; }
            }
            if (same) return true;
        }
        line = *nl ? nl + 1 : nl;
    }
    return false;
}

#ifdef __cplusplus
}
#endif
