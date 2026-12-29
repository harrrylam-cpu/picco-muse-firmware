/*
 * BOOX Picco — minimal read-only ZIP reader (EPUB / CBZ containers).
 * Supports "stored" (0) and "deflate" (8) entries, ZIP64 directory
 * records/extras for archives that fit the size caps; no encryption.
 */
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_ZIP_MAX_ENTRY_BYTES (8 * 1024 * 1024)

typedef struct {
    char name[256];   /* scanlation paths past 159 chars were blanked: page silently missing */
    uint32_t lh_off;
    uint32_t csize;
    uint32_t usize;
    uint32_t crc;        /* central-directory CRC-32, 0 = unknown */
    uint16_t method;
    uint16_t flags;   /* general-purpose: bit 0 = encrypted */
} picco_zip_entry_t;

typedef struct {
    FILE *f;
    picco_zip_entry_t *ents; /* PSRAM */
    int count;
    /* A blanked entry (name dropped at open) whose raw name was a
     * manga page: CBZ open reports truncated, so the chapter
     * cannot mark finished over a page it never listed. */
    bool blanked_image;
} picco_zip_t;

esp_err_t picco_zip_open(picco_zip_t *z, const char *path);
void picco_zip_close(picco_zip_t *z);

/* Case-insensitive exact name lookup. Returns entry index or -1. */
int picco_zip_find(const picco_zip_t *z, const char *name);

/* Spare bytes every picco_inflate_mem output buffer must hold past
 * out_len: the ROM tinfl writes 3 bytes past what it reports for
 * length codes 286/287 (muse_ui_fb.c TINFL_OUT_SPARE). */
#define PICCO_INFLATE_OUT_SPARE 8
/* tinfl_decompress_mem_to_mem with its ~11 KB decompressor on the heap, not the
 * stack (the UI task's stack can't spare it). out must have
 * PICCO_INFLATE_OUT_SPARE spare bytes past out_len. A stream cut
 * short fails (HAS_MORE_INPUT) instead of reading past its end. */
size_t picco_inflate_mem(void *out, size_t out_len, const void *in, size_t in_len, int flags);
/* As above; *oom set when the decompressor alloc failed (transient),
 * so callers don't bake the failure into caches as corrupt content. */
size_t picco_inflate_mem_oom(void *out, size_t out_len, const void *in, size_t in_len, int flags, bool *oom);

/* Extract an entry into a NUL-terminated PSRAM buffer. Caller free()s it. */
uint8_t *picco_zip_extract(const picco_zip_t *z, int idx, size_t *out_len);
/* As above; *oom set on allocation failure (transient), clear on
 * deterministic refusal (encrypted/corrupt/oversize/mismatch). */
uint8_t *picco_zip_extract_oom(const picco_zip_t *z, int idx, size_t *out_len, bool *oom);

#ifdef __cplusplus
}
#endif
