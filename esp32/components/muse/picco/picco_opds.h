/*
 * OPDS 1.2 Catalog Browser & Direct Downloader for BOOX Picco.
 * Supports legitimate free/community catalogs (Project Gutenberg,
 * Standard Ebooks new releases, Open Library/Archive public domain,
 * Wikisource) and self-hosted Calibre-Web / Komga / Kavita servers.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_OPDS_MAX_SERVERS 12  /* 4 built-in + custom sources.txt */
#define PICCO_OPDS_MAX_ENTRIES 24

typedef struct {
    char name[40];
    char url[192];
    char search_tmpl[192];  /* URL containing "{q}", or "" = no search */
} picco_opds_server_t;

typedef struct {
    char title[80];
    char author[48];
    char href[224];
    bool is_download;       /* true = acquisition link (.epub/.cbz), false = sub-feed */
} picco_opds_entry_t;

void picco_opds_init(void);
int picco_opds_server_count(void);
int picco_opds_sources_bad(void);  /* malformed sources.txt lines */
/* Add a catalog after the built-in ones (skipped if the URL is already listed or the list is full). */
bool picco_opds_add_server(const char *name, const char *url, const char *search_tmpl);
const picco_opds_server_t *picco_opds_get_server(int idx);

/* Fetch an OPDS feed or search URL synchronously (call from worker task). */
esp_err_t picco_opds_fetch(const char *url, picco_opds_entry_t *out, int max_out, int *out_count);
esp_err_t picco_opds_search(int server_idx, const char *query,
                            picco_opds_entry_t *out, int max_out, int *out_count);

/* Download an acquisition URL directly to /sdcard/books/ (or /sdcard/manga/ if .cbz). */
/* already (optional): same-size copy already on the card, nothing fetched. */
esp_err_t picco_opds_download(const picco_opds_entry_t *entry, char *saved_path, size_t path_cap,
                              bool *already);

#ifdef __cplusplus
}
#endif
