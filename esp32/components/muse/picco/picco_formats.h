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

#ifdef __cplusplus
extern "C" {
#endif

bool picco_fmt_is_epub(const char *path);
bool picco_fmt_is_pdf(const char *path);
bool picco_fmt_is_cbz(const char *path);

/* Convert an EPUB or PDF into a cached .txt file on the SD card (reuses an
 * existing cache). Writes the cache path to out_path. */
esp_err_t picco_fmt_to_text_cache(const char *src_path, char *out_path, size_t cap);

/* An EPUB picture page ("\x01IMG <path>" line in the text cache): a BW1 bitmap
 * in PSRAM (caller free()s it). */
bool picco_fmt_load_picture(const char *path, uint8_t **bw1, int *w, int *h);

/* Removes an EPUB/PDF's text cache and its picture pages (before deleting the book). */
void picco_fmt_forget(const char *src_path);

/* A JPEG (bytes in memory) decoded and fitted to a 480x800 gray page. */
esp_err_t picco_fmt_jpeg_page(const uint8_t *jpg, size_t len, uint8_t *gray_480x800);

/* A JPEG or PNG fitted into W x H gray (W x H bytes): a zoomed page is 960 x 1600. */
esp_err_t picco_fmt_image_sized(const uint8_t *img, size_t len, uint8_t *gray, int W, int H);
/* PNG page streamed from SD (no whole-file copy: big manga PNGs
 * OOMed PSRAM beside the decode buffers). Adam7 supported. */
esp_err_t picco_fmt_png_file_sized(const char *path, uint8_t *gray, int W, int H);
esp_err_t picco_cbz_render_page_sized(int idx, uint8_t *gray, int W, int H);

/* CBZ comic/manga archives */
esp_err_t picco_cbz_open(const char *path);
void picco_cbz_close(void);
int picco_cbz_page_count(void);
/* Image pages past the 1024-page cap were dropped on open. */
bool picco_cbz_truncated(void);
const char *picco_cbz_page_name(int idx);   /* entry basename, "" if none */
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
