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

/* CBZ comic/manga archives */
esp_err_t picco_cbz_open(const char *path);
void picco_cbz_close(void);
int picco_cbz_page_count(void);
/* Decode page idx into a caller-supplied 480*800 8-bit grayscale buffer. */
esp_err_t picco_cbz_render_page(int idx, uint8_t *gray_480x800);

#ifdef __cplusplus
}
#endif
