/* BT Remote: keymap/report map (pure) + the NimBLE HID service.
 * See picco_btremote.h. The service rides muse_ble's companion
 * registration (one NimBLE host, one connection, bonds in NVS);
 * it is hidden until Harry opens Apps -> BT Remote, so no phone
 * ever gets a surprise HID pairing prompt. */
#include "picco_btremote.h"

#include <string.h>

/* Consumer page (0x0C) usages. */
#define CONS_PLAY_PAUSE 0x00CD
#define CONS_NEXT_TRACK 0x00B5
#define CONS_PREV_TRACK 0x00B6
#define CONS_VOL_UP     0x00E9
#define CONS_VOL_DOWN   0x00EA
#define CONS_MUTE       0x00E2
#define CONS_AC_HOME    0x0223
#define CONS_AC_BACK    0x0224

/* Keyboard page (0x07) usages. */
#define KB_ENTER     0x28
#define KB_ESC       0x29
#define KB_TAB       0x2B
#define KB_SPACE     0x2C
#define KB_PAGE_UP   0x4B
#define KB_PAGE_DOWN 0x4E
#define KB_RIGHT     0x4F
#define KB_LEFT      0x50
#define KB_DOWN      0x51
#define KB_UP        0x52

typedef struct {
    const char *label;
    uint8_t report_id;
    uint16_t usage;
} bt_key_def_t;

static const bt_key_def_t KEYS[PICCO_BT_KEY_COUNT] = {
    [PICCO_BT_KEY_PLAY_PAUSE] = { "Play / Pause", PICCO_BT_REPORT_CONSUMER, CONS_PLAY_PAUSE },
    [PICCO_BT_KEY_NEXT_TRACK] = { "Next >>",      PICCO_BT_REPORT_CONSUMER, CONS_NEXT_TRACK },
    [PICCO_BT_KEY_PREV_TRACK] = { "<< Prev",      PICCO_BT_REPORT_CONSUMER, CONS_PREV_TRACK },
    [PICCO_BT_KEY_VOL_UP]     = { "Vol +",        PICCO_BT_REPORT_CONSUMER, CONS_VOL_UP },
    [PICCO_BT_KEY_VOL_DOWN]   = { "Vol -",        PICCO_BT_REPORT_CONSUMER, CONS_VOL_DOWN },
    [PICCO_BT_KEY_MUTE]       = { "Mute",         PICCO_BT_REPORT_CONSUMER, CONS_MUTE },
    [PICCO_BT_KEY_HOME]       = { "Home",         PICCO_BT_REPORT_CONSUMER, CONS_AC_HOME },
    [PICCO_BT_KEY_BACK]       = { "Back",         PICCO_BT_REPORT_CONSUMER, CONS_AC_BACK },
    /* Camera apps take Vol+ as the shutter on Android and iOS. */
    [PICCO_BT_KEY_CAMERA]     = { "Camera",       PICCO_BT_REPORT_CONSUMER, CONS_VOL_UP },
    [PICCO_BT_KEY_PAGE_UP]    = { "Page Up",      PICCO_BT_REPORT_KEYBOARD, KB_PAGE_UP },
    [PICCO_BT_KEY_PAGE_DOWN]  = { "Page Down",    PICCO_BT_REPORT_KEYBOARD, KB_PAGE_DOWN },
    [PICCO_BT_KEY_UP]         = { "Up",           PICCO_BT_REPORT_KEYBOARD, KB_UP },
    [PICCO_BT_KEY_DOWN]       = { "Down",         PICCO_BT_REPORT_KEYBOARD, KB_DOWN },
    [PICCO_BT_KEY_LEFT]       = { "Left",         PICCO_BT_REPORT_KEYBOARD, KB_LEFT },
    [PICCO_BT_KEY_RIGHT]      = { "Right",        PICCO_BT_REPORT_KEYBOARD, KB_RIGHT },
    [PICCO_BT_KEY_ENTER]      = { "Enter",        PICCO_BT_REPORT_KEYBOARD, KB_ENTER },
    [PICCO_BT_KEY_ESC]        = { "Esc",          PICCO_BT_REPORT_KEYBOARD, KB_ESC },
    [PICCO_BT_KEY_SPACE]      = { "Space",        PICCO_BT_REPORT_KEYBOARD, KB_SPACE },
    [PICCO_BT_KEY_TAB]        = { "Tab",          PICCO_BT_REPORT_KEYBOARD, KB_TAB },
};

const char *picco_bt_key_label(picco_bt_key_t key)
{
    return (unsigned)key < PICCO_BT_KEY_COUNT ? KEYS[key].label : "?";
}

bool picco_bt_key_press(picco_bt_key_t key, picco_bt_report_t *out)
{
    if (!out || (unsigned)key >= PICCO_BT_KEY_COUNT) return false;
    memset(out, 0, sizeof(*out));
    out->id = KEYS[key].report_id;
    if (out->id == PICCO_BT_REPORT_CONSUMER) {
        out->len = PICCO_BT_CONSUMER_LEN;
        out->d[0] = (uint8_t)(KEYS[key].usage & 0xFF);
        out->d[1] = (uint8_t)(KEYS[key].usage >> 8);
    } else {
        out->len = PICCO_BT_KEYBOARD_LEN;
        out->d[2] = (uint8_t)KEYS[key].usage;   /* no modifiers */
    }
    return true;
}

void picco_bt_key_release(const picco_bt_report_t *press,
                          picco_bt_report_t *out)
{
    memset(out, 0, sizeof(*out));
    out->id = press->id;
    out->len = press->len;
}

/* Report map: keyboard (id 1) + consumer control (id 2). */
const uint8_t picco_bt_report_map[] = {
    /* Keyboard */
    0x05, 0x01,        /* Usage Page (Generic Desktop) */
    0x09, 0x06,        /* Usage (Keyboard) */
    0xA1, 0x01,        /* Collection (Application) */
    0x85, PICCO_BT_REPORT_KEYBOARD, /* Report ID (1) */
    0x05, 0x07,        /*   Usage Page (Keyboard) */
    0x19, 0xE0,        /*   Usage Minimum (Left Control) */
    0x29, 0xE7,        /*   Usage Maximum (Right GUI) */
    0x15, 0x00,        /*   Logical Minimum (0) */
    0x25, 0x01,        /*   Logical Maximum (1) */
    0x75, 0x01,        /*   Report Size (1) */
    0x95, 0x08,        /*   Report Count (8) */
    0x81, 0x02,        /*   Input (Data,Var,Abs) modifiers */
    0x95, 0x01,        /*   Report Count (1) */
    0x75, 0x08,        /*   Report Size (8) */
    0x81, 0x01,        /*   Input (Const) reserved */
    0x95, 0x06,        /*   Report Count (6) */
    0x75, 0x08,        /*   Report Size (8) */
    0x15, 0x00,        /*   Logical Minimum (0) */
    0x26, 0xFF, 0x00,  /*   Logical Maximum (255) */
    0x05, 0x07,        /*   Usage Page (Keyboard) */
    0x19, 0x00,        /*   Usage Minimum (0) */
    0x29, 0xFF,        /*   Usage Maximum (255) */
    0x81, 0x00,        /*   Input (Data,Array) keys */
    0xC0,              /* End Collection */
    /* Consumer control */
    0x05, 0x0C,        /* Usage Page (Consumer) */
    0x09, 0x01,        /* Usage (Consumer Control) */
    0xA1, 0x01,        /* Collection (Application) */
    0x85, PICCO_BT_REPORT_CONSUMER, /* Report ID (2) */
    0x15, 0x00,        /*   Logical Minimum (0) */
    0x26, 0xFF, 0x03,  /*   Logical Maximum (1023) */
    0x19, 0x00,        /*   Usage Minimum (0) */
    0x2A, 0xFF, 0x03,  /*   Usage Maximum (1023) */
    0x75, 0x10,        /*   Report Size (16) */
    0x95, 0x01,        /*   Report Count (1) */
    0x81, 0x00,        /*   Input (Data,Array) */
    0xC0,              /* End Collection */
};
const size_t picco_bt_report_map_len = sizeof(picco_bt_report_map);

#ifndef PICCO_BTREMOTE_HOST_TEST

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "muse_state.h"
#include "nimble/nimble_port.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "picco.btremote";

#define UUID_HID_SERVICE    0x1812
#define UUID_BATTERY_SVC    0x180F
#define UUID_BATTERY_LEVEL  0x2A19
#define UUID_HID_INFO       0x2A4A
#define UUID_REPORT_MAP     0x2A4B
#define UUID_HID_CTRL_POINT 0x2A4C
#define UUID_REPORT         0x2A4D
#define UUID_PROTOCOL_MODE  0x2A4E
#define UUID_REPORT_REF     0x2908
#define REPORT_TYPE_INPUT   1

typedef struct { uint8_t id, type; } report_ref_t;
static const report_ref_t REF_KEYBOARD = { PICCO_BT_REPORT_KEYBOARD, REPORT_TYPE_INPUT };
static const report_ref_t REF_CONSUMER = { PICCO_BT_REPORT_CONSUMER, REPORT_TYPE_INPUT };

static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_handle[3];            /* by report id (1, 2) */
static bool s_sub[3];
static bool s_encrypted;
static volatile bool s_visible;
static uint8_t s_protocol_mode = 1;     /* report protocol only */
static uint8_t s_last[3][PICCO_BT_KEYBOARD_LEN];

static bool apply_visibility(void)
{
    uint16_t svc;
    if (ble_gatts_find_svc(BLE_UUID16_DECLARE(UUID_HID_SERVICE), &svc) != 0)
        return false;
    return ble_gatts_svc_set_visibility(svc, s_visible ? 1 : 0) == 0;
}

/* Visibility flips run on the NimBLE host task (the ATT attribute
 * lists aren't locked); same pattern as mg_hogp.c. */
static struct ble_npl_event s_vis_ev;
static bool s_vis_ev_ready;

static void visibility_event(struct ble_npl_event *ev)
{
    (void)ev;
    if (s_conn != BLE_HS_CONN_HANDLE_NONE && apply_visibility())
        ble_svc_gatt_changed(0x0001, 0xFFFF);
}

void picco_btremote_set_visible(bool visible)
{
    if (visible == s_visible) return;
    s_visible = visible;
    if (!s_vis_ev_ready) {
        ble_npl_event_init(&s_vis_ev, visibility_event, NULL);
        s_vis_ev_ready = true;
    }
    /* Nobody connected: the next connect applies it before discovery.
     * Connected: queue it on the host task + Service Changed. */
    if (s_conn != BLE_HS_CONN_HANDLE_NONE)
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_vis_ev);
    ESP_LOGI(TAG, "HID remote %s", visible ? "shown" : "hidden");
}

bool picco_btremote_visible(void) { return s_visible; }
bool picco_btremote_connected(void)
{
    return s_conn != BLE_HS_CONN_HANDLE_NONE;
}
bool picco_btremote_ready(void)
{
    return s_visible && s_encrypted &&
           s_conn != BLE_HS_CONN_HANDLE_NONE &&
           s_sub[PICCO_BT_REPORT_KEYBOARD] &&
           s_sub[PICCO_BT_REPORT_CONSUMER];
}

static int ref_access(uint16_t conn, uint16_t attr,
                      struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn; (void)attr;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_DSC)
        return BLE_ATT_ERR_UNLIKELY;
    const report_ref_t *r = arg;
    uint8_t v[2] = { r->id, r->type };
    return os_mbuf_append(ctxt->om, v, sizeof(v)) == 0
               ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int report_access(uint16_t conn, uint16_t attr,
                         struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn; (void)attr;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR)
        return BLE_ATT_ERR_UNLIKELY;
    const report_ref_t *r = arg;
    size_t len = r->id == PICCO_BT_REPORT_KEYBOARD
                     ? PICCO_BT_KEYBOARD_LEN : PICCO_BT_CONSUMER_LEN;
    return os_mbuf_append(ctxt->om, s_last[r->id], len) == 0
               ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int hid_access(uint16_t conn, uint16_t attr,
                      struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn; (void)attr; (void)arg;
    switch (ble_uuid_u16(ctxt->chr->uuid)) {
    case UUID_HID_INFO: {
        static const uint8_t info[4] = { 0x11, 0x01, 0x00, 0x02 };
        return os_mbuf_append(ctxt->om, info, sizeof(info)) == 0
                   ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    case UUID_REPORT_MAP:
        return os_mbuf_append(ctxt->om, picco_bt_report_map,
                              picco_bt_report_map_len) == 0
                   ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    case UUID_PROTOCOL_MODE:
        if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR)
            return os_mbuf_append(ctxt->om, &s_protocol_mode, 1) == 0
                       ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
        /* Only report protocol is offered: a host asking for boot
         * protocol (0) gets a refusal, not a silent yes it then
         * trusts for boot-format reports we never send. */
        uint8_t mode = 0;
        uint16_t len = 0;
        if (ble_hs_mbuf_to_flat(ctxt->om, &mode, 1, &len) == 0 &&
            len == 1 && mode == 1)
            return 0;
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    case UUID_BATTERY_LEVEL: {
        muse_power_t p = muse_state_power();
        if (p.battery_pct < 0)   /* unknown: say so, never fake 0% */
            return BLE_ATT_ERR_UNLIKELY;
        uint8_t pct = p.battery_pct > 100 ? 100
                                          : (uint8_t)p.battery_pct;
        return os_mbuf_append(ctxt->om, &pct, 1) == 0
                   ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    default:   /* HID control point: suspend/exit, nothing to do */
        return 0;
    }
}

#define REPORT_REF(r)                                                        \
    (struct ble_gatt_dsc_def[]) {                                            \
        { .uuid = BLE_UUID16_DECLARE(UUID_REPORT_REF),                       \
          .att_flags = BLE_ATT_F_READ,                                       \
          .access_cb = ref_access, .arg = (void *)&(r) },                    \
        { 0 },                                                               \
    }

/* Reports and the map need an encrypted (bonded) link, per HOGP. */
#define F_IN (BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | \
              BLE_GATT_CHR_F_NOTIFY)

static const struct ble_gatt_svc_def s_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(UUID_HID_SERVICE),
        .characteristics = (struct ble_gatt_chr_def[]){
            { .uuid = BLE_UUID16_DECLARE(UUID_HID_INFO),
              .access_cb = hid_access, .flags = BLE_GATT_CHR_F_READ },
            { .uuid = BLE_UUID16_DECLARE(UUID_REPORT_MAP),
              .access_cb = hid_access,
              .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC },
            { .uuid = BLE_UUID16_DECLARE(UUID_HID_CTRL_POINT),
              .access_cb = hid_access,
              .flags = BLE_GATT_CHR_F_WRITE_NO_RSP },
            { .uuid = BLE_UUID16_DECLARE(UUID_PROTOCOL_MODE),
              .access_cb = hid_access,
              .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE_NO_RSP },
            { .uuid = BLE_UUID16_DECLARE(UUID_REPORT),
              .access_cb = report_access, .arg = (void *)&REF_KEYBOARD,
              .flags = F_IN,
              .val_handle = &s_handle[PICCO_BT_REPORT_KEYBOARD],
              .descriptors = REPORT_REF(REF_KEYBOARD) },
            { .uuid = BLE_UUID16_DECLARE(UUID_REPORT),
              .access_cb = report_access, .arg = (void *)&REF_CONSUMER,
              .flags = F_IN,
              .val_handle = &s_handle[PICCO_BT_REPORT_CONSUMER],
              .descriptors = REPORT_REF(REF_CONSUMER) },
            { 0 },
        },
    },
    {
        /* HOGP hosts expect a Battery Service beside HID. */
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(UUID_BATTERY_SVC),
        .characteristics = (struct ble_gatt_chr_def[]){
            { .uuid = BLE_UUID16_DECLARE(UUID_BATTERY_LEVEL),
              .access_cb = hid_access,
              .flags = BLE_GATT_CHR_F_READ },   /* no notify path: don't offer it */
            { 0 },
        },
    },
    { 0 },
};

const struct ble_gatt_svc_def *picco_btremote_services(void)
{
    return s_services;
}

void picco_btremote_gap_event(struct ble_gap_event *ev)
{
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status == 0) {
            s_conn = ev->connect.conn_handle;
            s_encrypted = false;
            s_sub[PICCO_BT_REPORT_KEYBOARD] = false;
            s_sub[PICCO_BT_REPORT_CONSUMER] = false;
            memset(s_last, 0, sizeof(s_last));   /* no stale keys */
            apply_visibility();   /* before any discovery */
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        s_encrypted = false;
        s_sub[PICCO_BT_REPORT_KEYBOARD] = false;
        s_sub[PICCO_BT_REPORT_CONSUMER] = false;
        memset(s_last, 0, sizeof(s_last));   /* next host reads zeros */
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        s_encrypted = ev->enc_change.status == 0;
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        for (int id = 1; id <= 2; id++)
            if (ev->subscribe.attr_handle == s_handle[id])
                s_sub[id] = ev->subscribe.cur_notify;
        break;
    default:
        break;
    }
}

static bool send_report(const picco_bt_report_t *r)
{
    struct os_mbuf *om = ble_hs_mbuf_from_flat(r->d, r->len);
    if (!om) return false;
    memcpy(s_last[r->id], r->d, r->len);
    return ble_gatts_notify_custom(s_conn, s_handle[r->id], om) == 0;
}

bool picco_btremote_send(picco_bt_key_t key)
{
    picco_bt_report_t press, release;
    if (!picco_btremote_ready() ||
        !picco_bt_key_press(key, &press))
        return false;
    if (!send_report(&press)) return false;
    picco_bt_key_release(&press, &release);
    /* A beat between press and release so hosts register the tap. */
    vTaskDelay(pdMS_TO_TICKS(30));
    return send_report(&release);
}

#endif /* PICCO_BTREMOTE_HOST_TEST */
