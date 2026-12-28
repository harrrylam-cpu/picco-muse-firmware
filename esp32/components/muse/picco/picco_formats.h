/*
 * BOOX Picco — EPUB / PDF / CBZ format support.
 *
 *  EPUB : spine -> plain UTF-8 text cache on microSD, then read by the text reader.
 *  PDF  : best-effort text extraction (Flate streams, simple fonts). Scanned or
 *         CID-font PDFs cannot be read on-device: convert to EPUB/CBZ on the sync side.
 *  CBZ  : ZIP of JPEG pages, decoded + scaled to 480x800 grayscale.
 *         PNG/WebP pages are not decoded on-device yet (convert to JPEG first).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "picco_epub_prog.h"

#ifdef __cplusplus
extern "C" {
#endif

bool picco_fmt_is_epub(const char *path);
bool picco_fmt_is_pdf(const char *path);
bool picco_fmt_is_cbz(const char *path);

/* Convert an EPUB or PDF into a cached .txt file on the SD card (reuses an
 * existing cache). Writes the cache path to out_path. */
esp_err_t picco_fmt_to_text_cache(const char *src_path, char *out_path, size_t cap);

/* Progressive EPUB open (Harry 2026-12-21: first/current chapter first,
 * the rest converts in the background; a mid-book resume never
 * reconverts earlier chapters). A partial conversion lives in
 * <cache>.prog + <cache>.meta; <cache>.txt appears only when the book
 * is fully converted, so a partial cache is never served as whole.
 * PDFs still convert whole (no spine to walk). */
typedef struct {
    bool complete;          /* .txt holds the whole book */
    bool partial;           /* .prog holds a converted prefix */
    bool truncated;         /* converted text is knowingly partial
                             * (PDF streams failed / budget): never
                             * mark finished, preserve deep places */
    bool stalled;           /* background gave up on a chapter (retry on demand) */
    size_t converted_bytes; /* bytes the reader may trust in the cache file */
    size_t est_total;       /* honest total: exact when complete, ~estimate partial */
    int spine_done;
    int spine_total;
} picco_fmt_prog_info_t;

/* Open the text cache for reading, converting only the first chunk
 * (or, when a partial cache already exists and cover_offset is past
 * it after a torn rollback, forward until the saved place is
 * covered). Writes the readable cache path (.txt or .prog). */
esp_err_t picco_fmt_open_cache(const char *src_path, size_t cover_offset,
                               char *out_path, size_t cap,
                               picco_fmt_prog_info_t *info);

/* Convert forward from the partial cache until complete, *stop is
 * set (checked inside chapters too), or a chapter stalls. progress
 * fires after every committed chapter. urgent = Harry is waiting at
 * the converted end: no inter-chapter yield, longer chapter budget,
 * and the stall attempt count resets. */
esp_err_t picco_fmt_convert_rest(const char *src_path, volatile bool *stop,
                                 bool urgent,
                                 void (*progress)(void *,
                                                  const picco_fmt_prog_info_t *),
                                 void *ctx);

/* Cache state without converting. False when no cache exists yet. */
bool picco_fmt_prog_info(const char *src_path, picco_fmt_prog_info_t *info,
                         char *read_path, size_t cap);

/* Chapter mark offsets recorded in the meta journal (0 for legacy
 * complete caches, which the reader scans lazily instead). */
int picco_fmt_prog_chapters(const char *src_path, uint32_t *chaps, int cap);

/* An EPUB picture page ("\x01IMG <path>" line in the text cache): a BW1 bitmap
 * in PSRAM (caller free()s it). */
bool picco_fmt_load_picture(const char *path, uint8_t **bw1, int *w, int *h);

/* Removes an EPUB/PDF's text cache and its picture pages. The cache
 * key folds in the source size+mtime, so a caller deleting the book
 * must capture those BEFORE removal and pass them to
 * picco_fmt_forget_stat after it lands; picco_fmt_forget stats the
 * source itself and no-ops once the book is gone. */
void picco_fmt_forget(const char *src_path);
void picco_fmt_forget_stat(const char *src_path, size_t size, long mtime);

/* Bound the text cache: keep the newest keep_sets book sets
 * (.txt/.prog + sidecars + picture pages, deleted whole so no
 * sidecar orphans), drop orphan staging sets (.part/.bak/.pim with
 * no live cache), at most max_delete sets of each kind per call so
 * a quiet wake stays short. Cover .bw1 files are never touched.
 * Reading position is path-keyed, so a pruned book just reconverts
 * progressively on next open. Quiet-wake only: never while a book
 * may be open or converting. Returns sets deleted. */
int picco_fmt_prune_cache(int keep_sets, int max_delete);

/* A JPEG (bytes in memory) decoded and fitted to a 480x800 gray page. */
esp_err_t picco_fmt_jpeg_page(const uint8_t *jpg, size_t len, uint8_t *gray_480x800);

/* A JPEG or PNG fitted into W x H gray (W x H bytes): a zoomed page is 960 x 1600. */
esp_err_t picco_fmt_image_sized(const uint8_t *img, size_t len, uint8_t *gray, int W, int H);
/* PNG page streamed from SD (no whole-file copy: big manga PNGs
 * OOMed PSRAM beside the decode buffers). Adam7 supported. */
esp_err_t picco_fmt_png_file_sized(const char *path, uint8_t *gray, int W, int H);
/* JPEG streamed from SD (no whole-file copy). Baseline only. */
esp_err_t picco_fmt_jpeg_file_sized(const char *path, uint8_t *gray, int W, int H);
/* JPEG streamed from SD straight into a 480x800 bw1 bitmap, strip
 * by strip: no gray page buffer, no whole file, no full decode
 * buffer (tens of KB total). ESP_ERR_NOT_SUPPORTED for landscape
 * spreads / EXIF-rotated pages: caller falls back to gray. */
esp_err_t picco_fmt_jpeg_file_bw1(const char *path, uint8_t *bw1);
/* PNG streamed from SD row by row straight into a 480x800 bw1
 * bitmap: no gray page, no whole file, no full decode buffer
 * (tens of KB). ESP_ERR_NOT_SUPPORTED for interlaced/landscape
 * pages: caller falls back to the checked gray path. */
esp_err_t picco_fmt_png_file_bw1(const char *path, uint8_t *bw1);
esp_err_t picco_cbz_render_page_sized(int idx, uint8_t *gray, int W, int H);

/* CBZ comic/manga archives */
esp_err_t picco_cbz_open(const char *path);
void picco_cbz_close(void);
int picco_cbz_page_count(void);
/* Image pages past the 1024-page cap were dropped on open. */
bool picco_cbz_truncated(void);
const char *picco_cbz_page_name(int idx);   /* entry basename, "" if none */
/* Whole entry bytes for page idx (caller frees), NULL on failure.
 * For formats the page decoder does not take itself (GIF pages go
 * through the Comics decoder in the reader). */
uint8_t *picco_cbz_extract_page(int idx, size_t *len);
/* Decode page idx into a caller-supplied 480*800 8-bit grayscale buffer. */
esp_err_t picco_cbz_render_page(int idx, uint8_t *gray_480x800);
/* The first page of the previous (dir < 0) or next chapter, a chapter being a
 * folder inside the archive; with one folder, 10 pages back or on. */
int picco_cbz_chapter_page(int page, int dir);

/* A w x h 1-bit cover (FreeInk BW1: rows of (w+7)/8 bytes, MSB first, set bit =
 * ink) for an EPUB, CBZ, manga folder or JPEG; cached on the card.
 * ESP_ERR_NOT_FOUND when the item has no JPEG cover. */
esp_err_t picco_fmt_cover_bw1(const char *path, bool is_dir, uint8_t *bw1, int w, int h);

#ifdef __cplusplus
}
#endif
