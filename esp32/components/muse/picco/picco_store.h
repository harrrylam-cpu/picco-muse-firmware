/*
 * BOOX Picco — the Picco Store: a JSON catalog of apps and content packs,
 * downloaded over HTTPS, checked against SHA-256, installed on the microSD.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_STORE_MAX 32
#define PICCO_APPS_DIR "/sdcard/apps"

typedef struct {
    char id[32];
    char name[48];
    char kind[16];      /* app, feeds, catalog, sleep */
    char desc[96];
    char url[200];
    char sha256[65];
    uint32_t size;
    bool installed;
} picco_store_item_t;

/* Async: fetch the catalog (index.json) to the card. */
esp_err_t picco_store_refresh_start(void);
/* The cached catalog, with installed flags. */
int picco_store_items(picco_store_item_t *out, int max);
/* Async: download, verify and install catalog item idx. */
esp_err_t picco_store_install_start(int idx);
esp_err_t picco_store_remove(int idx);
/* Async: fetch a dashboard/weather app's text (at most 4 KB).
 * kind is "dashboard" or "weather": each keeps its own cache file,
 * loaded text and status, so one app never shows the other's page
 * while loading or after a failed refresh. */
esp_err_t picco_store_fetch_text_start(const char *url);
esp_err_t picco_store_fetch_text_start_as(const char *url, const char *kind);
const char *picco_store_text(void);
const char *picco_store_text_for(const char *kind);
/* Load kind's saved text into RAM (no fetch), for showing the cache
 * when a refresh is gated by another job. No-op while busy. */
bool picco_store_load_cached_text(const char *kind);

typedef struct {
    bool busy;
    char status[96];
    uint32_t seq;   /* bumps on every change */
} picco_store_status_t;
/* UI-task tick: abandon a store/weather worker hung past its
 * budget (gen-invalidated; a late worker touches nothing). */
void picco_store_abandon_if_hung(void);
void picco_store_get_status(picco_store_status_t *out);
void picco_store_get_status_for(const char *kind, picco_store_status_t *out);

#ifdef __cplusplus
}
#endif
