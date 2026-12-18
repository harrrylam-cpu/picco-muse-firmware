/*
 * BOOX Picco — cached API cards for the lock rotation.
 *
 * Keyless, small-JSON fetchers only (Harry: no location awareness,
 * Vancouver hardcoded; no API keys in the repo):
 *   weather  Open-Meteo forecast        (Vancouver, hourly)
 *   air      Open-Meteo air quality     (Vancouver, hourly)
 *   markets  Frankfurter CAD/USD rate   (daily reference, 12 h)
 * Stocks have no truly keyless source in 2026 (Stooq keyed), so
 * live quotes come through Harry's Apps Script (GOOGLEFINANCE,
 * action=stocks) into /sdcard/.picco_state/stocks.txt hourly;
 * pre-deploy/offline the game keeps its starter snapshot. Tides (CHS IWLS,
 * keyless) need a verified station code + hilo shape first.
 *
 * Fetch discipline: one background task, sequential GETs, only for
 * stale caches, started by the UI only during quiet sync / awake
 * idle and only when the heavy-job gate is clear. Results are
 * trimmed to card text and cached on SD with a fetch timestamp;
 * the lock screen reads cache only, offline, with staleness shown.
 * Any failure keeps the previous cache. No cache, no card.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef PICCO_APICARDS_HOST_TEST
#include "esp_err.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PICCO_API_WEATHER = 0,
    PICCO_API_AIR,
    PICCO_API_MARKETS,
    PICCO_API_STOCKS,   /* not a card: live quotes -> stocks.txt */
    PICCO_API_COUNT,
} picco_api_kind_t;

/* Pure parsers: provider JSON -> card body/sub text. False on any
 * shape surprise (missing fields, wrong types, absurd values);
 * the caller then keeps the old cache. Host-tested. */
bool picco_api_parse_weather(const char *json, char *body, size_t body_cap,
                             char *sub, size_t sub_cap);
bool picco_api_parse_air(const char *json, char *body, size_t body_cap,
                         char *sub, size_t sub_cap);
bool picco_api_parse_fx(const char *json, char *body, size_t body_cap,
                        char *sub, size_t sub_cap);
/* Live stock quotes from Apps Script GOOGLEFINANCE: plain text
 * "SYMBOL,price,epoch" lines. Validates >=4 sane lines; the raw
 * text is cached as stocks.txt for the Stocks game. Pure. */
bool picco_api_parse_stocks(const char *text);

/* Cache file format: "<epoch>\n<body>\n<sub>\n". Pure parse. */
bool picco_api_parse_cache(const char *text, int64_t *epoch,
                           char *body, size_t body_cap,
                           char *sub, size_t sub_cap);

/* "just now" / "25m ago" / "3h ago" / "2d ago" for a cache epoch.
 * Clock unset or cache from the future: "cached". */
void picco_api_age_label(int64_t epoch, int64_t now, char *out, size_t cap);

#ifndef PICCO_APICARDS_HOST_TEST
/* Start the sequential fetcher for whichever caches are stale.
 * ESP_ERR_INVALID_STATE if already running / no SD / nothing stale. */
esp_err_t picco_apicards_refresh_start(void);
bool picco_apicards_busy(void);
/* Any cache missing or past its refresh age (clock permitting). */
bool picco_apicards_stale(void);
/* Read one cached card. False when no usable cache exists. */
bool picco_apicards_read(picco_api_kind_t kind, char *body, size_t body_cap,
                         char *sub, size_t sub_cap, int64_t *epoch_out);
#endif

#ifdef __cplusplus
}
#endif
