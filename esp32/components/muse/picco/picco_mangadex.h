/*
 * BOOX Picco — MangaDex native source (approved queue item 2), slice 1a:
 * the pure, host-testable core. No allocation, no ESP-IDF dependencies.
 * The HTTP/UI slices build on these records; nothing calls this yet, so
 * the build ships dark.
 *
 * English is the default (and for v1 only) chapter language; guest
 * access, no account. External chapters (externalUrl set, pages == 0)
 * are listed but never downloaded.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_MD_UUID_LEN 36

/* One chapter as the feed reports it, trimmed to what the UI and the
 * downloader need. Strings are NUL-terminated and truncated to fit. */
typedef struct {
    char id[PICCO_MD_UUID_LEN + 1]; /* chapter UUID */
    char volume[12];                /* "" when unknown */
    char chapter[16];               /* "" for oneshots */
    char title[64];                 /* chapter title, may be "" */
    char group[48];                 /* scanlation group credit, may be "" */
    uint16_t pages;                 /* 0 = external / not downloadable */
    bool external;
} picco_md_chapter_t;

/* Collapse duplicate releases of the same chapter (numeric chapter
 * strings normalized, so "1"/"1.0"/"01" collapse; non-numeric by
 * string). Volumes must match (normalized, "01" == "1") or one side
 * must omit the volume — Vol.1 Ch.1 and Vol.2 Ch.1 are different
 * chapters and both survive. Keep the downloadable release with the
 * most pages; an external release only survives when no downloadable
 * one exists. Oneshots (chapter == "") are never collapsed. Compacts
 * in place, preserves first-seen order of the surviving slots'
 * chapter keys. Returns the new count. */
size_t picco_md_dedupe_chapters(picco_md_chapter_t *ch, size_t count);

/* Sort ascending by volume (when both sides have a numeric volume),
 * then chapter number ("2" < "10" < "10.5"); oneshots and
 * non-numeric chapters sort last, stable among themselves. */
void picco_md_sort_chapters(picco_md_chapter_t *ch, size_t count);

/* Make a series/group name safe as one FAT path component: strips
 * / \ : * ? " < > | and control chars, collapses whitespace, trims
 * leading/trailing dots and spaces, never returns "" or "." or ".."
 * (falls back to "Unknown"). UTF-8 bytes pass through. Returns length. */
size_t picco_md_safe_name(const char *in, char *out, size_t cap);

/* Display strings from the API (series/chapter titles, group,
 * status): normalize invisible blanks in place — NBSP and narrow
 * NBSP read as a space, ZWSP/BOM/word-joiner/soft-hyphen drop,
 * ZWNJ/ZWJ keep their joining behaviour. ASCII/C1 controls get
 * the same treatment (whitespace controls read as a space, the
 * rest drop). Without this they draw as tofu and a ZWSP-only
 * title shadows the real localized one. */
void picco_md_clean_str(char *s);
/* True when s carries anything visible: not empty, not only
 * whitespace, and not only invisible blanks (see above). */
bool picco_md_str_usable(const char *s);

/* Chapter folder name the library parser understands, e.g.
 * "Vol.01 Ch.0001 (en) [Box]" / "Ch.0010.50 (en)" / "Oneshot (en) [Box]".
 * A non-empty non-numeric chapter keeps its name ("Ch.extra (en) [Box]")
 * so distinct extras never share a folder. Returns false (out = "")
 * when cap is too small. */
bool picco_md_chapter_folder(const picco_md_chapter_t *ch,
                             char *out, size_t cap);

/* Data-saver page URL: "<base>/data-saver/<hash>/<file>". base must be
 * https:// (the @Home node), hash/file must be single components (no
 * '/', no ".."). Returns false on any violation or small cap. */
bool picco_md_page_url(const char *base, const char *hash,
                       const char *file, char *out, size_t cap);

/* Slice 1d pure helpers. The series component is capped at 64 chars so
 * "/sdcard/manga/<series>/<chapter>/NNN.jpg.part" always fits the
 * 192-char paths the reader/UI use; the full path is built with a
 * truncation check, never silently clipped into a different folder. */
#define PICCO_MD_SERIES_COMPONENT_MAX 64
bool picco_md_chapter_path(const char *series_title,
                           const picco_md_chapter_t *ch,
                           char *out, size_t cap);

/* Real page extension from an @Home filename, lowercased ("jpg",
 * "jpeg", "png" — the formats the manga reader decodes). Anything
 * else (webp/gif/no extension/traversal) returns false: such a page
 * is skipped, never saved under a lying name. */
bool picco_md_page_ext(const char *file, char *out, size_t cap);

/* What the first bytes of a page say it is. The reader's tjpgd is
 * baseline-only, so progressive pages are skipped at download time
 * instead of saved broken; PNG (incl. Adam7) and GIF (Comics
 * decoder, whole-file capped) render. */
typedef enum {
    PICCO_MD_IMG_UNKNOWN = 0, /* not JPEG/PNG/GIF, or header incomplete */
    PICCO_MD_IMG_JPEG,        /* baseline (SOF0): decodable */
    PICCO_MD_IMG_JPEG_OTHER,  /* progressive/extended SOF: not decodable */
    PICCO_MD_IMG_PNG,         /* non-interlaced: decodable */
    PICCO_MD_IMG_PNG_INTERLACED,
    PICCO_MD_IMG_GIF,        /* GIF87a/89a: decodable within size cap */
} picco_md_img_t;
picco_md_img_t picco_md_sniff_image(const uint8_t *head, size_t len);

/* True only for https://api.mangadex.org (optional :443) URLs.
 * Every API request and every redirect hop must pass this, so the
 * Bearer token can never be carried to another host or downgraded. */
bool picco_md_api_url_ok(const char *url);

/* One series from search. Title prefers English, then romaji, then
 * whatever localized title the API returns first. */
typedef struct {
    char id[PICCO_MD_UUID_LEN + 1];
    char title[96];
    char status[16];      /* ongoing/completed/hiatus/cancelled, may be "" */
    char last_chapter[16]; /* may be "" */
    uint16_t year;         /* 0 = unknown */
} picco_md_series_t;

/* Slice 1b (device only; ESP_PLATFORM): HTTPS search + English chapter
 * feed against api.mangadex.org, guest access. Both return the entry
 * count (>= 0) or -1 with a short message in err (when provided).
 * Chapters are fetched newest-first, paginated at limit=100 up to
 * max_out raw entries, then deduped and sorted; pass a generous
 * max_out for long series. A successful but incomplete chapter list
 * (raw cap hit, or the connection dropped mid-feed) still returns its
 * count with err set to a "showing newest / partial list" note, so
 * callers should show err whenever it is non-empty.
 * A 429 is reported, never retried in a tight loop. */
/* adult=true: contentRating erotica+pornographic ONLY (Harry's
 * 18+ chip, never mixed into normal); false: safe+suggestive. */
int picco_md_search(const char *query, bool adult,
                    picco_md_series_t *out,
                    size_t max_out, char *err, size_t err_cap);
/* No-typing browse: order = followedCount (Popular) /
 * latestUploadedChapter (Latest) / rating (Top) / createdAt (New);
 * tag = genre UUID or NULL. Same return contract as search. */
int picco_md_browse(const char *order, const char *tag, bool adult,
                    picco_md_series_t *out, size_t max_out,
                    char *err, size_t err_cap);
int picco_md_chapters(const char *series_id, bool adult,
                      picco_md_chapter_t *out,
                      size_t max_out, char *err, size_t err_cap);
/* Chapters truncation rule: the earliest-first feed is capped at
 * max_out stored releases. Truncated when valid releases were
 * dropped mid-page (dropped > 0 — offset still reaches total, so
 * offset alone misses it), when the feed total says more pages
 * remain unscanned, or when total is unknown and a full last page
 * filled the cap exactly. */
static inline bool picco_md_chapters_truncated(int total, size_t offset,
                                               size_t stored, size_t max_out,
                                               size_t last_raw,
                                               size_t dropped)
{
    if (dropped > 0) return true;
    if (total >= 0) return offset < (size_t)total;
    return stored >= max_out && last_raw >= 100;
}
/* Device-side auth: credentials from SD
 * /sdcard/.picco_state/mangadex.txt, four lines in order:
 * client_id, client_secret, username, password (key=value also
 * accepted). Never logged. Token cached in RAM only. When the file
 * is absent, guest access; when present but auth fails, public browsing falls back to
 * guest (labelled in UI, auth retries after 5 min); Follows
 * still reports the login failure. Follows returns followed
 * series with latest English chapters, newest first, deduped. */
bool picco_md_has_creds(void);
/* Pure label rule: creds on file but the last login fell back to
 * guest and no valid token is cached. Malformed-file and encode
 * failures set the guest note with no retry window, so the window
 * must not gate this — otherwise the header claims "signed in"
 * while browsing as guest. */
static inline bool picco_md_guest_label(bool guest_note, bool has_creds,
                                        bool has_valid_token)
{
    return guest_note && has_creds && !has_valid_token;
}
/* Pure login rule (Harry 2026-12-20): public browsing is
 * guest-first — it must not wait on or fail with the login POST
 * (a dead/slow auth host blanked the whole app as "unreachable").
 * Only /user/ endpoints (Follows) attempt login; a valid cached
 * token is used everywhere. */
static inline bool picco_md_login_needed(bool user_endpoint,
                                         bool has_valid_token)
{
    return user_endpoint && !has_valid_token;
}
/* Follows paging rule: the follows feed lists chapters, not series,
 * so one mass-uploaded series can fill a whole page and hide every
 * other followed series. Fetch another page while the series list
 * is unfilled, the last page came back full, the feed total (when
 * known, -1 otherwise) is not exhausted, and fewer than
 * PICCO_MD_FOLLOWS_SCAN_MAX chapters have been scanned. */
#define PICCO_MD_FOLLOWS_SCAN_MAX 500
static inline bool picco_md_follows_more(size_t series, size_t max_out,
                                         size_t raw_page, size_t page_limit,
                                         size_t scanned, int total)
{
    if (series >= max_out) return false;
    if (raw_page < page_limit) return false;
    if (scanned >= PICCO_MD_FOLLOWS_SCAN_MAX) return false;
    if (total >= 0 && scanned >= (size_t)total) return false;
    return true;
}
/* Login failed: public browsing runs as guest. UI labels this
 * honestly instead of claiming "signed in". */
bool picco_md_login_failed(void);
int picco_md_follows(picco_md_series_t *out, size_t max_out,
                     char *err, size_t err_cap);

/* Slice 1d (device only): download one chapter's data-saver pages via
 * @Home into /sdcard/manga/<Series>/<chapter folder>/NNN.<ext>, one
 * .part + rename per page. Existing complete pages are kept (resume);
 * undecodable pages (progressive JPEG, interlaced PNG, unknown format)
 * are skipped and counted, never saved. A 429 from the API or an
 * @Home node aborts immediately with a clear err (no retry loop).
 * The dataSaver list length is authoritative for the page count
 * (capped at 1024), not the feed's pages field.
 *
 * progress (may be NULL) is called after each page settles and
 * roughly per chunk while one is in flight; return false to cancel
 * (the in-flight .part is removed, finished pages stay for resume).
 *
 * Returns 0 when every page was saved/resumed/skipped, 1 for a
 * partial result (cancelled, or a page failed — err says why, tap
 * again to resume), -1 when nothing could start (err set). result
 * (may be NULL) always receives the counts and the chapter dir. */
typedef struct {
    int total;     /* dataSaver pages */
    int saved;     /* downloaded this run */
    int resumed;   /* already complete on the card */
    int skipped;   /* undecodable format, not saved */
    bool cancelled;
    char dir[192]; /* chapter folder on the card */
} picco_md_dl_result_t;
typedef bool (*picco_md_progress_cb)(void *ctx, int done, int total);
int picco_md_download_chapter(const char *series_title,
                              const picco_md_chapter_t *ch,
                              picco_md_progress_cb progress, void *ctx,
                              picco_md_dl_result_t *result,
                              char *err, size_t err_cap);

#ifdef __cplusplus
}
#endif
