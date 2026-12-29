/* Progressive EPUB conversion state (pure, host-tested).
 *
 * A book being converted chapter by chapter keeps its text in
 * <cache>.prog and a journal in <cache>.meta; <cache>.txt only
 * ever appears once conversion is complete, so the old
 * "cache file exists = whole book" invariant still holds and a
 * partial conversion can never be served as the finished book.
 *
 * The meta journal is append-only: one "S ..." state line per
 * committed chapter (last valid line wins) and one "C <offset>"
 * line per chapter mark. A crash mid-append leaves a torn last
 * line, which the parser rejects, rolling state back one chapter;
 * the extra bytes in .prog past state.bytes are overwritten when
 * that chapter reconverts. Chapter bytes are appended to .prog
 * and flushed BEFORE the state line that commits them. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int spine_total;    /* itemrefs in the spine (0 = not parsed yet) */
    int next_spine;     /* next itemref index to convert */
    int chapters;       /* chapters committed */
    int spine_missing;  /* spine items that couldn't be read */
    int images;         /* picture pages committed (.pim count) */
    uint32_t bytes;     /* committed bytes in .prog (reader trusts only these) */
    uint32_t chars;     /* text chars committed (cap accounting) */
    uint32_t extracted; /* HTML bytes extracted so far (zip-bomb guard) */
    bool pictures_capped;
    bool manifest_capped;
    bool complete;      /* conversion finished; .txt is the book */
    int attempts;       /* interrupted background attempts at next_spine */
} picco_epub_prog_t;

/* Background auto-conversion gives up after this many interrupted
 * attempts at the same spine item (a chapter that crashes the
 * converter must not crash-loop every open); paging to the
 * converted end retries explicitly and resets the count. */
#define PICCO_EPUB_PROG_MAX_ATTEMPTS 3

static inline bool picco_epub_prog_valid(const picco_epub_prog_t *s)
{
    if (!s) return false;
    if (s->spine_total < 0 || s->spine_total > 100000) return false;
    if (s->next_spine < 0 || s->next_spine > s->spine_total) return false;
    if (s->chapters < 0 || s->chapters > 100000) return false;
    if (s->spine_missing < 0 || s->spine_missing > 100000) return false;
    if (s->images < 0 || s->images > 100000) return false;
    if (s->bytes > 64u * 1024u * 1024u) return false;
    if (s->chars > 64u * 1024u * 1024u) return false;
    if (s->attempts < 0 || s->attempts > 99) return false;
    if (s->complete && s->spine_total > 0 && s->next_spine < s->spine_total)
        return false;   /* complete means the spine ran out (or a cap cut it:
                           caps set next_spine = spine_total when finalizing) */
    return true;
}

/* One state line, newline included. Returns length or 0. */
static inline int picco_epub_prog_format(const picco_epub_prog_t *s,
                                         char *out, size_t cap)
{
    if (!s || !out || cap < 32) return 0;
    int n = snprintf(out, cap,
                     "S next=%d total=%d chapters=%d missing=%d images=%d "
                     "bytes=%lu chars=%lu extracted=%lu pcapped=%d "
                     "mcapped=%d complete=%d attempts=%d\n",
                     s->next_spine, s->spine_total, s->chapters,
                     s->spine_missing, s->images,
                     (unsigned long)s->bytes, (unsigned long)s->chars,
                     (unsigned long)s->extracted,
                     s->pictures_capped ? 1 : 0,
                     s->manifest_capped ? 1 : 0,
                     s->complete ? 1 : 0, s->attempts);
    return (n > 0 && (size_t)n < cap) ? n : 0;
}

/* Parse one complete state line (must end in '\n': a torn append
 * has no newline and is rejected, rolling back one chapter). */
static inline bool picco_epub_prog_parse(const char *line,
                                         picco_epub_prog_t *out)
{
    if (!line || !out) return false;
    size_t len = strlen(line);
    if (len < 2 || line[len - 1] != '\n') return false;
    picco_epub_prog_t s;
    memset(&s, 0, sizeof(s));
    unsigned long bytes, chars, extracted;
    int pcapped, mcapped, complete, used = 0;
    if (sscanf(line,
               "S next=%d total=%d chapters=%d missing=%d images=%d "
               "bytes=%lu chars=%lu extracted=%lu pcapped=%d "
               "mcapped=%d complete=%d attempts=%d%n",
               &s.next_spine, &s.spine_total, &s.chapters,
               &s.spine_missing, &s.images, &bytes, &chars, &extracted,
               &pcapped, &mcapped, &complete, &s.attempts, &used) != 12)
        return false;
    if (used <= 0 || (size_t)used != len - 1) return false;  /* trailing junk */
    if (bytes > 0xFFFFFFFFul || chars > 0xFFFFFFFFul ||
        extracted > 0xFFFFFFFFul)
        return false;
    if ((pcapped & ~1) || (mcapped & ~1) || (complete & ~1)) return false;
    s.bytes = (uint32_t)bytes;
    s.chars = (uint32_t)chars;
    s.extracted = (uint32_t)extracted;
    s.pictures_capped = pcapped != 0;
    s.manifest_capped = mcapped != 0;
    s.complete = complete != 0;
    if (!picco_epub_prog_valid(&s)) return false;
    *out = s;
    return true;
}

/* One chapter-mark line "C <offset>\n". */
static inline bool picco_epub_prog_parse_chap(const char *line,
                                              uint32_t *offset)
{
    if (!line || !offset) return false;
    size_t len = strlen(line);
    if (len < 4 || line[len - 1] != '\n') return false;
    unsigned long v;
    int used = 0;
    if (sscanf(line, "C %lu%n", &v, &used) != 1) return false;
    if (used <= 0 || (size_t)used != len - 1) return false;
    if (v > 64ul * 1024ul * 1024ul) return false;
    *offset = (uint32_t)v;
    return true;
}

/* Honest total while partial: scale converted bytes by spine
 * progress. Front matter is small, so early estimates run low;
 * the footer marks it with '~' and percent caps at 99 until the
 * real total lands. Never below the converted bytes. */
static inline size_t picco_epub_prog_est_total(const picco_epub_prog_t *s)
{
    if (!s || s->bytes == 0) return 0;
    if (s->complete || s->spine_total <= 0 || s->next_spine <= 0)
        return s->bytes;
    if (s->next_spine >= s->spine_total) return s->bytes;
    uint64_t est = (uint64_t)s->bytes * (uint64_t)s->spine_total /
                   (uint64_t)s->next_spine;
    if (est < s->bytes) est = s->bytes;
    /* Clamp to the 64MiB conversion cap: a huge first chapter of
     * a long spine scales past 32-bit size_t, truncating below
     * the converted bytes on device. */
    uint64_t cap = 64ull * 1024ull * 1024ull;
    if (cap < s->bytes) cap = s->bytes;
    if (est > cap) est = cap;
    return (size_t)est;
}

/* Enough converted to show the book: at least one chapter and a
 * few pages of text (or two picture pages), so tiny front-matter
 * items don't open onto a title page with nothing behind it.
 * cover_offset > 0 (resume past the converted end after a torn
 * rollback) keeps converting until the saved place is covered;
 * a saved place already inside the prefix converts nothing
 * synchronously, however close to the end it sits -- background
 * conversion extends ahead of a slow reader. */
static inline bool picco_epub_prog_initial_enough(
    const picco_epub_prog_t *s, size_t cover_offset)
{
    if (!s) return false;
    if (s->complete) return true;
    if (cover_offset > 0)
        return s->bytes > cover_offset;
    if (s->chapters < 1) return false;
    return s->chars >= 12288 || s->images >= 2 || s->bytes >= 16384;
}

/* Window base for the reader's RAM window over the cache file:
 * a little context behind the offset (previous page), the rest
 * ahead. Guarantees base <= offset < base+cap when offset < avail,
 * and base+cap <= avail + cap (window may run past avail; the
 * reader reads only avail-base bytes). */
static inline size_t picco_epub_window_base(size_t offset, size_t avail,
                                            size_t cap)
{
    if (cap == 0) return offset;
    if (avail <= cap) return 0;
    size_t back = cap / 8;
    if (back > 32768) back = 32768;
    size_t base = offset > back ? offset - back : 0;
    if (base + cap > avail) base = avail - cap;
    if (offset < base) base = offset;
    if (offset - base >= cap) base = offset > back ? offset - back : 0;
    return base;
}

/* Does the loaded window [base, base+len) serve offset with
 * comfortable margins, given avail bytes exist in the file?
 * Forward margin keeps a full page (and its picture scan) inside
 * the window; backward margin serves Prev without a reload. */
static inline bool picco_epub_window_serves(size_t base, size_t len,
                                            size_t offset, size_t avail)
{
    if (offset < base || offset >= base + len) return false;
    size_t fwd = base + len - offset;
    if (fwd < 8192 && base + len < avail) return false;
    if (offset - base < 2048 && base > 0) return false;
    return true;
}

/* Window length to keep after a load read got of want bytes into
 * the live window buffer: a full read is the new window; a
 * zero-byte failure never touched the buffer, so the old window
 * still serves; a partial read spliced new bytes over the old
 * window, so nothing may serve until a reload succeeds (len 0
 * makes window_serves false and page-text retry the load). */
static inline size_t picco_epub_window_len_after_load(size_t old_len,
                                                      size_t got,
                                                      size_t want)
{
    if (got >= want) return want;
    if (got == 0) return old_len;
    return 0;
}

/* Is the converted book known-incomplete? Missing spine items and
 * picture/manifest caps live in the meta state, but a cap finalize
 * (too large, or a partial first chapter kept whole) does not: only
 * the <cache>.trunc sidecar records it. The sidecar counts only
 * once complete -- finalize writes it before the rename, so a crash
 * in between leaves it beside a partial that may still finalize
 * whole (which removes it). Reporting a cap-truncated book as
 * untruncated let paging past its end mark it finished. */
static inline bool picco_epub_prog_truncated(const picco_epub_prog_t *s,
                                             bool complete,
                                             bool trunc_sidecar)
{
    if (complete && trunc_sidecar) return true;
    return s && (s->spine_missing > 0 || s->pictures_capped ||
                 s->manifest_capped);
}

typedef enum {
    PICCO_PAGE_ADVANCE = 0,  /* next page exists in converted text */
    PICCO_PAGE_WAIT,         /* converted end, more book still converting */
    PICCO_PAGE_END_TRUNC,    /* end of a truncated/windowed book: not finished */
    PICCO_PAGE_FINISHED,     /* turned past the real last page */
} picco_page_turn_t;

/* Turning past the last shown page: a partial conversion must
 * never read as finished (the Read deletion queue would take a
 * half-converted book), and a truncated book's end is not its
 * end either. */
static inline picco_page_turn_t picco_epub_page_turn(
    size_t offset, size_t chars_shown, size_t avail,
    bool complete, bool truncated)
{
    if (chars_shown > 0 && offset + chars_shown < avail)
        return PICCO_PAGE_ADVANCE;
    if (chars_shown == 0 && offset < avail)
        return PICCO_PAGE_ADVANCE;   /* caller guards 0; never finish on it */
    if (!complete) return PICCO_PAGE_WAIT;
    if (truncated) return PICCO_PAGE_END_TRUNC;
    return PICCO_PAGE_FINISHED;
}

#ifdef __cplusplus
}
#endif
