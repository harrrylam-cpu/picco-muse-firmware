/* Host tests for picco_btremote.c pure keymap/report logic.
 *   cc -Wall -Wextra -Werror -DPICCO_BTREMOTE_HOST_TEST -I.. \
 *      test_picco_btremote.c ../picco_btremote.c -o /tmp/t && /tmp/t
 */
#include "picco_btremote.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static uint16_t consumer_usage(picco_bt_key_t k)
{
    picco_bt_report_t r;
    if (!picco_bt_key_press(k, &r)) return 0;
    CHECK(r.id == PICCO_BT_REPORT_CONSUMER);
    CHECK(r.len == PICCO_BT_CONSUMER_LEN);
    return (uint16_t)(r.d[0] | (r.d[1] << 8));
}

static uint8_t keyboard_usage(picco_bt_key_t k)
{
    picco_bt_report_t r;
    if (!picco_bt_key_press(k, &r)) return 0;
    CHECK(r.id == PICCO_BT_REPORT_KEYBOARD);
    CHECK(r.len == PICCO_BT_KEYBOARD_LEN);
    CHECK(r.d[0] == 0 && r.d[1] == 0);          /* no modifiers */
    for (int i = 3; i < PICCO_BT_KEYBOARD_LEN; i++) CHECK(r.d[i] == 0);
    return r.d[2];
}

int main(void)
{
    /* Every key labelled, pressable, releasable to all-zero. */
    for (int k = 0; k < PICCO_BT_KEY_COUNT; k++) {
        CHECK(picco_bt_key_label((picco_bt_key_t)k)[0]);
        picco_bt_report_t press, release;
        CHECK(picco_bt_key_press((picco_bt_key_t)k, &press));
        picco_bt_key_release(&press, &release);
        CHECK(release.id == press.id && release.len == press.len);
        for (int i = 0; i < release.len; i++) CHECK(release.d[i] == 0);
    }
    picco_bt_report_t r;
    CHECK(!picco_bt_key_press(PICCO_BT_KEY_COUNT, &r));
    CHECK(!picco_bt_key_press((picco_bt_key_t)-1, &r));
    CHECK(!picco_bt_key_press(PICCO_BT_KEY_ENTER, NULL));
    CHECK(picco_bt_key_label(PICCO_BT_KEY_COUNT)[0] == '?');

    /* Consumer usages (HID usage tables, page 0x0C). */
    CHECK(consumer_usage(PICCO_BT_KEY_PLAY_PAUSE) == 0x00CD);
    CHECK(consumer_usage(PICCO_BT_KEY_NEXT_TRACK) == 0x00B5);
    CHECK(consumer_usage(PICCO_BT_KEY_PREV_TRACK) == 0x00B6);
    CHECK(consumer_usage(PICCO_BT_KEY_VOL_UP) == 0x00E9);
    CHECK(consumer_usage(PICCO_BT_KEY_VOL_DOWN) == 0x00EA);
    CHECK(consumer_usage(PICCO_BT_KEY_MUTE) == 0x00E2);
    CHECK(consumer_usage(PICCO_BT_KEY_HOME) == 0x0223);
    CHECK(consumer_usage(PICCO_BT_KEY_BACK) == 0x0224);
    /* Camera shutter is Vol+ on Android/iOS. */
    CHECK(consumer_usage(PICCO_BT_KEY_CAMERA) ==
          consumer_usage(PICCO_BT_KEY_VOL_UP));

    /* Keyboard usages (page 0x07). */
    CHECK(keyboard_usage(PICCO_BT_KEY_PAGE_UP) == 0x4B);
    CHECK(keyboard_usage(PICCO_BT_KEY_PAGE_DOWN) == 0x4E);
    CHECK(keyboard_usage(PICCO_BT_KEY_RIGHT) == 0x4F);
    CHECK(keyboard_usage(PICCO_BT_KEY_LEFT) == 0x50);
    CHECK(keyboard_usage(PICCO_BT_KEY_DOWN) == 0x51);
    CHECK(keyboard_usage(PICCO_BT_KEY_UP) == 0x52);
    CHECK(keyboard_usage(PICCO_BT_KEY_ENTER) == 0x28);
    CHECK(keyboard_usage(PICCO_BT_KEY_ESC) == 0x29);
    CHECK(keyboard_usage(PICCO_BT_KEY_SPACE) == 0x2C);
    CHECK(keyboard_usage(PICCO_BT_KEY_TAB) == 0x2B);

    /* Report map: both collections, report IDs 1 and 2, balanced. */
    CHECK(picco_bt_report_map_len > 40);
    int collections = 0, ends = 0, ids = 0;
    for (size_t i = 0; i < picco_bt_report_map_len; i++) {
        if (picco_bt_report_map[i] == 0xA1) collections++;
        if (picco_bt_report_map[i] == 0xC0) ends++;
        if (picco_bt_report_map[i] == 0x85 && i + 1 < picco_bt_report_map_len) {
            ids++;
            CHECK(picco_bt_report_map[i + 1] == PICCO_BT_REPORT_KEYBOARD ||
                  picco_bt_report_map[i + 1] == PICCO_BT_REPORT_CONSUMER);
        }
    }
    CHECK(collections == 2 && ends == 2 && ids == 2);
    /* Every usage we send fits the consumer logical max (1023). */
    for (int k = 0; k < PICCO_BT_KEY_COUNT; k++) {
        picco_bt_report_t p;
        CHECK(picco_bt_key_press((picco_bt_key_t)k, &p));
        if (p.id == PICCO_BT_REPORT_CONSUMER)
            CHECK((p.d[0] | (p.d[1] << 8)) <= 1023);
    }

    if (failures) printf("%d failures\n", failures);
    else printf("btremote: all ok\n");
    return failures != 0;
}
