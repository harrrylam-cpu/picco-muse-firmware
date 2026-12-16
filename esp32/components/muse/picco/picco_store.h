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
/* Async: fetch a dashboard app's text (at most 4 KB). */
esp_err_t picco_store_fetch_text_start(const char *url);
const char *picco_store_text(void);

typedef struct {
    bool busy;
    char status[96];
    uint32_t seq;   /* bumps on every change */
} picco_store_status_t;
void picco_store_get_status(picco_store_status_t *out);

#ifdef __cplusplus
}
#endif
