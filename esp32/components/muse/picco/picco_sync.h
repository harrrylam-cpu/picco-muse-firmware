/*
 * Google Drive + Google Apps Script (GAS) HTTPS delta sync client for BOOX Picco.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool running;
    int downloaded;
    int total;
    char status[96];
} picco_sync_status_t;

/* Load GAS URL/token & OPDS servers from /sdcard/picco_config.json (falling back to NVS). */
void picco_sync_load_config(void);

/* Save GAS URL and bearer token to NVS. */
esp_err_t picco_sync_set_credentials(const char *gas_url, const char *gas_token);
void picco_sync_get_credentials(char *gas_url, size_t url_cap, char *gas_token, size_t tok_cap);

/* Start an asynchronous delta sync task (fetches manifest, downloads new News/Books/Manga, syncs NTP). */
esp_err_t picco_sync_start(bool refresh_rss_first);

/* Query current sync progress/status. */
void picco_sync_get_status(picco_sync_status_t *out);

#ifdef __cplusplus
}
#endif
