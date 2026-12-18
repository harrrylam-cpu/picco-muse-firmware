/* MemoMind glasses HUD client + companion Maps share receiver.
 *
 * GM wire contract (memomind-open/plugin-open-platform docs):
 * frame = FA, 24-bit BE logical length (whole message incl. header
 * and sum), event id, service, command, TLV body, 16-bit additive
 * sum (BE) of all preceding bytes. Fragmented messages repeat the
 * 7-byte header per physical frame; TLVs may cross fragments.
 * HUD app messages: service 0F cmd 28, INT16 channel TLV
 * (07 00 00 02 cc cc) + BYTES TLV (01 + 24-bit length + payload).
 * Web Bridge channels: 1 clear, 2 text, 4 delete.
 * Glasses GATT: write 0x2021, notify 0x2022 (subscribe first).
 *
 * Pure codec/share logic is host-tested; BLE parts firmware-only.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_GM_SVC_APP 0x0F
#define PICCO_GM_CMD_APP 0x28
#define PICCO_GM_CH_CLEAR 1
#define PICCO_GM_CH_TEXT 2
#define PICCO_GM_CH_DELETE 4
#define PICCO_GM_HDR 7
#define PICCO_GM_MAX_LOGICAL 4096

uint16_t picco_gm_sum(const uint8_t *d, size_t n);
/* Build one logical app message. Returns length or 0. */
size_t picco_gm_build_app(uint8_t event, uint16_t channel,
                          const uint8_t *payload, size_t plen,
                          uint8_t *out, size_t cap);
/* Physical frames needed at max_frame bytes per BLE write. */
int picco_gm_frame_count(size_t logical_len, size_t max_frame);
/* Copy frame idx (header repeated, own sum). Returns length or 0. */
size_t picco_gm_frame_at(const uint8_t *logical, size_t logical_len,
                         size_t max_frame, int idx,
                         uint8_t *out, size_t cap);
/* Validate a physical frame: FA, length field, sum. */
bool picco_gm_frame_valid(const uint8_t *d, size_t n);
/* Channel payloads. Text: id x y w h border radius utf8... */
size_t picco_gm_text_payload(uint8_t id, uint16_t x, uint16_t y,
                             uint16_t w, uint16_t h,
                             const char *utf8, uint8_t *out, size_t cap);
size_t picco_gm_clear_payload(uint8_t *out, size_t cap);

/* ---- Companion share receiver (Maps link / destination) ---- */
#define PICCO_SHARE_MAX 512
typedef struct {
    char buf[PICCO_SHARE_MAX + 1];
    size_t len;
    bool overflow;
} picco_share_rx_t;
void picco_share_rx_init(picco_share_rx_t *rx);
/* Append a BLE write chunk; true when a full line (\n) arrived.
 * One line per write: bytes after the newline in the same chunk
 * are dropped, and the caller resets state after each line. */
bool picco_share_rx_feed(picco_share_rx_t *rx, const uint8_t *d, size_t n);
/* Accept: https Maps link (google./maps.app.goo.gl/goo.gl) or a
 * plain destination (printable, 2..200 chars, no controls). */
bool picco_share_valid(const char *s);

#ifndef PICCO_GLASSES_HOST_TEST
struct ble_gatt_svc_def;
struct ble_gap_event;
/* Share GATT service (0xFFF0/0xFFF1 write), hidden unless share
 * mode is on (no silent BLE: Harry toggles it on the Glasses page). */
const struct ble_gatt_svc_def *picco_glasses_services(void);
void picco_glasses_gap_event(struct ble_gap_event *ev);
bool picco_glasses_share_wants_adv(void);
void picco_glasses_share_set(bool on);
bool picco_glasses_share_on(void);
/* Scan/connect MemoMind, subscribe 0x2022, push clear+text.
 * Async worker; false if busy. Status via picco_glasses_status. */
bool picco_glasses_send_text(const char *text);
bool picco_glasses_busy(void);
const char *picco_glasses_status(void);
/* Pending shared destination from /sdcard/maps/pending.txt. */
bool picco_glasses_pending(char *out, size_t cap);
#endif
#ifdef __cplusplus
}
#endif
