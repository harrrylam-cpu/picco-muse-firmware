#include "picco_glasses.h"
#include <string.h>
#include <ctype.h>

uint16_t picco_gm_sum(const uint8_t *d, size_t n)
{
    uint32_t s = 0;
    for (size_t i = 0; i < n; i++) s += d[i];
    return (uint16_t)(s & 0xFFFF);
}

size_t picco_gm_build_app(uint8_t event, uint16_t channel,
                          const uint8_t *payload, size_t plen,
                          uint8_t *out, size_t cap)
{
    size_t total = 19 + plen;
    if (!out || total > cap || total > PICCO_GM_MAX_LOGICAL) return 0;
    if (plen && !payload) return 0;
    out[0] = 0xFA;
    out[1] = (uint8_t)(total >> 16);
    out[2] = (uint8_t)(total >> 8);
    out[3] = (uint8_t)total;
    out[4] = event;
    out[5] = PICCO_GM_SVC_APP;
    out[6] = PICCO_GM_CMD_APP;
    out[7] = 0x07; out[8] = 0; out[9] = 0; out[10] = 0x02;
    out[11] = (uint8_t)(channel >> 8);
    out[12] = (uint8_t)channel;
    out[13] = 0x01;
    out[14] = (uint8_t)(plen >> 16);
    out[15] = (uint8_t)(plen >> 8);
    out[16] = (uint8_t)plen;
    if (plen) memcpy(out + 17, payload, plen);
    uint16_t s = picco_gm_sum(out, 17 + plen);
    out[17 + plen] = (uint8_t)(s >> 8);
    out[18 + plen] = (uint8_t)s;
    return total;
}

int picco_gm_frame_count(size_t logical_len, size_t max_frame)
{
    if (logical_len < PICCO_GM_HDR + 2 || max_frame < PICCO_GM_HDR + 3)
        return 0;
    size_t body = logical_len - PICCO_GM_HDR - 2;
    size_t per = max_frame - PICCO_GM_HDR - 2;
    return (int)((body + per - 1) / per);
}

size_t picco_gm_frame_at(const uint8_t *logical, size_t logical_len,
                         size_t max_frame, int idx,
                         uint8_t *out, size_t cap)
{
    int count = picco_gm_frame_count(logical_len, max_frame);
    if (!logical || !out || idx < 0 || idx >= count) return 0;
    size_t per = max_frame - PICCO_GM_HDR - 2;
    size_t body = logical_len - PICCO_GM_HDR - 2;
    size_t off = (size_t)idx * per;
    size_t chunk = body - off > per ? per : body - off;
    size_t total = PICCO_GM_HDR + chunk + 2;
    if (total > cap) return 0;
    memcpy(out, logical, PICCO_GM_HDR);   /* logical length repeated */
    memcpy(out + PICCO_GM_HDR, logical + PICCO_GM_HDR + off, chunk);
    uint16_t s = picco_gm_sum(out, PICCO_GM_HDR + chunk);
    out[PICCO_GM_HDR + chunk] = (uint8_t)(s >> 8);
    out[PICCO_GM_HDR + chunk + 1] = (uint8_t)s;
    return total;
}

bool picco_gm_frame_valid(const uint8_t *d, size_t n)
{
    if (!d || n < PICCO_GM_HDR + 2 || d[0] != 0xFA) return false;
    size_t logical = ((size_t)d[1] << 16) | ((size_t)d[2] << 8) | d[3];
    if (logical < PICCO_GM_HDR + 2 || logical > PICCO_GM_MAX_LOGICAL)
        return false;
    uint16_t want = (uint16_t)((d[n - 2] << 8) | d[n - 1]);
    return picco_gm_sum(d, n - 2) == want;
}

size_t picco_gm_text_payload(uint8_t id, uint16_t x, uint16_t y,
                             uint16_t w, uint16_t h,
                             const char *utf8, uint8_t *out, size_t cap)
{
    if (!utf8 || !out) return 0;
    size_t tl = strlen(utf8);
    if (11 + tl > cap) return 0;
    out[0] = id;
    out[1] = (uint8_t)(x >> 8); out[2] = (uint8_t)x;
    out[3] = (uint8_t)(y >> 8); out[4] = (uint8_t)y;
    out[5] = (uint8_t)(w >> 8); out[6] = (uint8_t)w;
    out[7] = (uint8_t)(h >> 8); out[8] = (uint8_t)h;
    out[9] = 0; out[10] = 0;
    memcpy(out + 11, utf8, tl);
    return 11 + tl;
}

size_t picco_gm_clear_payload(uint8_t *out, size_t cap)
{
    if (!out || cap < 1) return 0;
    out[0] = 0;
    return 1;
}

void picco_share_rx_init(picco_share_rx_t *rx) { memset(rx, 0, sizeof(*rx)); }

bool picco_share_rx_feed(picco_share_rx_t *rx, const uint8_t *d, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char c = (char)d[i];
        if (c == '\n' || c == '\r') {
            if (rx->len) { rx->buf[rx->len] = '\0'; return true; }
            continue;
        }
        if (rx->len >= PICCO_SHARE_MAX) { rx->overflow = true; continue; }
        rx->buf[rx->len++] = c;
    }
    rx->buf[rx->len] = '\0';
    return false;
}

bool picco_share_valid(const char *s)
{
    if (!s) return false;
    size_t n = strlen(s);
    if (n < 2 || n > PICCO_SHARE_MAX) return false;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)s[i] < 0x20 || s[i] == 0x7F) return false;
    if (strncmp(s, "https://", 8) == 0) {
        /* Host allowlist, parsed not substring-matched: a strstr check
         * accepted evil.example/google.x and google.evil.example. */
        const char *h = s + 8;
        size_t al = strcspn(h, "/?#");
        if (memchr(h, '@', al)) return false;  /* userinfo trick */
        size_t hl = strcspn(h, "/?#:");
        if (!hl || hl > 253) return false;
        char host[254];
        for (size_t i = 0; i < hl; i++) {
            unsigned char c = (unsigned char)h[i];
            if (!(isalnum(c) || c == '.' || c == '-')) return false;
            host[i] = (char)tolower(c);
        }
        host[hl] = '\0';
        if (host[0] == '.' || host[0] == '-' ||
            host[hl - 1] == '.' || host[hl - 1] == '-' ||
            strstr(host, "..") || strstr(host, "-.") ||
            strstr(host, ".-")) return false;
        if (strcmp(host, "maps.app.goo.gl") == 0 ||
            strcmp(host, "goo.gl") == 0) return true;
        /* google.<tld> / <sub>.google.<tld> / google.co.<cc> forms:
         * the label "google" must be registrable, i.e. followed by
         * 1-2 short alpha labels and nothing else. */
        const char *g = NULL;
        if (strncmp(host, "google.", 7) == 0) g = host + 7;
        else {
            const char *dot = strstr(host, ".google.");
            if (dot) g = dot + 8;
        }
        if (!g || !*g) return false;
        int labels = 0;
        for (const char *q = g;;) {
            const char *dot = strchr(q, '.');
            size_t ll = dot ? (size_t)(dot - q) : strlen(q);
            if (ll < 2 || ll > 3) return false;
            for (size_t i = 0; i < ll; i++)
                if (!isalpha((unsigned char)q[i])) return false;
            if (++labels > 2) return false;
            if (!dot) break;
            q = dot + 1;
        }
        return true;
    }
    if (strchr(s, ':')) return false;     /* any scheme: no */
    return n <= 200;
}

#ifndef PICCO_GLASSES_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "os/os_mbuf.h"

static const char *TAG = "picco.glasses";
static volatile bool s_busy, s_share_on;
static picco_share_rx_t s_rx;
static char s_status[96] = "Glasses: not tried yet";
#if CONFIG_BT_NIMBLE_ROLE_CENTRAL
static uint8_t s_event = 1;
#endif

const char *picco_glasses_status(void) { return s_status; }
bool picco_glasses_busy(void) { return s_busy; }
bool picco_glasses_share_on(void) { return s_share_on; }
bool picco_glasses_share_wants_adv(void) { return s_share_on; }
void picco_glasses_share_set(bool on)
{
    s_share_on = on;
    picco_share_rx_init(&s_rx);  /* no stale partial line across toggles */
    snprintf(s_status, sizeof(s_status), on
        ? "Share receiver on: send Maps link to Picco Share"
        : "Share receiver off");
    ESP_LOGI(TAG, "share receiver %s", on ? "on" : "off");
}

bool picco_glasses_pending(char *out, size_t cap)
{
    if (!out || cap == 0) return false;
    FILE *f = fopen("/sdcard/maps/pending.txt", "r");
    if (!f) return false;
    size_t n = fread(out, 1, cap - 1, f);
    fclose(f);
    out[n] = '\0';
    while (n && (out[n-1] == '\n' || out[n-1] == '\r')) out[--n] = '\0';
    return n > 0;
}

/* ---- share GATT service ---- */
static int share_access(uint16_t conn, uint16_t attr,
                        struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn; (void)attr; (void)arg;
    if (!s_share_on) return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return 0;
    uint8_t buf[PICCO_SHARE_MAX + 1]; uint16_t len = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &len) != 0)
        return BLE_ATT_ERR_UNLIKELY;
    if (picco_share_rx_feed(&s_rx, buf, len)) {
        if (!s_rx.overflow && picco_share_valid(s_rx.buf)) {
            mkdir("/sdcard/maps", 0775);
            FILE *f = fopen("/sdcard/maps/pending.txt.part", "w");
            bool saved = false;
            if (f) {
                bool wrote = fprintf(f, "%s\n", s_rx.buf) >= 0;
                if (fclose(f) != 0) wrote = false;
                if (wrote) {
                    /* FAT rename may not replace; drop dest first. */
                    remove("/sdcard/maps/pending.txt");
                    saved = rename("/sdcard/maps/pending.txt.part",
                                   "/sdcard/maps/pending.txt") == 0;
                }
                if (!saved) remove("/sdcard/maps/pending.txt.part");
            }
            if (saved) {
                snprintf(s_status, sizeof(s_status),
                         "Shared destination saved - Fetch map on Wi-Fi");
                ESP_LOGI(TAG, "share saved (%u chars)",
                         (unsigned)strlen(s_rx.buf));
            } else {
                snprintf(s_status, sizeof(s_status),
                         "Share save failed (SD card?)");
                ESP_LOGW(TAG, "share save failed");
            }
        } else {
            snprintf(s_status, sizeof(s_status),
                     "Share rejected: not a Maps link/destination");
            ESP_LOGW(TAG, "share rejected");
        }
        picco_share_rx_init(&s_rx);
    }
    return 0;
}
static const struct ble_gatt_svc_def s_svcs[] = {
    { .type = BLE_GATT_SVC_TYPE_PRIMARY,
      .uuid = BLE_UUID16_DECLARE(0xFFF0),
      .characteristics = (struct ble_gatt_chr_def[]){
          { .uuid = BLE_UUID16_DECLARE(0xFFF1),
            .access_cb = share_access,
            .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP },
          { 0 } } },
    { 0 },
};
const struct ble_gatt_svc_def *picco_glasses_services(void) { return s_svcs; }
void picco_glasses_gap_event(struct ble_gap_event *ev)
{
    if (ev && ev->type == BLE_GAP_EVENT_DISCONNECT)
        picco_share_rx_init(&s_rx);
}

/* ---- MemoMind central ----
 * Compiled only with the central role: without it NimBLE drops the
 * GATT-client procedures (ble_gattc_write_flat/disc_*) and a fresh
 * build fails to link (CI c00bc99; incremental builds with a cached
 * sdkconfig hid it). Harry removed Glasses/BT Remote for memory, so
 * Picco builds peripheral-only and send_text stubs out below. */
#if CONFIG_BT_NIMBLE_ROLE_CENTRAL
static ble_addr_t s_peer;
static bool s_found, s_connected, s_notify;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_wr_handle, s_nt_handle;

static int central_gap(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    switch (ev->type) {
    case BLE_GAP_EVENT_DISC: {
        struct ble_hs_adv_fields f;
        if (ble_hs_adv_parse_fields(&f, ev->disc.data,
                                    ev->disc.length_data) == 0) {
            bool svc = false;
            for (int i = 0; i < f.num_uuids16; i++)
                if (ble_uuid_u16(&f.uuids16[i].u) == 0x2021) svc = true;
            bool name = f.name && f.name_len >= 4 &&
                (memmem(f.name, f.name_len, "Memo", 4) ||
                 memmem(f.name, f.name_len, "memo", 4));
            if ((svc || name) && !s_found) {
                s_peer = ev->disc.addr;
                s_found = true;
                ESP_LOGI(TAG, "candidate svc2021=%d name=%.*s", svc,
                         f.name ? f.name_len : 0,
                         f.name ? (const char *)f.name : "");
                ble_gap_disc_cancel();
            }
        }
        break;
    }
    case BLE_GAP_EVENT_CONNECT:
        s_connected = ev->connect.status == 0;
        if (s_connected) s_conn = ev->connect.conn_handle;
        ESP_LOGI(TAG, "connect status=%d", ev->connect.status);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        s_connected = false; s_conn = BLE_HS_CONN_HANDLE_NONE;
        break;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        uint8_t buf[64]; uint16_t len = 0;
        ble_hs_mbuf_to_flat(ev->notify_rx.om, buf, sizeof(buf), &len);
        s_notify = true;
        ESP_LOGI(TAG, "notify %u bytes valid=%d", len,
                 picco_gm_frame_valid(buf, len));
        break;
    }
    default: break;
    }
    return 0;
}

static int chr_cb(uint16_t conn, const struct ble_gatt_error *err,
                  const struct ble_gatt_chr *chr, void *arg)
{
    (void)conn; (void)arg;
    if (err->status == 0 && chr) {
        uint16_t u = ble_uuid_u16(&chr->uuid.u);
        if (u == 0x2021) s_wr_handle = chr->val_handle;
        if (u == 0x2022) s_nt_handle = chr->val_handle;
    }
    return 0;
}
static int dsc_cb(uint16_t conn, const struct ble_gatt_error *err,
                  uint16_t chr_val, const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)chr_val; (void)arg;
    if (err->status == 0 && dsc &&
        ble_uuid_u16(&dsc->uuid.u) == 0x2902) {
        uint8_t cccd[2] = {1, 0};
        ble_gattc_write_flat(conn, dsc->handle, cccd, 2, NULL, NULL);
    }
    return 0;
}

static bool send_msg(uint16_t channel, const uint8_t *payload, size_t plen)
{
    static uint8_t logical[PICCO_GM_MAX_LOGICAL];
    size_t n = picco_gm_build_app(s_event++, channel, payload, plen,
                                  logical, sizeof(logical));
    if (!n) return false;
    uint16_t mtu = ble_att_mtu(s_conn);
    size_t max_frame = mtu > 23 ? mtu - 3 : 20;
    if (max_frame > 512) max_frame = 512;  /* frame[512] below */
    int frames = picco_gm_frame_count(n, max_frame);
    for (int i = 0; i < frames; i++) {
        uint8_t frame[512];
        size_t fl = picco_gm_frame_at(logical, n, max_frame, i,
                                      frame, sizeof(frame));
        if (!fl) return false;
        int rc = ble_gattc_write_flat(s_conn, s_wr_handle, frame, fl,
                                      NULL, NULL);
        if (rc != 0) { ESP_LOGW(TAG, "write rc=%d", rc); return false; }
        vTaskDelay(pdMS_TO_TICKS(60));   /* wait intermediate ACK pace */
    }
    return true;
}

static void worker(void *arg)
{
    char *text = (char *)arg;
    s_found = s_connected = s_notify = false;
    s_wr_handle = s_nt_handle = 0;
    snprintf(s_status, sizeof(s_status), "Scanning for MemoMind...");
    if (!ble_hs_synced()) {
        snprintf(s_status, sizeof(s_status),
                 "BLE stack off - turn Share or BT Remote on first");
        goto done;
    }
    {
        struct ble_gap_disc_params dp = { .passive = 0,
            .filter_duplicates = 1 };
        uint8_t own = BLE_OWN_ADDR_PUBLIC;
        ble_hs_id_infer_auto(0, &own);
        if (ble_gap_disc(own, 8000, &dp, central_gap, NULL) != 0) {
            snprintf(s_status, sizeof(s_status), "BLE scan refused");
            goto done;
        }
        for (int i = 0; i < 90 && !s_found; i++)
            vTaskDelay(pdMS_TO_TICKS(100));
        ble_gap_disc_cancel();
    }
    if (!s_found) {
        snprintf(s_status, sizeof(s_status),
                 "No MemoMind seen (0x2021/name) in 8 s scan");
        goto done;
    }
    snprintf(s_status, sizeof(s_status), "Connecting to glasses...");
    {
        uint8_t own = BLE_OWN_ADDR_PUBLIC;
        ble_hs_id_infer_auto(0, &own);
        if (ble_gap_connect(own, &s_peer, 10000, NULL,
                            central_gap, NULL) != 0) {
            snprintf(s_status, sizeof(s_status), "Connect refused");
            goto done;
        }
        for (int i = 0; i < 100 && !s_connected; i++)
            vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (!s_connected) {
        snprintf(s_status, sizeof(s_status), "Connect timed out");
        goto done;
    }
    ble_gattc_disc_chrs_by_uuid(s_conn, 1, 0xFFFF,
        BLE_UUID16_DECLARE(0x2021), chr_cb, NULL);
    ble_gattc_disc_chrs_by_uuid(s_conn, 1, 0xFFFF,
        BLE_UUID16_DECLARE(0x2022), chr_cb, NULL);
    for (int i = 0; i < 50 && (!s_wr_handle || !s_nt_handle); i++)
        vTaskDelay(pdMS_TO_TICKS(100));
    if (!s_wr_handle || !s_nt_handle) {
        snprintf(s_status, sizeof(s_status),
                 "No 0x2021/0x2022 - MFi build? Use phone relay");
        goto disc;
    }
    ble_gattc_disc_all_dscs(s_conn, s_nt_handle, s_nt_handle + 4,
                            dsc_cb, NULL);
    vTaskDelay(pdMS_TO_TICKS(500));
    {
        uint8_t p[1024];
        char tbuf[1000];
        strlcpy(tbuf, text, sizeof(tbuf));
        size_t tl = strlen(tbuf);
        while (tl && ((unsigned char)tbuf[tl - 1] & 0xC0) == 0x80)
            tbuf[--tl] = '\0';
        if (tl && (unsigned char)tbuf[tl - 1] >= 0xC0) tbuf[--tl] = '\0';
        size_t pl = picco_gm_clear_payload(p, sizeof(p));
        bool ok = send_msg(PICCO_GM_CH_CLEAR, p, pl);
        pl = picco_gm_text_payload(1, 20, 40, 560, 270, tbuf, p, sizeof(p));
        ok = ok && pl && send_msg(PICCO_GM_CH_TEXT, p, pl);
        for (int i = 0; i < 30 && !s_notify; i++)
            vTaskDelay(pdMS_TO_TICKS(100));
        snprintf(s_status, sizeof(s_status), ok
            ? (s_notify ? "HUD text sent, glasses replied"
                        : "HUD text sent, no reply (check Web Bridge)")
            : "HUD write failed");
    }
disc:
    if (s_conn != BLE_HS_CONN_HANDLE_NONE)
        ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
done:
    ESP_LOGI(TAG, "%s", s_status);
    free(text);
    s_busy = false;
    vTaskDelete(NULL);
}

bool picco_glasses_send_text(const char *text)
{
    if (s_busy || !text || !text[0]) return false;
    char *copy = strdup(text);
    if (!copy) return false;
    s_busy = true;
    if (xTaskCreate(worker, "picco_glasses", 6144, copy, 4, NULL) != pdPASS) {
        free(copy); s_busy = false; return false;
    }
    return true;
}
#else /* !CONFIG_BT_NIMBLE_ROLE_CENTRAL */
bool picco_glasses_send_text(const char *text)
{
    (void)text;
    snprintf(s_status, sizeof(s_status),
             "Glasses removed (BLE central off for memory)");
    return false;
}
#endif /* CONFIG_BT_NIMBLE_ROLE_CENTRAL */
#endif
