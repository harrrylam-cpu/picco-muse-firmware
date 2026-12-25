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
typedef struct {
    char text[1536];  /* exact comment text (wording untouched;
                       * longer than the old 640 cap that cut
                       * comments short, Harry) */
    char author[48];
    int score;
    int upvotes;
    int downvotes;
} picco_reddit_comment_t;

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
 * many to copy, how far offset advances (to the next page
 * boundary, or the raw end), and whether a further page may
 * exist. Varying limit with room misaligns the windows and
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
int picco_reddit_fetch_page(int mode, picco_reddit_post_t *out,
                            int max_posts, char *err, size_t err_cap,
                            bool *from_reddit, const char *after_in,
                            char *after_out, size_t after_cap);
/* Download a post image to the card cache (or reuse it).
 * Returns true with img_path set. Worker-task only. */
void picco_reddit_image_cancel(void);
bool picco_reddit_image(const picco_reddit_post_t *post,
                        char *img_path, size_t img_cap);
/* Download one image URL at a proxy width (800 = detail hi-rez,
 * also used to prefetch the next gallery pic). Cache key includes
 * the width. Worker-task only. */
bool picco_reddit_image_url(const char *url, int width,
                            char *img_path, size_t img_cap);
/* Fetch exact top comments for one Ask thread (top sort, cached
 * top few; UI packs several short ones per page to fill screen).
 * Returns count. Worker-task only (TLS). */
int picco_reddit_fetch_comments(picco_reddit_post_t *post,
                                picco_reddit_comment_t *out,
                                int max_comments, bool *loaded);
/* One batch of exact top comments at offset (Harry: "I want
 * all comments" - More comments appends the next batch). Writes
 * into out, returns count (negative on transport/error reply, so
 * More can retry); *more set when a full batch came back.
 * Worker-task only (TLS). */
int picco_reddit_fetch_comments_page(picco_reddit_post_t *post,
                                     picco_reddit_comment_t *out,
                                     int max_comments, int offset,
                                     bool *more, int *consumed);
/* Search subreddits via Code.gs. 0 if unreachable/configured,
 * negative for a valid reply with no matches. */
int picco_reddit_search_subs(const char *query,
                             picco_reddit_sub_t *out, int max_subs);
#endif

#ifdef __cplusplus
}
#endif
