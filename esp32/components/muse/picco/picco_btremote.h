/* BT Remote: the Picco as a BLE HID keyboard / media remote.
 *
 * Pure keymap + report builders (no BLE stack) so host tests cover
 * them; picco_btremote.c also owns the NimBLE HID service beside
 * phone setup. Harry: "Do it" (Bluetooth remote mode, no ring).
 *
 * Two HID collections in one report map:
 *   report 1: keyboard (8-byte boot-style report, no boot protocol)
 *   report 2: consumer control (2-byte usage, media keys)
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_BT_REPORT_KEYBOARD 1
#define PICCO_BT_REPORT_CONSUMER 2
#define PICCO_BT_KEYBOARD_LEN 8
#define PICCO_BT_CONSUMER_LEN 2

typedef enum {
    PICCO_BT_KEY_PLAY_PAUSE = 0,
    PICCO_BT_KEY_NEXT_TRACK,
    PICCO_BT_KEY_PREV_TRACK,
    PICCO_BT_KEY_VOL_UP,
    PICCO_BT_KEY_VOL_DOWN,
    PICCO_BT_KEY_MUTE,
    PICCO_BT_KEY_HOME,
    PICCO_BT_KEY_BACK,
    PICCO_BT_KEY_CAMERA,      /* consumer Vol+ : Android/iOS shutter */
    PICCO_BT_KEY_PAGE_UP,
    PICCO_BT_KEY_PAGE_DOWN,
    PICCO_BT_KEY_UP,
    PICCO_BT_KEY_DOWN,
    PICCO_BT_KEY_LEFT,
    PICCO_BT_KEY_RIGHT,
    PICCO_BT_KEY_ENTER,
    PICCO_BT_KEY_ESC,
    PICCO_BT_KEY_SPACE,
    PICCO_BT_KEY_TAB,
    PICCO_BT_KEY_COUNT
} picco_bt_key_t;

/* One HID input report waiting to go to the host (id not in d[]). */
typedef struct {
    uint8_t id;
    uint8_t len;
    uint8_t d[PICCO_BT_KEYBOARD_LEN];
} picco_bt_report_t;

const char *picco_bt_key_label(picco_bt_key_t key);
/* Press report for key; false for an out-of-range key. */
bool picco_bt_key_press(picco_bt_key_t key, picco_bt_report_t *out);
/* Matching release (all-zero) report for a press report. */
void picco_bt_key_release(const picco_bt_report_t *press,
                          picco_bt_report_t *out);

extern const uint8_t picco_bt_report_map[];
extern const size_t picco_bt_report_map_len;

/* ---- NimBLE HID service (firmware only; host tests skip these) ---- */
#ifndef PICCO_BTREMOTE_HOST_TEST
struct ble_gatt_svc_def;
struct ble_gap_event;

/* The HID + Battery services, for muse_ble's shared GATT database.
 * Registered at boot but hidden until remote mode shows them, so
 * phones never see a HID device (or a pairing prompt) unasked. */
const struct ble_gatt_svc_def *picco_btremote_services(void);
/* Every GAP event on the shared connection (connect/enc/subscribe). */
void picco_btremote_gap_event(struct ble_gap_event *ev);
/* Show/hide the HID service and arm/disarm sending. */
void picco_btremote_set_visible(bool visible);
bool picco_btremote_visible(void);
/* Encrypted link + host subscribed to both reports: taps can land. */
bool picco_btremote_ready(void);
bool picco_btremote_connected(void);
/* Press+release one key; false if not ready / stack had no room. */
bool picco_btremote_send(picco_bt_key_t key);
#endif

#ifdef __cplusplus
}
#endif
