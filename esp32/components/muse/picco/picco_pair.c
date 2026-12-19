/*
 * BOOX Picco — Apps Script pairing client.
 */
#include "picco_pair.h"
#include "picco_heavy.h"
#include "picco_pair_parse.h"
#include "picco_sync.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "picco_http.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_netif.h"
#include "esp_timer.h"

static const char *TAG = "picco.pair";

static picco_pair_status_t s_st;
static volatile bool s_busy, s_cancel;
static bool s_psram_task;              /* stack in PSRAM: must not write flash itself */
static char s_pending_token[128];      /* saved to NVS by the UI task (internal stack) */
static char s_pending_gas[256];
static volatile bool s_pending_ready;  /* set only after both copies complete */

static bool wifi_up(void)
{
    esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip = {0};
    return n && esp_netif_get_ip_info(n, &ip) == ESP_OK && ip.ip.addr != 0;
}

/* GET a small JSON body via picco_http_open_follow, not perform():
 * perform() follows redirects internally and would silently downgrade
 * https -> http; the follower rejects a downgrade before any body is
 * read. Oversize/truncated bodies fail honestly instead of parsing a
 * clipped reply. */
static cJSON *get_json(const char *url)
{
    char *buf = (char *)heap_caps_malloc(2048, MALLOC_CAP_SPIRAM);
    if (!buf) return NULL;
    buf[0] = '\0';
    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
        .timeout_ms = 20000,
        .max_redirection_count = 5,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    int code = c ? picco_http_open_follow(c) : 0;
    size_t len = 0;
    bool ok = code == 200;
    if (ok) {
        int64_t want = esp_http_client_get_content_length(c);
        if (want > 2047) ok = false;
        int r = 0;
        while (ok && (r = esp_http_client_read(c, buf + len,
                                               (int)(2047 - len))) > 0) {
            len += (size_t)r;
            if (len >= 2047) {   /* full: one more byte means oversize */
                char extra;
                if (esp_http_client_read(c, &extra, 1) > 0) ok = false;
                break;
            }
        }
        if (r < 0) ok = false;
        if (want >= 0 && len != (size_t)want) ok = false;
        buf[len] = '\0';
    }
    if (c) {
        esp_http_client_close(c);
        esp_http_client_cleanup(c);
    }
    cJSON *r = ok ? cJSON_Parse(buf) : NULL;
    if (!r) ESP_LOGW(TAG, "GET failed: HTTP %d, body %u B", code, (unsigned)len);
    free(buf);
    return r;
}

static void set_status(const char *m)
{
    strlcpy(s_st.status, m, sizeof(s_st.status));
    s_st.seq++;
}

static void pair_task(void *arg)
{
    char gas[256] = {0}, tok[128] = {0};
    picco_sync_get_credentials(gas, sizeof(gas), tok, sizeof(tok));
    char url[400];
    s_st.code[0] = s_st.url[0] = '\0';
    if (!gas[0]) {
        set_status("Add your Apps Script URL first (see the Picco guide)");
        goto done;
    }
    if (!wifi_up()) {
        set_status("Connect to Wi-Fi first (Settings), then press Power");
        goto done;
    }
    set_status("Getting a sign-in code...");
    if (snprintf(url, sizeof(url), "%s%caction=pair_start&device=Picco",
                 gas, picco_pair_sep(gas)) >= (int)sizeof(url)) {
        set_status("Apps Script URL is too long");
        goto done;
    }
    cJSON *r = get_json(url);
    const cJSON *code = r ? cJSON_GetObjectItem(r, "code") : NULL;
    const cJSON *page = r ? cJSON_GetObjectItem(r, "url") : NULL;
    if (!cJSON_IsString(code) || !picco_pair_code_ok(code->valuestring)) {
        cJSON_Delete(r);
        set_status("Couldn't reach your Apps Script (Wi-Fi?)");
        goto done;
    }
    strlcpy(s_st.code, code->valuestring, sizeof(s_st.code));
    /* Whole-or-none: a QR of a truncated/invalid URL scans fine and
     * lands nowhere. */
    if (cJSON_IsString(page) && picco_pair_url_ok(page->valuestring) &&
        strlen(page->valuestring) < sizeof(s_st.url))
        strlcpy(s_st.url, page->valuestring, sizeof(s_st.url));
    cJSON_Delete(r);
    set_status(s_st.url[0] ? "Scan with your phone, sign in, tap Approve"
                           : "Set PAIR_PAGE_URL in the script, then try again");
    if (!s_st.url[0]) goto done;

    /* Poll for up to 10 minutes of wall time (not iterations: a slow
     * request must not stretch this to an hour holding s_busy). */
    int64_t deadline = esp_timer_get_time() + 600LL * 1000000;
    int net_fails = 0, expired = 0;
    while (!s_cancel && esp_timer_get_time() < deadline) {
        vTaskDelay(pdMS_TO_TICKS(4000));
        snprintf(url, sizeof(url), "%s%caction=pair_poll&code=%s",
                 gas, picco_pair_sep(gas), s_st.code);
        cJSON *p = get_json(url);
        if (!p) {
            if (++net_fails == 3)
                set_status("Connection lost, retrying...");
            continue;
        }
        net_fails = 0;
        const cJSON *ok = cJSON_GetObjectItem(p, "ok"), *st = cJSON_GetObjectItem(p, "status"),
                    *t = cJSON_GetObjectItem(p, "token");
        if (!cJSON_IsTrue(ok)) {
            cJSON_Delete(p);
            if (++expired >= 3) {  /* one transient error must not kill pairing */
                set_status("The code expired. Open sign-in again");
                goto done;
            }
            continue;
        }
        expired = 0;
        if (cJSON_IsString(st) && strcmp(st->valuestring, "approved") == 0 &&
            cJSON_IsString(t) && picco_pair_token_ok(t->valuestring)) {
            bool saved = true;
            if (s_psram_task) {   /* NVS writes need an internal stack: hand it to the UI task */
                strlcpy(s_pending_gas, gas, sizeof(s_pending_gas));
                strlcpy(s_pending_token, t->valuestring, sizeof(s_pending_token));
                s_pending_ready = true;  /* gate opens only after both copies */
            } else {
                saved = picco_sync_set_credentials(gas, t->valuestring) == ESP_OK;
            }
            s_st.linked = true;
            cJSON_Delete(p);
            set_status(saved ? "Linked. Drive sync and AI are on"
                             : "Linked for now, but saving failed: link again");
            goto done;
        }
        if (cJSON_IsString(st) && strcmp(st->valuestring, "approved") == 0) {
            cJSON_Delete(p);
            set_status("Sign-in token invalid. Open sign-in again");
            goto done;
        }
        cJSON_Delete(p);
    }
    if (!s_cancel) set_status("Timed out. Open sign-in again");
done:
    picco_heavy_release(PICCO_HEAVY_PAIR);   /* before busy clears */
    s_busy = false;
    s_st.busy = false;
    s_st.seq++;
    if (s_psram_task) vTaskDeleteWithCaps(NULL);
    else vTaskDelete(NULL);
}

esp_err_t picco_pair_start(void)
{
    if (s_busy) return ESP_ERR_INVALID_STATE;
    /* The 10-minute poll is TLS every few seconds: claim the heavy
     * slot so sync/cards/OTA cannot overlap it (and it cannot start
     * through them). A busy refusal names the job; tap again after. */
    if (!picco_heavy_claim(PICCO_HEAVY_PAIR)) {
        char m[80];
        snprintf(m, sizeof(m), "Busy: %s running - try again in a bit",
                 picco_heavy_name(picco_heavy_owner()));
        set_status(m);
        return ESP_ERR_INVALID_STATE;
    }
    s_busy = true;
    s_cancel = false;
    s_st.busy = true;
    s_st.url[0] = '\0';
    set_status("Starting...");
    /* Internal RAM is nearly gone once Wi-Fi and Bluetooth are up; an 8 KB
     * internal stack often isn't there, and failing silently left the screen
     * stuck on "Press Power". Fall back to a PSRAM stack. */
    s_psram_task = false;
    if (xTaskCreate(pair_task, "picco_pair", 8192, NULL, 3, NULL) == pdPASS) return ESP_OK;
    s_psram_task = true;
    if (xTaskCreateWithCaps(pair_task, "picco_pair", 10240, NULL, 3, NULL, MALLOC_CAP_SPIRAM) == pdPASS) return ESP_OK;
    picco_heavy_release(PICCO_HEAVY_PAIR);
    s_busy = false;
    s_st.busy = false;
    set_status("Out of memory. Turn Bluetooth off in Settings and try again");
    ESP_LOGE(TAG, "no memory for the sign-in task (internal free %u)",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    return ESP_ERR_NO_MEM;
}

void picco_pair_cancel(void)
{
    s_cancel = true;
    if (s_busy) set_status("Cancelling...");
}

void picco_pair_get_status(picco_pair_status_t *out)
{
    if (!out) return;
    if (s_pending_ready) {   /* UI task: safe to write NVS here */
        s_pending_ready = false;
        if (picco_sync_set_credentials(s_pending_gas, s_pending_token) != ESP_OK)
            set_status("Linked for now, but saving failed: link again");
        s_pending_token[0] = '\0';
    }
    char gas[256] = {0}, tok[128] = {0};
    picco_sync_get_credentials(gas, sizeof(gas), tok, sizeof(tok));
    s_st.linked = tok[0] != '\0';
    *out = s_st;
}
