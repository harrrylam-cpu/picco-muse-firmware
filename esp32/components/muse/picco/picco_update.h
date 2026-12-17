/*
 * BOOX Picco: over-the-air firmware updates.
 *
 * Every push to the firmware branch publishes a rolling GitHub prerelease,
 * "picco-latest", with latest.json + picco-firmware.bin. This module checks it,
 * streams the image straight into the spare app slot (ota_1 or ota_0), checks
 * its SHA-256 and signature, and boots it. A new image is on trial: if it
 * doesn't stay up for a minute across 3 start-ups, the Picco goes back to the
 * previous one by itself.
 *
 * It needs the two-slot partition table (devices/partitions_boox_picco.csv,
 * flashed once over USB at 0x8000). On the old one-slot table it says so and
 * USB flashing still works as before.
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
    bool ota_ready;      /* the two-slot table is in place */
    bool staged;         /* unused, kept for older callers */
    int progress;        /* 0..100 while installing */
    char latest_version[40];
    char status[96];
} picco_update_status_t;

/* Set "owner/repo"; stored in NVS. Default: harrrylam-cpu/picco-muse-firmware. */
esp_err_t picco_update_set_repo(const char *owner_repo);

/* Async: fetch latest.json and compare with the running build. */
esp_err_t picco_update_check_start(void);
/* Async: check, download into the spare slot, verify, switch and restart.
 * quiet: restart via a 1 s deep sleep, so it comes back on the sleep screen. */
esp_err_t picco_update_install_start(bool quiet);
/* Blocking check + install (for a background task that's already running). */
esp_err_t picco_update_install_blocking(bool quiet);
esp_err_t picco_update_download_start(void);   /* = install_start(false) */
void picco_update_get_status(picco_update_status_t *out);

/* Early at start-up (UI task): count trial boots, roll back after 3 failed ones. */
void picco_update_boot_check(void);
/* The new build works (a minute up, or a good sync): end its trial. */
void picco_update_mark_healthy(void);

#ifdef __cplusplus
}
#endif
