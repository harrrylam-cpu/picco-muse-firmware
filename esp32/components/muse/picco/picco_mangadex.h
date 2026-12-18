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
int picco_md_search(const char *query, picco_md_series_t *out,
                    size_t max_out, char *err, size_t err_cap);
int picco_md_chapters(const char *series_id, picco_md_chapter_t *out,
                      size_t max_out, char *err, size_t err_cap);

#ifdef __cplusplus
}
#endif
