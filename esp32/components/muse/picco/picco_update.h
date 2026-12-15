/*
 * BOOX Picco — firmware update client (GitHub Releases -> microSD -> verify -> apply).
 *
 * The release workflow publishes latest.json + picco-firmware.bin. This module
 * checks latest.json, downloads the image to /sdcard/.picco_update/, verifies
 * its SHA-256, and marks it pending. Applying a pending image is done by the
 * `safeboot` partition flow (see picco_update_apply).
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
    bool update_available;
    bool staged; /* downloaded + SHA-256 verified, waiting to be applied */
    char latest_version[32];
    char status[96];
} picco_update_status_t;

/* Set "owner/repo" (e.g. "yourname/picco-firmware"); stored in NVS. Also read
 * from "update_repo" in /sdcard/picco_config.json. */
esp_err_t picco_update_set_repo(const char *owner_repo);

/* Async: fetch latest.json and compare against the running app version. */
esp_err_t picco_update_check_start(void);
/* Async: download + verify the newest image (runs a check first if needed). */
esp_err_t picco_update_download_start(void);
void picco_update_get_status(picco_update_status_t *out);

/* Reboot into the recovery partition to flash the staged image.
 * Returns an error (and does nothing) if no verified image is staged. */
esp_err_t picco_update_apply(void);

#ifdef __cplusplus
}
#endif
