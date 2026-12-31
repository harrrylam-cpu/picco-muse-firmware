/*
 * BOOX Picco — simple Reddit-style doomscroll (Harry, despite the
 * feature freeze: keep it simple, stability first). Reddit's API is
 * closed to new apps, so both tiles read the Lemmy equivalents on
 * lemmy.world (AskLemmy for AskReddit, c/pics for r/pics) — the
 * same keyless API the lock card already uses. Manual open only:
 * heavy-gated in the UI, no background fetch, last good JSON cached
 * on the card so it still opens offline.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_REDDIT_MAX_POSTS 32   /* sliding window, endless via
                                       * cursor; byte-capped table
                                       * <=96K static (boss bar) */
enum { PICCO_REDDIT_ASK = 0, PICCO_REDDIT_PICS = 1 };

#define PICCO_REDDIT_MAX_COMMENTS 32  /* per fetch batch (Harry: 8 was
                                       * too few; device loops offset
                                       * batches on old Code.gs) */
#define PICCO_REDDIT_TOP_CACHE 4      /* per-post cached top comments */
/* Hung-worker abandonment (gen bumped, replacement spawned):
 * the stale worker must apply nothing to shared state, and the
 * detail arena is freed only when no worker at all is alive. */
static inline bool picco_reddit_gen_current(int job_gen, int cur_gen)
{
    return job_gen == cur_gen;
}
/* Reachable hung-worker watchdog: worker budget is 140 s, so
 * busy at 175 s means hung in TLS past every deadline. The
 * check must run where busy is observed (hub tick), not only
 * inside start, whose callers all busy-guard first. */
static inline bool picco_reddit_busy_hung(bool busy,
                                          int64_t started_us,
                                          int64_t now_us)
{
    return busy && now_us - started_us >= 175000000LL;
}
/* Read-lane load claim: reddit_is_read reaches the loader from
 * both UI render and the Reddit worker, and a blocked load's
 * 30 s retry can come due mid-fetch. Two loaders over the
 * shared 128-entry table both passed the eviction check at
 * count 127 and wrote entry [128]. Exactly one caller claims;
 * contenders wait for the holder (sort + read load both done
 * under the claim) instead of running a second load. */
static inline bool picco_reddit_read_load_claim(bool *loading)
{
    return !__atomic_exchange_n(loading, true, __ATOMIC_ACQ_REL);
}
static inline void picco_reddit_read_load_release(bool *loading)
{
    __atomic_store_n(loading, false, __ATOMIC_RELEASE);
}
/* Worker/tail counters are updated from both the UI task
 * (successor start) and worker tasks (abandoned exit): plain
 * read-modify-write lost updates, letting the arena reap
 * under a live successor or pinning it forever. */
static inline int picco_reddit_counter_inc(int *counter)
{
    return __atomic_add_fetch(counter, 1, __ATOMIC_ACQ_REL);
}
static inline int picco_reddit_counter_dec(int *counter)
{
    return __atomic_sub_fetch(counter, 1, __ATOMIC_ACQ_REL);
}
static inline int picco_reddit_counter_load(const int *counter)
{
    return __atomic_load_n(counter, __ATOMIC_ACQUIRE);
}
/* Arena/segs reap runs on the UI task only, once no worker at
 * all is alive: the worker tail freeing them raced Harry
 * reopening detail (busy already cleared) and rendering over
 * the freed arena/segs. */
static inline bool picco_reddit_arena_may_free(int workers_alive,
                                               bool pending_free,
                                               bool detail_open)
{
    return workers_alive <= 0 && pending_free && !detail_open;
}
/* Queued Next/Prev + advance consumption: turn/doom/detail-open
 * mutate the shared seg array and render state, so only the UI
 * task may run them (the worker tail reallocating segs while the
 * UI rendered detail was a heap-corruption crash). The worker
 * leaves the flags armed; the render path asks this pure helper
 * what to apply once the fetch is done. */
enum {
    PICCO_REDDIT_PENDING_NONE = 0,
    PICCO_REDDIT_PENDING_CLEAR,
    PICCO_REDDIT_PENDING_TURN,
    PICCO_REDDIT_PENDING_DOOM,
    PICCO_REDDIT_PENDING_DETAIL,
};
static inline int picco_reddit_pending_action(bool busy, bool worker_tail,
                                              bool pick,
                                              int pending_turn,
                                              bool doom, bool detail,
                                              bool doom_advance,
                                              bool detail_advance)
{
    /* Worker tail still running (busy already cleared): its
     * prefetch job-start and arena/segs free must finish before
     * the UI reopens detail over them. */
    if (busy || worker_tail) return PICCO_REDDIT_PENDING_NONE;
    if (pick) return PICCO_REDDIT_PENDING_CLEAR;
    if (pending_turn) return PICCO_REDDIT_PENDING_TURN;
    /* Doom entry from the list has detail closed; requiring
     * detail here left that advance armed forever. */
    if (doom && doom_advance) return PICCO_REDDIT_PENDING_DOOM;
    if (detail && detail_advance) return PICCO_REDDIT_PENDING_DETAIL;
    /* Back during the append fetch: a leftover detail advance
     * must not jump the next post Harry opens. */
    if (detail_advance) return PICCO_REDDIT_PENDING_CLEAR;
    return PICCO_REDDIT_PENDING_NONE;
}
/* Comment continuation slices must break lines exactly where
 * draw_wrapped's fit_line does, or the slice re-wraps to a
 * different line count and its tail is dots-truncated away.
 * fit_line walks codepoints; the old byte-wise skip measured
 * prefixes ending mid-codepoint, which sanitize_utf8 turns
 * into one '?' per byte, so a long CJK/emoji comment's
 * continuation pages started mid-character and garbled/lost
 * text. Pure here with the font measure injected; scalar
 * lengths mirror muse_eink_text.h utf8_scalar_bytes. */
static inline size_t picco_reddit_utf8_scalar_bytes(const char *s)
{
    unsigned char c = (unsigned char)s[0];
    if (!c) return 0;
    if (c < 0x80) return 1;
    size_t n = c >= 0xC2 && c <= 0xDF ? 2
               : c >= 0xE0 && c <= 0xEF ? 3
               : c >= 0xF0 && c <= 0xF4 ? 4 : 1;
    if (n == 1) return 1;
    for (size_t i = 1; i < n; i++)
        if (((unsigned char)s[i] & 0xC0) != 0x80) return 1;
    unsigned char second = (unsigned char)s[1];
    if ((c == 0xE0 && second < 0xA0) || (c == 0xED && second >= 0xA0) ||
        (c == 0xF0 && second < 0x90) || (c == 0xF4 && second >= 0x90))
        return 1;
    return n;
}
typedef int (*picco_reddit_measure_fn)(const char *prefix, void *ctx);
/* Start of wrapped line `skip` in text, mirroring fit_line:
 * break at the last space that fits, else between codepoints. */
static inline const char *picco_reddit_wrap_skip(
    const char *text, int width, int skip,
    picco_reddit_measure_fn measure, void *ctx)
{
    const char *p = text;
    char buf[256];
    for (int line = 0; line < skip && *p; line++) {
        if (*p == '\n') { p++; continue; }  /* blank line, as fit_line */
        size_t len = strlen(p);
        if (len < sizeof(buf) && !strchr(p, '\n')) {
            /* One-line shortcut only with no newline left:
             * measure stops at the first newline, so a short
             * multi-line remainder is not one fitting line. */
            memcpy(buf, p, len + 1);
            if (measure(buf, ctx) <= width) return p + len;
        }
        size_t brk = 0, i = 0;
        bool broke = false;
        for (; p[i] && p[i] != '\n'; i += picco_reddit_utf8_scalar_bytes(p + i)) {
            if (p[i] == ' ') brk = i;
            size_t end = i + picco_reddit_utf8_scalar_bytes(p + i);
            if (end >= sizeof(buf)) break;  /* unreachable at device
                                             * width/font; line ends
                                             * here rather than
                                             * measuring a cut prefix */
            memcpy(buf, p, end);
            buf[end] = '\0';
            if (measure(buf, ctx) > width && i > 0) {
                size_t n = brk ? brk : i;
                p += n + (p[n] == ' ' ? 1 : 0);
                broke = true;
                break;
            }
        }
        if (!broke) p += i + (p[i] == '\n' ? 1 : 0);
    }
    return p;
}
typedef struct {
    char text[1536];  /* exact comment text (wording untouched;
                       * longer than the old 640 cap that cut
                       * comments short, Harry) */
    char author[48];
    int score;
    int upvotes;
    int downvotes;
} picco_reddit_comment_t;

/* Detail comments packed arena (boss census 2026-12-25): the old
 * static detail table was 100 x 1596B = 159,600B EXT_RAM forever.
 * Now one heap-transient arena, allocated on detail open and freed
 * on Back/exit, packs text+author strings behind 16B metadata.
 * Posts table stays resident, so Back is instant and scroll/list
 * position is preserved (no refetch). Trade-off, recorded: pool
 * holds ~55K of strings -- 100 comments averaging <=~550B, or ~36
 * max-length (1536B) comments; a thread that fills the pool stops
 * loading there (count shown is honest, more=false), it never
 * truncates a comment mid-text. */
#define PICCO_REDDIT_DETAIL_MAX 100
#define PICCO_REDDIT_DETAIL_ARENA 57344u
typedef struct {
    int score;
    int upvotes;
    int downvotes;
    unsigned short text_off;   /* from arena base */
    unsigned short author_off;
} picco_reddit_detail_meta_t;  /* 16B */
#define PICCO_REDDIT_DETAIL_POOL_OFF \
    (PICCO_REDDIT_DETAIL_MAX * sizeof(picco_reddit_detail_meta_t))
static inline void picco_reddit_detail_init(unsigned char *arena,
                                            size_t cap)
{
    if (arena && cap >= PICCO_REDDIT_DETAIL_POOL_OFF)
        memset(arena, 0, PICCO_REDDIT_DETAIL_POOL_OFF);
}
/* Bytes of pool used by the first count comments (0 if none). */
static inline size_t picco_reddit_detail_used(
    const unsigned char *arena, int count)
{
    if (!arena || count <= 0) return PICCO_REDDIT_DETAIL_POOL_OFF;
    const picco_reddit_detail_meta_t *m =
        (const picco_reddit_detail_meta_t *)arena;
    size_t end = PICCO_REDDIT_DETAIL_POOL_OFF;
    for (int i = 0; i < count && i < PICCO_REDDIT_DETAIL_MAX; i++) {
        size_t t = (size_t)m[i].text_off +
                   strlen((const char *)arena + m[i].text_off) + 1;
        size_t a = (size_t)m[i].author_off +
                   strlen((const char *)arena + m[i].author_off) + 1;
        if (t > end) end = t;
        if (a > end) end = a;
    }
    return end;
}
/* Append comment at index count; false when pool full (caller
 * stops loading, never truncates). */
static inline bool picco_reddit_detail_add(
    unsigned char *arena, size_t cap, int count,
    const picco_reddit_comment_t *cm)
{
    if (!arena || !cm || count < 0 ||
        count >= PICCO_REDDIT_DETAIL_MAX)
        return false;
    size_t used = picco_reddit_detail_used(arena, count);
    size_t tl = strlen(cm->text) + 1, al = strlen(cm->author) + 1;
    if (used + tl + al > cap || used + tl + al > 65535u)
        return false;
    picco_reddit_detail_meta_t *m =
        (picco_reddit_detail_meta_t *)arena;
    memcpy(arena + used, cm->text, tl);
    memcpy(arena + used + tl, cm->author, al);
    m[count].score = cm->score;
    m[count].upvotes = cm->upvotes;
    m[count].downvotes = cm->downvotes;
    m[count].text_off = (unsigned short)used;
    m[count].author_off = (unsigned short)(used + tl);
    return true;
}
static inline const char *picco_reddit_detail_text(
    const unsigned char *arena, int i)
{
    if (!arena || i < 0 || i >= PICCO_REDDIT_DETAIL_MAX) return "";
    const picco_reddit_detail_meta_t *m =
        (const picco_reddit_detail_meta_t *)arena;
    return m[i].text_off ? (const char *)arena + m[i].text_off : "";
}
static inline const char *picco_reddit_detail_author(
    const unsigned char *arena, int i)
{
    if (!arena || i < 0 || i >= PICCO_REDDIT_DETAIL_MAX) return "";
    const picco_reddit_detail_meta_t *m =
        (const picco_reddit_detail_meta_t *)arena;
    return m[i].author_off ? (const char *)arena + m[i].author_off
                           : "";
}
static inline const picco_reddit_detail_meta_t *
picco_reddit_detail_meta(const unsigned char *arena, int i)
{
    static const picco_reddit_detail_meta_t zero = {0, 0, 0, 0, 0};
    if (!arena || i < 0 || i >= PICCO_REDDIT_DETAIL_MAX) return &zero;
    return (const picco_reddit_detail_meta_t *)arena + i;
}

#define PICCO_REDDIT_MAX_IMGS 10  /* gallery pics kept per post */
typedef struct {
    char title[256];  /* full title, wrapped multi-line (Harry) */
    char body[320];   /* self-text, cleaned + truncated (Ask) */
    /* Gallery (Harry 2026-12-21): every pic in the post, page
     * through them in detail. First pic is imgs[0] (no duplicate
     * img field: residency bar). */
    char imgs[PICCO_REDDIT_MAX_IMGS][224];
    int img_count;
    int id;           /* Lemmy post id, for the comments fetch */
    char rid[16];     /* Reddit post id via Code.gs, "" if Lemmy */
    int score;
    int upvotes;
    int downvotes;
    int comments;
    bool img_failed;  /* pics: download/decode failed, Prev skips.
                       * Top comments live in ONE shared UI cache,
                       * not per post (was 6.4K x every post). */
} picco_reddit_post_t;

/* First image URL, "" for text posts. */
static inline const char *picco_reddit_post_img(
    const picco_reddit_post_t *post)
{
    return post && post->img_count > 0 ? post->imgs[0] : "";
}

/* Pure (host-tested): read-lane identity. Reddit rid, else Lemmy
 * "l<id>" (same-title Lemmy posts must not share a key), else a
 * title hash. legacy_key is the old title-only hash, checked as a
 * secondary so Lemmy posts read before the id key don't resurface. */
void picco_reddit_post_key(const picco_reddit_post_t *post, char *out,
                           size_t cap);
void picco_reddit_legacy_key(const picco_reddit_post_t *post, char *out,
                             size_t cap);

/* Pure (host-tested): READ lane display rule (Harry 2026-12-20).
 * Read status is global and persisted, but the lane only shows
 * posts read this session in the subreddit on screen — no
 * carry-over from other subs or earlier sessions. */
bool picco_reddit_lane_visible(const char *entry_sub,
                               const char *current_sub);

/* Pure (host-tested): Lemmy comment paging window. Lemmy pages are
 * fixed PICCO_REDDIT_MAX_COMMENTS raw entries (page =
 * offset / PICCO_REDDIT_MAX_COMMENTS + 1); offset may start
 * mid-page (detail seeding caches the top few parsed comments).
 * Given that page's raw/parsed counts and the caller's room,
 * returns how many parsed comments to skip (already shown), how
 * many to copy, how far offset advances, and whether more may
 * exist. When room truncates the copy, offset advances only
 * past the copied comments (next call re-reads the page);
 * a fully-copied page advances to the next page boundary.
 * Varying limit with room misaligns the windows and
 * permanently skips raw comments. */
typedef struct {
    int skip;
    int copy;
    int consumed;
    bool more;
} picco_reddit_lemmy_window_t;
picco_reddit_lemmy_window_t picco_reddit_lemmy_window(int offset,
                                                      int raw,
                                                      int parsed,
                                                      int room);

/* Pure (host-tested): GAS comment batch advance. Code.gs always
 * returns up to 32 raw comments, but the caller's room shrinks
 * as a top-up fills (32-added). When parsing stopped at room
 * (gn == room < raw) the rest of the batch was never shown, so
 * offset must advance only gn and more stays true — advancing
 * raw permanently skips the unshown comments. When gn < room
 * the parser saw the whole batch (link-only/dup drops), so
 * offset advances past all raw entries. */
typedef struct {
    int consumed;
    bool more;
} picco_reddit_gas_window_t;
picco_reddit_gas_window_t picco_reddit_gas_comment_window(
    int raw, int gn, int room, bool gas_more);

/* Pure parser (host-tested): Lemmy post/list JSON -> posts.
 * want_images keeps only posts with a decodable https image URL
 * (jpg/jpeg/png); NSFW posts are always skipped. Returns count. */
int picco_reddit_parse(const char *json, bool want_images,
                       picco_reddit_post_t *out, int max_posts);

/* Pure parser (host-tested): Lemmy comment/list JSON -> exact top
 * comments with votes. Deleted/removed/empty skipped. */
int picco_reddit_parse_comments(const char *json,
                                picco_reddit_comment_t *out,
                                int max_comments);

/* Pure packing (host-tested): heights[] are per-comment pixel
 * heights, budget_px the page area. Returns end index (exclusive)
 * of the page starting at start: always at least one comment (a
 * long one gets its own page, drawn truncated to fit), then more
 * while they fit, so short comments fill the screen. */
int picco_reddit_comment_page_end(const int *heights, int n,
                                  int start, int budget_px);

/* Pure parsers (host-tested): Code.gs Reddit shapes
 * (action=reddit_ask / reddit_comments). 0 when not configured. */
int picco_reddit_parse_gas(const char *json,
                           picco_reddit_post_t *out, int max_posts);
int picco_reddit_parse_gas_comments(const char *json,
                                    picco_reddit_comment_t *out,
                                    int max_comments);

#define PICCO_REDDIT_MAX_SUBS 12
typedef struct {
    char name[24];
    char desc[96];
    int subscribers;
} picco_reddit_sub_t;
/* Pure parser: Code.gs reddit_sub_search shape. */
int picco_reddit_parse_gas_subs(const char *json,
                                picco_reddit_sub_t *out, int max_subs);

/* Pure parsers (host-tested): Code.gs pagination cursor (validated
 * fullname id, "" when absent/exhausted) and comments more flag. */
bool picco_reddit_parse_gas_after(const char *json, char *out,
                                  size_t cap);
bool picco_reddit_parse_gas_more(const char *json);
/* Pure (host-tested): true for a real Code.gs Reddit reply, even
 * an empty one (ok:false + source/posts|comments|subs, no error
 * field). False for error replies / junk, so callers can tell
 * "genuinely empty" from "fetch failed, retry / fall back". */
bool picco_reddit_gas_reply_ok(const char *json);
/* Pure (host-tested): raw entries in a Code.gs array field
 * ("comments"), before link-only/dup stripping, so comment
 * paging can advance past a batch that parsed to fewer. -1 when
 * the field is absent / not an array. */
int picco_reddit_gas_array_count(const char *json, const char *key);
/* Pure (host-tested): wsrv.nl 240px grayscale proxy URL for an
 * image URL. False when it would not fit whole (a truncated
 * suffix silently fetches the full-size original instead). */
bool picco_reddit_proxy_url(const char *img, char *out, size_t cap);
/* Pure (host-tested): same proxy at a chosen width (detail view
 * fetches 800px grayscale, Harry 2026-12-21; list stays 240). */
bool picco_reddit_proxy_url_w(const char *img, int width,
                              char *out, size_t cap);
/* Pure (host-tested): only a first-page Code.gs reply with usable
 * posts may replace the offline cache — paging or one empty /
 * all-unusable refresh must not erase the cached first page. */
bool picco_reddit_gas_cacheable(bool has_after, int usable_posts);
/* Pure (host-tested): offline cache file for a feed label, keyed
 * by sort (0 top, 1 new, 2 hot; clamped) and NSFW allowance, so a
 * hot/NSFW reply never surfaces offline under top/NSFW-off. gas
 * selects the Code.gs (-gas) vs Lemmy file. False on a bad label
 * or a buffer too small for the whole path (never truncate into
 * another feed's file). */
bool picco_reddit_cache_path(const char *label, int sort,
                             bool allow_nsfw, bool gas, char *out,
                             size_t cap);
/* Pure (host-tested): retry an explicit sub's fetch once with
 * nsfw=1 when the NSFW-filtered reply was valid but carried zero
 * raw posts — an all-over_18 sub Harry typed/tapped that is not
 * in the built-in Adult list otherwise opens empty forever.
 * Never un-filters the default feeds, a failed reply, a reply
 * that had posts (all-video pics pages keep their Next > path),
 * or a later page: an empty page 2+ of a SFW sub is just the end
 * of the list, not proof the sub is all-over_18. */
bool picco_reddit_nsfw_retry(bool has_sub, bool allow_nsfw,
                             bool reply_ok, int raw_posts,
                             bool first_page);
/* Pure (host-tested): user-facing fetch failure. Code.gs is
 * deployed by dash (v31, 2026-12-20), so never tell Harry to
 * redeploy it; name the sub and the action that can help. */
void picco_reddit_fetch_error(const char *sub, int mode,
                              const char *why, char *out,
                              size_t cap);

#ifdef ESP_PLATFORM
/* Fetch (manual open) with cache fallback: network first, on any
 * failure parse the last cached JSON. Returns post count, 0 with
 * err filled when neither worked. Worker-task only (TLS). */
/* Category subreddit for the Code.gs feed (whitelisted there);
 * NULL/"" = AskReddit/pics by mode. Lemmy fallback only covers
 * AskReddit + pics. */
void picco_reddit_set_sub(const char *sub);
/* Sort: 0 Top today (default), 1 Recent (new), 2 Hot. */
void picco_reddit_set_sort(int sort);
/* Explicit Adult-category sub only: Code.gs keeps NSFW filtered
 * unless this is set for the sub Harry tapped. */
void picco_reddit_set_allow_nsfw(bool allow);

int picco_reddit_fetch(int mode, picco_reddit_post_t *out, int max_posts,
                       char *err, size_t err_cap, bool *from_reddit);
/* Endless pagination: after_in cursor ("" first page), after_out
 * receives next cursor ("" when exhausted / Lemmy fallback). */
/* Returns count, 0 on failure, -1 for a valid Reddit reply with
 * no usable posts (empty sub / all-video pics page; cursor in
 * after_out may still advance). */
/* deadline_us caps every fetch in the call (0 = per-call
 * deadlines only): the worker's whole-task budget under its
 * heavy claim. */
int picco_reddit_fetch_page(int mode, picco_reddit_post_t *out,
                            int max_posts, char *err, size_t err_cap,
                            bool *from_reddit, const char *after_in,
                            char *after_out, size_t after_cap,
                            int64_t deadline_us);
/* Download a post image to the card cache (or reuse it).
 * Returns true with img_path set. Worker-task only. */
void picco_reddit_image_cancel(void);
bool picco_reddit_image(const picco_reddit_post_t *post,
                        char *img_path, size_t img_cap);
/* Download one image URL at a proxy width (800 = detail hi-rez,
 * also used to prefetch the next gallery pic). Cache key includes
 * the width. Worker-task only. */
bool picco_reddit_image_url(const char *url, int width,
                            char *img_path, size_t img_cap,
                            int64_t deadline_us);
/* Fetch exact top comments for one Ask thread (top sort, cached
 * top few; UI packs several short ones per page to fill screen).
 * Returns count. Worker-task only (TLS). */
int picco_reddit_fetch_comments(picco_reddit_post_t *post,
                                picco_reddit_comment_t *out,
                                int max_comments, bool *loaded,
                                int64_t deadline_us);
/* One batch of exact top comments at offset (Harry: "I want
 * all comments" - More comments appends the next batch). Writes
 * into out, returns count (negative on transport/error reply, so
 * More can retry); *more set when a full batch came back.
 * Worker-task only (TLS). */
int picco_reddit_fetch_comments_page(picco_reddit_post_t *post,
                                     picco_reddit_comment_t *out,
                                     int max_comments, int offset,
                                     bool *more, int *consumed,
                                     int64_t deadline_us);
/* Search subreddits via Code.gs. 0 if unreachable/configured,
 * negative for a valid reply with no matches. */
int picco_reddit_search_subs(const char *query,
                             picco_reddit_sub_t *out, int max_subs);
#endif

#ifdef __cplusplus
}
#endif
