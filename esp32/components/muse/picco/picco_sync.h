/*
 * Google Drive + Google Apps Script (GAS) HTTPS delta sync client for BOOX Picco.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool running;
    bool ok;            /* the last finished sync reached the script */
    bool automatic;     /* started by auto-sync, not by a press */
    int downloaded;
    int total;
    int done;          /* items checked/downloaded so far this sync */
    int eta_s;         /* about seconds left, -1 = don't know yet */
    int rate_x10;      /* items/sec x10 */
    uint32_t seq;       /* bumps when a sync finishes */
    char status[96];
} picco_sync_status_t;

/* GAS URL and a key are both set. */
bool picco_sync_configured(void);

/* Like picco_sync_start(), but marked as automatic (no screen of its own). */
esp_err_t picco_sync_start_auto(void);

/* Unix time of the last good sync, 0 if never (or the clock wasn't set then). */
uint32_t picco_sync_last_time(void);

/* HTTPS GET into a PSRAM buffer (NUL-terminated), NULL on error or non-200. Free with free(). */
char *picco_http_get(const char *url, int timeout_ms);
/* As picco_http_get, but the wall-clock deadline is also capped
 * at deadline_us (0 = no cap): a multi-call job under one heavy
 * claim bounds its whole hold, not just each call. */
char *picco_http_get_deadline(const char *url, int timeout_ms,
                              int64_t deadline_us);

/* GET <gas>?action=<action>&token=...<extra>; extra starts with '&' or is NULL. */
char *picco_gas_get(const char *action, const char *extra, int timeout_ms);
char *picco_gas_get_deadline(const char *action, const char *extra,
                             int timeout_ms, int64_t deadline_us);

/* Load GAS URL/token from /sdcard/picco_config.json (falling back to NVS;
 * stale catalog-server keys in the file are ignored). */
void picco_sync_load_config(void);

/* Save GAS URL and bearer token to NVS. */
esp_err_t picco_sync_set_credentials(const char *gas_url, const char *gas_token);
void picco_sync_get_credentials(char *gas_url, size_t url_cap, char *gas_token, size_t tok_cap);

/* Start an asynchronous delta sync task (fetches manifest, downloads
 * new Books/Manga/saved news files, syncs NTP). Never fetches RSS
 * feeds: retired 2026-12-19, Dash News replaces them. */
esp_err_t picco_sync_start(void);

/* Download ONE tapped item only (Harry: awake sync is item-only,
 * never the full library): manifest filtered to rel_prefix (a book
 * file or a manga series/chapter folder, no leading slash), no
 * news, no mirror deletions. */
esp_err_t picco_sync_start_item(const char *rel_prefix);

/* Stop a running sync cleanly (Harry): the current chunk finishes,
 * the .part file is kept, no deletions are mirrored, status reads
 * "Sync stopped - tap Sync to resume". No-op if not running. */
void picco_sync_stop(void);

/* Pause a running sync for a live dash turn (Harry log f601ee1: sync
 * + dash together starved DMA and held link.register 55 s+). The
 * sync task parks between items/chunks with its TLS connection
 * closed; resume hands it back. No-op when not running. */
void picco_sync_pause_for_dash(bool pause);
bool picco_sync_paused_for_dash(void);   /* parked, TLS closed */

/* Query current sync progress/status. */
void picco_sync_get_status(picco_sync_status_t *out);

#ifdef __cplusplus
}
#endif
