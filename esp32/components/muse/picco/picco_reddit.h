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

#define PICCO_REDDIT_MAX_POSTS 20
enum { PICCO_REDDIT_ASK = 0, PICCO_REDDIT_PICS = 1 };

typedef struct {
    char title[160];
    char body[320];   /* self-text, cleaned + truncated (Ask) */
    char img[224];    /* https image URL (Pics), "" for text posts */
    int score;
    int comments;
} picco_reddit_post_t;

/* Pure parser (host-tested): Lemmy post/list JSON -> posts.
 * want_images keeps only posts with a decodable https image URL
 * (jpg/jpeg/png); NSFW posts are always skipped. Returns count. */
int picco_reddit_parse(const char *json, bool want_images,
                       picco_reddit_post_t *out, int max_posts);

#ifdef ESP_PLATFORM
/* Fetch (manual open) with cache fallback: network first, on any
 * failure parse the last cached JSON. Returns post count, 0 with
 * err filled when neither worked. Worker-task only (TLS). */
int picco_reddit_fetch(int mode, picco_reddit_post_t *out, int max_posts,
                       char *err, size_t err_cap);
/* Download a post image to the card cache (or reuse it).
 * Returns true with img_path set. Worker-task only. */
bool picco_reddit_image(const picco_reddit_post_t *post,
                        char *img_path, size_t img_cap);
#endif

#ifdef __cplusplus
}
#endif
