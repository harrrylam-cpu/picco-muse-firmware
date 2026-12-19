/*
 * BOOX Picco — standalone Comics page (Harry: "comics should be a
 * standalone page, first thing i should see is a comic, to
 * doomscroll"). xkcd via its JSON API; SMBC via route B: Code.gs
 * extracts the strip image from the RSS, converts WebP/progressive
 * server-side, and sync lands it in /sdcard/comics/smbc/ as
 * <yyyymmdd>-<slug>.png + .txt (title / hovertext). The device
 * only lists that folder, newest first — no SMBC network code.
 *
 * Comics are cached on the card under /sdcard/comics/xkcd/ as
 * <num>.<ext> plus the raw <num>.json sidecar, so re-scrolling is
 * instant and works offline. Opening the page prunes the cache to
 * the newest ~60 comics (sidecar-only ones count too); doomscrolling
 * backwards only hits a hard ceiling at twice that, deleting the
 * comics farthest from the one on screen. Pruning only ever touches
 * that one folder.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_COMICS_CACHE_KEEP 60
#define PICCO_COMICS_DIR "/sdcard/comics/xkcd"
#define PICCO_SMBC_DIR "/sdcard/comics/smbc"

typedef struct {
    int num;              /* xkcd number, > 0; SMBC index + 1 */
    int total;            /* SMBC strips on card; 0 = unknown (xkcd) */
    int year, month, day; /* 0 when unknown */
    char title[96];
    char alt[320];        /* the hover text */
    char img[224];        /* https image URL */
} picco_comic_t;

/* Pure helpers (host-tested). */

/* Decodable image extension from an xkcd img URL, lowercased
 * ("jpg"/"jpeg"/"png"; a query string is ignored). Anything else
 * (gif, no extension, non-https) returns false: such a comic is
 * shown as title + alt text, never saved under a lying name. */
bool picco_comics_img_ext(const char *url, char *out, size_t cap);

/* Copy src into out[cap], dropping a split UTF-8 tail instead of
 * leaving tofu (title/alt truncation). Pure, host-tested. */
void picco_comics_copy_utf8(char *out, size_t cap, const char *src);

/* Parse a cache filename: "<num>.jpg|jpeg|png" (image),
 * "<num>.json" (sidecar) or "<num>.bad" (negative cache: the image
 * can't be shown, reason inside). Returns false for anything else
 * (including .part files and other folders' names). */
bool picco_comics_cache_name(const char *name, int *num, bool *is_image);

/* Parse an SMBC cache filename: "<yyyymmdd>-<slug>.png|jpg|jpeg"
 * (image) or ".txt" sidecar. Date must be plausible; slug is
 * [a-z0-9-]. Fills y/m/d when non-NULL. Pure, host-tested. */
bool picco_comics_smbc_name(const char *name, bool *is_image,
                            int *year, int *month, int *day);

/* Same SMBC strip under two extensions ("...-brain.png" vs
 * "...-brain.jpg"): stems equal, extensions differ. Pure. */
bool picco_comics_smbc_same_stem(const char *a, const char *b);

/* Neighbouring comic in the scroll direction (dir > 0 older,
 * dir < 0 newer), skipping the missing #404, or 0 at the start.
 * Pure, host-tested. */
int picco_comics_neighbor_num(int num, int dir);

/* Next comic to warm in the scroll direction (dir > 0 older,
 * dir < 0 newer), or 0 for none: newer only when a newer comic is
 * known to exist (latest > num, so no speculative 404), and the
 * missing #404 is skipped both ways. Pure, host-tested. */
int picco_comics_prefetch_num(int num, int dir, int latest);

/* Device only (ESP_PLATFORM). Call once from the UI thread before
 * spawning workers (creates the cache mutex). */
void picco_comics_init(void);

/* Load one comic: num == 0 means the latest. Cache first (sidecar +
 * image, no network); otherwise fetch https://xkcd.com/info.0.json
 * or /<num>/info.0.json, cache the sidecar, then download the image
 * to <num>.<ext> via .part + rename (an existing complete image is
 * kept). Progressive JPEGs / interlaced PNGs / unknown formats are
 * sniffed and NOT saved. When the latest fetch fails offline, the
 * newest cached comic is returned instead (err notes it).
 *
 * Returns 0 with img_path set to the cached image, 1 when the comic
 * exists but its image can't be shown (meta filled, err explains),
 * 2 when the number doesn't exist (xkcd #404 is the famous one),
 * -1 on failure (err explains). Serialized internally, so a
 * prefetch and a load never write the same .part. */
int picco_comics_load(int num, picco_comic_t *out,
                      char *img_path, size_t img_cap,
                      char *err, size_t err_cap);

/* Best-effort cache warm for doomscrolling: fetch + cache num if it
 * isn't already there. Errors are swallowed. */
void picco_comics_prefetch(int num);

/* Negative-cache a comic whose saved image turned out not to decode:
 * removes the image, writes <num>.bad with the reason, so revisits
 * show the status instantly instead of re-trying. */
void picco_comics_mark_bad(int num, const char *reason);

/* Render outcome, tri-state so a transient failure never blacklists
 * a good comic: only UNDECODABLE may be negative-cached (.bad). */
typedef enum {
    PICCO_COMIC_RENDER_OK = 0,
    PICCO_COMIC_RENDER_UNDECODABLE,   /* the image itself can't be shown */
    PICCO_COMIC_RENDER_TRANSIENT,     /* OOM / SD read hiccup: retry later */
} picco_comic_render_t;

/* Decode a cached comic image fitted into w x h, dithered to BW1
 * (rows of (w+7)/8 bytes, MSB first, set bit = ink), letterboxed
 * like a manga page. */
picco_comic_render_t picco_comics_render_bw1(const char *img_path,
                                             uint8_t *bw1, int w, int h);

/* SMBC from the synced folder: index 0 = newest. Returns 0 with
 * meta + img_path filled, 1 when the folder has no strip at that
 * index (err explains: sync / turn SMBC on), -1 on SD failure.
 * Prunes the folder to the newest PICCO_COMICS_CACHE_KEEP strips
 * (Code.gs caps Drive the same way, so sync won't re-add them). */
int picco_smbc_load(int index, picco_comic_t *out,
                    char *img_path, size_t img_cap,
                    char *err, size_t err_cap);
int picco_smbc_count(void);

/* Current newest-first index of a strip filename, or -1 when it is
 * no longer listed. SMBC positions are folder indices, so a sync
 * that adds a newer strip shifts every index: resolve the shown
 * strip by name before stepping, or Older reloads the same strip
 * and Newer dead-ends. May return >= PICCO_COMICS_CACHE_KEEP for a
 * strip pushed past the loadable window. */
int picco_smbc_index_of(const char *name);

/* 2x zoom render centred at cx/cy permille of the fitted comic
 * (double-tap finger centre, like manga). Same tri-state. */
picco_comic_render_t picco_comics_render_bw1_zoom(const char *img_path,
                                                  uint8_t *bw1, int w, int h,
                                                  int cx, int cy);

#ifdef __cplusplus
}
#endif
