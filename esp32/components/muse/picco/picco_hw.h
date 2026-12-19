/*
 * BOOX Picco hardware control & system services API.
 * Shared between board_boox_picco.c, board_boox_picco_eink.cpp, and picco/ UI/apps.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"
#include "picco_sd.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Frontlight (I2C @ 0x38, dual-channel warm/cool LED driver) */
/* set(): Harry's level -- persisted to NVS (debounced commit) and
 * restored at boot before UI, so it survives sleep, crash and safe
 * mode. apply_temp(): hardware only, never persisted and never
 * changes the saved level (safe-mode readability, slide-switch off,
 * quiet wakes). flush(): commit any pending debounced save now. */
esp_err_t picco_frontlight_set(uint8_t brightness_pct, uint8_t warm_pct);
esp_err_t picco_frontlight_apply_temp(uint8_t brightness_pct, uint8_t warm_pct);
void picco_frontlight_flush(void);
void picco_frontlight_get(uint8_t *brightness_pct, uint8_t *warm_pct);

/* Physical slide switch (GPIO6, active-low = ON/down) */
bool picco_slide_switch_on(void);

/* Hardware PCF8563 RTC (@ 0x51) + NTP synchronization */
esp_err_t picco_rtc_read(struct tm *out_tm);
esp_err_t picco_rtc_write(const struct tm *in_tm);
void picco_ntp_sync_now(void);
/* Epoch of the last NTP sync this boot (0 = never; clock may still be
 * RTC-restored). Header shows "~" when stale (>48 h or never). */
int64_t picco_ntp_last_sync(void);

/* microSD card (4-bit SDMMC mounted at /sdcard) */
bool picco_sd_mounted(void);
/* Why the card is/isn't usable: empty slot vs inserted-but-exFAT vs
 * USB drive mode, so the UI never tells Harry to insert a card that
 * is already in the slot. */
picco_sd_state_t picco_sd_state_now(void);
esp_err_t picco_sd_remount(void);
esp_err_t picco_sd_unmount(void);

/* Power management: enter deep sleep keeping current E-Ink frame on screen.
 * Wakes on Power button (GPIO2) or Page-Turn buttons (GPIO21 / GPIO9). */
void picco_enter_deep_sleep(void);
/* The timer wake for the next deep sleep (0: none, only the Power button wakes it). */
void picco_sleep_set_timer(uint64_t us);

/* E-Ink 4-level grayscale presentation helper for Manga pages (480x800 2-bpp or 8-bpp) */
esp_err_t picco_eink_present_gray4(const uint8_t *gray8_480x800);
void picco_eink_force_clean_next(void);
void picco_eink_set_clean_interval(int pages);
int picco_eink_get_clean_interval(void);

/* USB-C Mass Storage toggle (exports microSD over USB-C; reboots/remounts on exit) */
bool picco_usbmsc_active(void);
esp_err_t picco_usbmsc_set(bool enable);

#ifdef __cplusplus
}
#endif
