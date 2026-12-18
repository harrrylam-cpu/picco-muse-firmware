/*
 * USB drive mode: export the microSD to a computer over USB-C (TinyUSB
 * mass storage). The card belongs to the computer while this is on;
 * /sdcard is unmounted and sync/sleep are blocked. Ejecting on the
 * computer (or toggling off) hands the card back and remounts it.
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PICCO_USBDRIVE_OFF = 0,
    PICCO_USBDRIVE_WAITING,    /* on, no computer has mounted it yet */
    PICCO_USBDRIVE_CONNECTED,  /* a computer has it mounted */
} picco_usbdrive_state_t;

picco_usbdrive_state_t picco_usbdrive_state(void);

/* Turn drive mode on/off. Enable refuses (ESP_ERR_INVALID_STATE) while a
 * sync, phone upload or OTA install is running; *why (if given) gets a
 * short reason for the toast. Blocking: unmounts/remounts the card. */
esp_err_t picco_usbdrive_set(bool enable, const char **why);

/* UI task poll: true once after the computer ejected and the card was
 * handed back (so the UI can toast + relist). */
bool picco_usbdrive_poll_ejected(void);

#ifdef __cplusplus
}
#endif
