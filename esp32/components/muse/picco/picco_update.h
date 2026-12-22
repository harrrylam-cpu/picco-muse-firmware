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

#define PICCO_UPDATE_VERSIONS_MAX 8

/* How long sleep may wait on a running install before giving up on
 * it. Must cover the install's own worst case - check retries
 * (~1.5 min) + open retry + the 8 min download deadline - or deep
 * sleep lands mid-flash-write on a slow-but-healthy download. */
#define PICCO_UPDATE_INSTALL_WAIT_S (12 * 60)

typedef struct {
    char version[40];   /* full: "2026-12-18-951+abc1234" */
    char name[24];      /* date-time name "2026-12-18-951" ("" = derive) */
    char commit[16];    /* sha7, small for support */
    bool is_running;
    bool is_pinned;
} picco_update_version_t;

typedef struct {
    bool running;
    bool update_available;
    bool ota_ready;      /* the two-slot table is in place */
    bool staged;         /* unused, kept for older callers */
    int progress;        /* 0..100 while installing */
    char latest_version[40];
    char status[96];
    /* Version revert / pinning. */
    char current_version[40];
    char prev_version[40];   /* build in the other OTA slot, "" if none/invalid */
    bool prev_available;
    char pin_version[40];    /* "" = follow latest */
    int version_count;       /* entries from versions.json (newest first) */
    picco_update_version_t versions[PICCO_UPDATE_VERSIONS_MAX];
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

/* Revert: boot the build already in the other OTA slot (no download), and
 * pin to it so hourly auto-update doesn't immediately re-upgrade. The
 * reverted build goes on trial: if it fails 3 start-ups we come back. */
esp_err_t picco_update_revert_previous_start(void);
/* Install versions[index] from versions.json (same SHA/size/board checks as
 * latest) and pin to it. Async; restarts on success. */
esp_err_t picco_update_install_version_start(int index);
/* Pin to a version ("" or NULL = unpin, follow latest). NVS-backed; safe to
 * call from the UI task (flash write goes via the internal stack). */
esp_err_t picco_update_set_pin(const char *version);

/* Early at start-up (UI task): count trial boots, roll back after 3 failed ones. */
void picco_update_boot_check(void);
/* The new build works (a minute up, or a good sync): end its trial. */
void picco_update_mark_healthy(void);
/* Same, bypassing the 10 s failed-retry throttle: last chance
 * before deep sleep reverts an unblessed trial build. */
void picco_update_bless_before_sleep(void);

#ifdef __cplusplus
}
#endif
