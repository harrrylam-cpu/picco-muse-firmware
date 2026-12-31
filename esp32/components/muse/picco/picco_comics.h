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

/* Canonical .bad (negative-cache) reason. Legacy .bad files from
 * the broken-inflate build hold generic decode verdicts and are
 * purged on read so good strips retry; a fresh verdict stored
 * verbatim in that wording would purge itself the same way and
 * re-download/re-decode forever. Map those (and empty) to the
 * format verdict that stays cached. Pure, host-tested. */
const char *picco_comics_bad_reason(const char *reason);
/* A .bad verdict from before a decoder existed (GIF strips --
 * Calvin/Garfield -- visited pre-2026-12-22) is stale: purge
 * and retry instead of skipping the strip forever. Fresh
 * generic ("...can't show yet") and specific format verdicts
 * (WebP/progressive/interlaced) stay cached. Pure. */
bool picco_comics_bad_stale(const char *line);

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

/* Date to show for a cached feed strip filename or bare manifest
 * stem. Undated feed
 * strips are cached under a 21000101-<hash> stem so they sort and
 * prune as newest; that sentinel is not a date, so it (and any
 * unparseable name) fills 0s, matching the online undated display.
 * Pure, host-tested. */
void picco_comics_feed_cache_date(const char *name,
                                  int *year, int *month, int *day);

/* Neighbouring comic in the scroll direction (dir > 0 older,
 * dir < 0 newer), skipping the missing #404, or 0 at the start.
 * Pure, host-tested. */
int picco_comics_neighbor_num(int num, int dir);

/* Next comic to warm in the scroll direction (dir > 0 older,
 * dir < 0 newer), or 0 for none: newer only when a newer comic is
 * known to exist (latest > num, so no speculative 404), and the
 * missing #404 is skipped both ways. Pure, host-tested. */
int picco_comics_prefetch_num(int num, int dir, int latest);

/* Prefetch heavy-claim token transitions. The token is +gen
 * while that generation's prefetch holds the comics heavy
 * claim, -gen once a tap takes the claim over, 0 when no
 * prefetch is outstanding. A zoom/refusal hand-back restores
 * +gen so the still-running prefetch worker releases the claim
 * when it finishes; if the prefetch already cleared -gen, the
 * hand-back releases itself. A delayed prefetch finish touches
 * only its own generation, never a successor's token. Pure,
 * host-tested; the UI applies these with CAS loops. */
enum {
    PICCO_COMICS_TOKEN_TOUCH_NOTHING = 0,
    PICCO_COMICS_TOKEN_CLEAR_RELEASE,
    PICCO_COMICS_TOKEN_CLEAR_NO_RELEASE,
    PICCO_COMICS_TOKEN_RESTORE_PREFETCH,
    PICCO_COMICS_TOKEN_RELEASE_ONLY,
};
static inline int picco_comics_prefetch_next_gen(int gen)
{
    return (gen < 1 || gen >= (1 << 30)) ? 1 : gen + 1;
}
static inline int picco_comics_prefetch_finish_action(int token, int gen)
{
    if (gen <= 0) return PICCO_COMICS_TOKEN_TOUCH_NOTHING;
    if (token == gen) return PICCO_COMICS_TOKEN_CLEAR_RELEASE;
    if (token == -gen) return PICCO_COMICS_TOKEN_CLEAR_NO_RELEASE;
    return PICCO_COMICS_TOKEN_TOUCH_NOTHING;
}
static inline int picco_comics_claim_handback_action(int token, int gen)
{
    if (gen <= 0) return PICCO_COMICS_TOKEN_RELEASE_ONLY;
    if (token == -gen) return PICCO_COMICS_TOKEN_RESTORE_PREFETCH;
    if (token == 0) return PICCO_COMICS_TOKEN_RELEASE_ONLY;
    return PICCO_COMICS_TOKEN_TOUCH_NOTHING;
}

/* Auto-skip target past an unshowable feed strip at index (dir > 0
 * older, dir < 0 newer), or -1 to stay on the placeholder: at most
 * two skips in a row, never off either end (total <= 0 = unknown,
 * older still allowed). Pure, host-tested. */
int picco_comics_feed_skip_target(int index, int dir, int total,
                                  int skips);

/* Display total for a feed source online: the manifest archive
 * (feed order, then older cached stems) extends past the live
 * feed window, so the total is whichever reaches further. Using
 * the feed count alone dead-ended Older at the feed's oldest
 * strip while the card held older ones the offline path served.
 * Pure, host-tested. */
int picco_comics_feed_display_total(int feed_n, int manifest_n);

/* --- Feed comic sources (Harry: all of them) -----------------------
 * xkcd (JSON) and SMBC (synced folder) above; the rest are public
 * RSS/Atom feeds, verified live 2026-12-20:
 *   Cyanide & Happiness  explosm.net/rss.xml (link only; the strip
 *                        image comes from the comic page og:image)
 *   Calvin and Hobbes / Garfield / Peanuts
 *                        comiccaster.xyz/rss/<slug> (GoComics daily,
 *                        image in the item; GoComics itself has no
 *                        free RSS and a 14-day free archive)
 *   The Oatmeal          theoatmeal.com/feed/rss (RSS 1.0, thumbnail)
 *   Poorly Drawn Lines   poorlydrawnlines.com/feed/ (WordPress)
 *   Extra Fabulous       extrafabulouscomics.com/blog-feed.xml (Wix;
 *                        link only, og:image from the post page)
 * Dilbert is NOT included: syndication ended Feb 2023, the reboot
 * is paywalled, and no reliable free daily route exists.
 * UI source ids: 0 xkcd, 1 SMBC, 2..2+COUNT-1 feed sources. */
#define PICCO_COMIC_FEED_COUNT 7
#define PICCO_COMIC_SRC_COUNT (2 + PICCO_COMIC_FEED_COUNT)

typedef struct {
    char title[96];
    char link[224];   /* comic page (https) */
    char img[320];    /* strip image (https), "" = fetch link page */
    int year, month, day;
} picco_comic_feed_item_t;

/* Feed source table (index 0..PICCO_COMIC_FEED_COUNT-1). Pure. */
const char *picco_comics_feed_name(int feed);  /* short, for buttons */
const char *picco_comics_feed_slug(int feed);  /* cache folder name */
const char *picco_comics_feed_url(int feed);
/* UI source id (0 xkcd, 1 SMBC, 2+ feed) display name. Pure. */
const char *picco_comics_source_name(int src);

/* Parse RSS 2.0 / RSS 1.0 (RDF) / Atom items newest-first as they
 * appear in the feed. Fills up to max items that have a title or a
 * link; returns the count. Entities/CDATA decoded, http upgraded
 * to https. Pure, host-tested. */
int picco_comics_feed_parse(const char *xml,
                            picco_comic_feed_item_t *items, int max);

/* Feed cache stem "<yyyymmdd>-<hash>": identity is link, else img
 * (two same-title/date strips with distinct images must not
 * collide), else title. Undated sorts newest (21000101). Pure. */
void picco_comics_feed_stem(const picco_comic_feed_item_t *it,
                            char *out, size_t cap);
/* Manifest merge: fresh feed order first, then prior-manifest
 * stems no longer in the feed (archive), deduped, capped. This
 * is the one ordering online and offline both use. Pure. */
int picco_comics_manifest_merge(char (*out)[32], int cap,
                                char (*fresh)[32], int nfresh,
                                char (*old)[32], int nold);
/* Manifest read verdict (census C): known only when the .bak is
 * settled (restored or proven absent beside the canonical) and
 * the manifest is proven absent or read complete to EOF. A
 * failed/partial/torn/over-cap read used to collapse to 0/fewer
 * stems: the merge then rewrote the manifest fresh-only and the
 * swap deleted the .bak holding the archive, and prune ranked
 * by filename and deleted manifest-protected strips. Unknown
 * blocks both the merge-write and the feed prune; the stems a
 * partial read did return still order the display. Pure. */
bool picco_comics_manifest_read_known(bool bak_ok, bool absent,
                                      bool opened, bool read_err,
                                      bool torn_tail, bool over_cap);
bool picco_comics_manifest_merge_may(bool read_known, bool alloc_ok);
/* Feed prune gate: unknown read or OOM stems buffer never
 * prunes; scratch OOM with a nonempty manifest never falls
 * back to filename rank (known-empty manifest: filename rank
 * is the order, so it may). Pure. */
bool picco_comics_feed_prune_may(bool read_known, bool stems_ok,
                                 bool scratch_ok, int ns);
/* Cached-first gate for a feed load: a tap with a stale RAM feed
 * serves the card copy instantly and lets prefetch refresh behind
 * it, but the prefetch stale-manifest refresh itself must force
 * online -- through the cached-first path it no-oped on the cached
 * newest strip, the manifest never advanced, and no new strip
 * ever appeared. Pure. */
bool picco_comics_feed_try_cache_first(bool ram_fresh,
                                       bool force_online);
/* Index of a stem in a manifest-ordered stem list, or -1. Pure. */
int picco_comics_stem_index(char (*stems)[32], int n, const char *stem);
/* Offline pick by manifest position: display index counts every
 * manifest stem (a bad/undownloaded strip keeps its slot, like
 * the online feed index), then unlisted cached images in list
 * order. Returns the image ordinal in img_stems, -1 when the
 * manifest strip at index has no image on the card (caller
 * auto-skips / fetches), -2 past the end. *total_out (when
 * non-NULL) is the display total. Pure, host-tested. */
int picco_comics_feed_cached_pick(char (*stems)[32], int ns,
                                  char (*img_stems)[32], int nimg,
                                  int index, int *total_out);
/* Cache-prune verdict for img_stems[idx] (filename order, newest
 * first): true when it falls past keep_cap in DISPLAY order --
 * manifest strips in manifest order first, then unlisted images
 * in filename order -- so an old-dated strip near the head of
 * the manifest is not deleted for ranking oldest by filename
 * while undated 21000101-sentinel stems sort newest. Manifest
 * stems with no image consume no keep slot. keep_stem (the strip
 * being shown / just downloaded) is never a victim. With no
 * manifest this is plain filename order past the cap. Pure,
 * host-tested. */
bool picco_comics_cache_prune_victim(char (*stems)[32], int ns,
                                     char (*img_stems)[32], int nimg,
                                     int idx, int keep_cap,
                                     const char *keep_stem);


/* Strip image from a comic page's HTML: og:image, else
 * twitter:image, else an img with id="main-comic", else the
 * hero image the page preloads (Explosm declares only that).
 * Pure, host-tested. */
bool picco_comics_og_image(const char *html, char *out, size_t cap);

/* Make a feed/page image URL device-friendly in place: http ->
 * https, optimizer width capped 720 / quality 70 (bandwidth/decode),
 * Wix enc_avif dropped (the Picco can't decode AVIF). Pure. */
void picco_comics_img_url_fix(char *url, size_t cap);

/* What the first bytes of an image say it is. The reader's tjpgd
 * is baseline-only, so progressive JPEGs are reported instead of
 * saved broken; PNG (incl. Adam7) and GIF render. Shared by
 * Comics and Reddit image downloads (moved here 2026-12-29 when
 * the manga-download surface that housed it was excised). */
typedef enum {
    PICCO_IMG_UNKNOWN = 0, /* not JPEG/PNG/GIF, or header incomplete */
    PICCO_IMG_JPEG,        /* baseline (SOF0): decodable */
    PICCO_IMG_JPEG_OTHER,  /* progressive/extended SOF: not decodable */
    PICCO_IMG_PNG,         /* non-interlaced: decodable */
    PICCO_IMG_PNG_INTERLACED,
    PICCO_IMG_GIF,         /* GIF87a/89a: decodable within size cap */
} picco_img_t;
picco_img_t picco_img_sniff(const uint8_t *head, size_t len);

/* Keep-or-reject verdict for a downloaded strip image from its
 * sniffed head: baseline JPEG, PNG (Adam7 included) and GIF keep;
 * progressive JPEG and non-image bytes reject. UNKNOWN with JPEG
 * SOI magic keeps too: one max-size EXIF segment pushes the SOF
 * past the 64 KB sniff head, so a baseline strip sniffs UNKNOWN
 * and rejecting it negative-cached (.bad) a perfectly good comic
 * forever. If it does
 * turn out progressive/corrupt, the render verdict mark-bads it.
 * Pure, host-tested. */
bool picco_comics_sniff_decodable(picco_img_t kind, bool gif,
                                  const uint8_t *head, size_t len);

/* GIF first frame fitted into gray[W*H] (box-averaged, landscape
 * rotated like the JPEG/PNG render). sums/counts are caller scratch
 * of W*H each; lzw is caller scratch of PICCO_COMICS_GIF_LZW_BYTES
 * for the LZW prefix/suffix/stack tables. The tables must not live
 * as locals: 16 KB of them made a 16,576 B frame, and every caller
 * runs on a 10-16 KB worker stack — a GIF comic/manga page wrote
 * below its task stack. Pure, host-tested. */
#define PICCO_COMICS_GIF_LZW_BYTES (4096 * 4)

/* Comics GIF decode dims: whole file + box-average scratch
 * (6 B/px) + LZW held beside gray and retained caches. At
 * 480x500 scratch alone is 1.44 MB, so a strip past ~300 KB
 * alloc-failed NO_MEM and retried forever, never earning .bad.
 * Decode reduced as the file grows so file+scratch+LZW stays
 * under the feasible budget; past it is deterministic. Pure. */
#define PICCO_COMICS_GIF_BUDGET_BYTES (1792u * 1024u)
static inline bool picco_comics_gif_fit(size_t size, int dw, int dh,
                                        int *rdw, int *rdh)
{
    if (size == 0 || dw <= 0 || dh <= 0 || !rdw || !rdh) return false;
    if (size + PICCO_COMICS_GIF_LZW_BYTES >=
        PICCO_COMICS_GIF_BUDGET_BYTES)
        return false;
    size_t avail = PICCO_COMICS_GIF_BUDGET_BYTES - size -
                   PICCO_COMICS_GIF_LZW_BYTES;
    int rw = dw, rh = dh;
    while (6u * (size_t)rw * (size_t)rh > avail) {
        if (rw <= 60) return false;
        rw = rw * 3 / 4;
        rh = dh * rw / dw;
        if (rh < 1) rh = 1;
    }
    *rdw = rw;
    *rdh = rh;
    return true;
}

bool picco_comics_gif_gray(const uint8_t *data, size_t len,
                           uint8_t *gray, int W, int H,
                           uint32_t *sums, uint16_t *counts,
                           uint8_t *lzw);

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

/* Feed source strip by index (0 = newest in the feed, Older = +1).
 * Fetches/caches the feed (1 h RAM cache), downloads the strip to
 * /sdcard/comics/<slug>/<yyyymmdd>-<hash>.<ext> + .txt sidecar,
 * prunes to PICCO_COMICS_CACHE_KEEP; with no network it serves the
 * cached folder newest-first. Same return contract as
 * picco_comics_load: 0 ok, 1 undecodable, -1 failed. out->num is
 * index+1, out->total the feed/cache size. */
int picco_feed_comic_load(int feed, int index, picco_comic_t *out,
                          char *img_path, size_t img_path_cap,
                          char *err, size_t err_cap);
/* Warm the cache for the next Older strip (feed already parsed). */
void picco_feed_comic_prefetch(int feed, int index);
/* Current manifest index of a shown feed strip stem, or -1 when
 * unknown/pruned. Feed positions are indices, so a prepended
 * strip shifts them all: resolve by stem before stepping, like
 * picco_smbc_index_of. Falls back to cached-folder order when
 * no manifest exists yet (pre-manifest cache). */
int picco_feed_index_of(int feed, const char *stem);
/* Negative-cache a feed strip whose cached image turned out not
 * to decode (render UNDECODABLE only, never transient): removes
 * the image, writes <stem>.bad with the canonical reason, so
 * revisits auto-skip instantly instead of re-decoding. */
void picco_feed_comic_mark_bad(int feed, const char *img_path,
                               const char *reason);

/* 2x zoom render centred at cx/cy permille of the fitted comic
 * (double-tap finger centre, like manga). Same tri-state. */
picco_comic_render_t picco_comics_render_bw1_zoom(const char *img_path,
                                                  uint8_t *bw1, int w, int h,
                                                  int cx, int cy);

#ifdef __cplusplus
}
#endif
