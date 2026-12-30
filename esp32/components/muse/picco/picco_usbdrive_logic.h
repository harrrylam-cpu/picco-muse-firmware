/*
 * BOOX Picco — pure USB drive-mode state/action logic (host-testable).
 * picco_usbdrive.c owns TinyUSB/SDMMC; this header owns what a given
 * combination of flags means to the rest of the firmware.
 */
#pragma once

#include <stdbool.h>

/* Values match picco_usbdrive_state_t in picco_usbdrive.h (which the
 * host test cannot include: it pulls in esp_err.h). */
enum {
    PICCO_USBDRIVE_LOGIC_OFF = 0,
    PICCO_USBDRIVE_LOGIC_WAITING = 1,
    PICCO_USBDRIVE_LOGIC_CONNECTED = 2,
};

enum {
    PICCO_USBDRIVE_ACTION_NONE = 0,
    PICCO_USBDRIVE_ACTION_ENABLE = 1,
    PICCO_USBDRIVE_ACTION_DISABLE = 2,
};

/* Leftover TinyUSB pieces from a failed enable/disable (driver still
 * installed and/or storage not deleted, s_on already false, /sdcard
 * still unmounted) must not read as OFF: the OTA, sync and sleep
 * guards all key on state != OFF, so OFF there let an update install
 * or the device sleep while the computer could still hold the card.
 * WAITING keeps every guard closed until teardown succeeds. */
static inline int picco_usbdrive_logic_state(bool transition, bool on,
                                             bool leftover, bool mounted)
{
    if (transition) return PICCO_USBDRIVE_LOGIC_WAITING;
    if (!on) return leftover ? PICCO_USBDRIVE_LOGIC_WAITING
                             : PICCO_USBDRIVE_LOGIC_OFF;
    return mounted ? PICCO_USBDRIVE_LOGIC_CONNECTED
                   : PICCO_USBDRIVE_LOGIC_WAITING;
}

/* After a failed enable, /sdcard may only remount once BOTH TinyUSB
 * pieces are gone: a surviving storage object still holds the card
 * (and its SDMMC host), so remounting on driver-uninstall alone gave
 * one card two FAT owners and cleared the usbmsc flag for hotplug.
 * Leftover pieces keep the flag armed; toggle-off retries teardown
 * and remounts on success (drive_disable). */
static inline bool picco_usbdrive_logic_remount_ok(bool driver_installed,
                                                   bool storage_present)
{
    return !driver_installed && !storage_present;
}

/* Toggle-off with leftover pieces is a teardown retry, not a no-op:
 * the old enable == s_on check returned ESP_OK and left the driver
 * installed and the card unmounted with no way back but toggling on. */
static inline int picco_usbdrive_logic_action(bool enable, bool on,
                                              bool leftover)
{
    if (enable) return on ? PICCO_USBDRIVE_ACTION_NONE
                          : PICCO_USBDRIVE_ACTION_ENABLE;
    return (!on && !leftover) ? PICCO_USBDRIVE_ACTION_NONE
                              : PICCO_USBDRIVE_ACTION_DISABLE;
}

/* Manual toggle-off while a computer has the card mounted vanishes
 * it mid-write with no eject: one misclick could corrupt the card
 * the computer is copying to. Refuse until ejected on the computer
 * (the eject path itself calls drive_disable directly, not set).
 * WAITING (on, not mounted) still toggles off, and a leftover
 * teardown retry (on already false) is never refused, so there is
 * always a way back. */
static inline bool picco_usbdrive_logic_disable_refused(bool enable,
                                                        bool on,
                                                        bool mounted)
{
    return !enable && on && mounted;
}
