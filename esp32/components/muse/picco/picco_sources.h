/*
 * Picco sources: the news feeds you read from. Stale catalog-kind
 * entries in a saved list are ignored (no catalog surface).
 *
 * The list lives in your Apps Script (it fetches the feeds), with a copy on the
 * card at /sdcard/.picco_state/sources.json so the Picco knows it offline.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_SOURCES_MAX 48

typedef struct {
    char id[24];
    char name[40];
    char kind[12];      /* "news"; stale "catalog" entries ignored */
    char note[72];      /* a short line on what it is */
    char url[192];
    char search[192];   /* stale catalog search URL, unused */
    bool on;
    bool fav;           /* starred: shown first */
    bool custom;        /* added by you, not a suggestion */
} picco_source_t;

typedef struct {
    bool busy;
    bool ok;
    uint32_t seq;       /* bumps when the list or the status changes */
    char msg[72];
} picco_sources_status_t;

/* Read the card's copy of the list (call once at start-up). */
void picco_sources_load_cache(void);

/* Fetch the list from the script and save the card's copy. Blocks: worker tasks only. */
bool picco_sources_refresh_blocking(void);

/* In the background: fetch the list; switch one on or off; add a feed by URL. */
esp_err_t picco_sources_refresh_start(void);
esp_err_t picco_sources_set_start(const char *id, bool on);
esp_err_t picco_sources_fav_start(const char *id, bool fav);
esp_err_t picco_sources_add_start(const char *url);

void picco_sources_get_status(picco_sources_status_t *out);

/* Read the list: hold the lock while you look at the entries. */
void picco_sources_lock(void);
void picco_sources_unlock(void);
int picco_sources_count(void);
const picco_source_t *picco_sources_get(int idx);

#ifdef __cplusplus
}
#endif
