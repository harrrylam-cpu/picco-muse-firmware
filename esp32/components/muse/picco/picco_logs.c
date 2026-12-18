/*
 * BOOX Picco: log lines kept for upload to Drive.
 *
 * - A 16 KB ring in PSRAM holds this start-up's lines.
 * - A small ring in RTC memory holds the newest lines too; it survives a crash
 *   or watchdog reset (not a power cut), so after one the upload carries what
 *   happened just before it.
 */
#include "picco_logs.h"
#include "picco_sync.h"
#include "picco_http.h"
#include "picco_task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "log_tee.h"

#define RAM_RING (16 * 1024)
#define RTC_RING 3000
#define RTC_MAGIC 0x50434C47u   /* "PCLG" */

static char *s_ring;
static size_t s_head, s_fill;   /* RAM ring: next write, bytes held */

typedef struct {
    uint32_t magic;
    uint32_t head, fill;
    char buf[RTC_RING];
} rtc_ring_t;
static RTC_NOINIT_ATTR rtc_ring_t s_rtc;

static char *s_prev;            /* the previous start-up's tail, after a crash */
static esp_reset_reason_t s_reason;

static void ring_put(char *buf, size_t cap, size_t *head, size_t *fill, const char *t, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        buf[*head] = t[i];
        *head = (*head + 1) % cap;
    }
    *fill = (*fill + n > cap) ? cap : *fill + n;
}

static size_t ring_get(const char *buf, size_t cap, size_t head, size_t fill, char *out, size_t out_cap)
{
    size_t n = fill < out_cap - 1 ? fill : out_cap - 1;
    size_t start = (head + cap - n) % cap;
    for (size_t i = 0; i < n; ++i) out[i] = buf[(start + i) % cap];
    out[n] = '\0';
    return n;
}

/* log_tee sink: runs with the tee's lock held. Copy, never block, never log. */
static void on_line(const char *text, size_t len, size_t full, uint32_t token)
{
    (void)full;
    (void)token;
    if (s_ring) ring_put(s_ring, RAM_RING, &s_head, &s_fill, text, len);
    size_t h = s_rtc.head, f = s_rtc.fill;
    ring_put(s_rtc.buf, RTC_RING, &h, &f, text, len);
    s_rtc.head = (uint32_t)h;
    s_rtc.fill = (uint32_t)f;
}

static const log_tee_sink_t s_sink = {.line_bytes = 256, .wanted = NULL, .line = on_line};

static const char *reason_text(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "restart";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT: return "CRASH (interrupt watchdog)";
    case ESP_RST_TASK_WDT: return "CRASH (task watchdog)";
    case ESP_RST_WDT: return "CRASH (watchdog)";
    case ESP_RST_DEEPSLEEP: return "woke from deep sleep";
    case ESP_RST_BROWNOUT: return "brownout (battery low?)";
    default: return "other";
    }
}

static bool crashed(esp_reset_reason_t r)
{
    return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
}

void picco_logs_init(void)
{
    s_reason = esp_reset_reason();
    bool rtc_ok = s_rtc.magic == RTC_MAGIC && s_rtc.head < RTC_RING && s_rtc.fill <= RTC_RING;
    if (rtc_ok && crashed(s_reason)) {
        s_prev = (char *)heap_caps_malloc(RTC_RING + 1, MALLOC_CAP_SPIRAM);
        if (s_prev) ring_get(s_rtc.buf, RTC_RING, s_rtc.head, s_rtc.fill, s_prev, RTC_RING + 1);
    }
    s_rtc.magic = RTC_MAGIC;
    s_rtc.head = s_rtc.fill = 0;
    s_ring = (char *)heap_caps_malloc(RAM_RING, MALLOC_CAP_SPIRAM);
    log_tee_add(&s_sink);
    ESP_LOGI("picco.logs", "last start-up ended: %s", reason_text(s_reason));
}

static volatile bool s_uploading;

bool picco_logs_upload(const char *why)
{
    /* One upload at a time, claimed here so the synchronous sync-finish
     * upload and the async crash-retry upload can't run together (both
     * read s_prev/s_ring and both could free(s_prev) — double-free). */
    if (s_uploading) return false;
    s_uploading = true;
    char gas[256] = {0}, tok[128] = {0};
    picco_sync_get_credentials(gas, sizeof(gas), tok, sizeof(tok));
    if (!gas[0] || !tok[0] || !s_ring) { s_uploading = false; return false; }

    size_t cap = RAM_RING + RTC_RING + 1024;
    char *body = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!body) { s_uploading = false; return false; }
    int8_t rssi = 0;
    wifi_ap_record_t ap = {0};
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) rssi = ap.rssi;
    int n = snprintf(body, cap,
                     "Picco log (%s)\nfirmware %s  uptime %llus  last start-up ended: %s\n"
                     "internal free %u (largest %u)  psram free %u  wifi rssi %d\n",
                     why ? why : "upload", esp_app_get_description()->version,
                     (unsigned long long)(esp_timer_get_time() / 1000000), reason_text(s_reason),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), rssi);
    if (s_prev && s_prev[0]) {
        n += snprintf(body + n, cap - n, "\n--- before the crash ---\n%s\n--- this start-up ---\n", s_prev);
    } else {
        n += snprintf(body + n, cap - n, "\n");
    }
    if (n < (int)cap) n += (int)ring_get(s_ring, RAM_RING, s_head, s_fill, body + n, cap - n);

    char url[512];
    snprintf(url, sizeof(url), "%s?action=log&token=%s&device=Picco", gas, tok);
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
        .timeout_ms = 20000,
        /* Apps Script runs doPost on this request, then 302s to the result.
         * Re-POSTing there fails, and the log is already stored: stop at the 302. */
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    bool ok = false;
    if (c) {
        esp_http_client_set_header(c, "Content-Type", "text/plain; charset=utf-8");
        esp_http_client_set_post_field(c, body, n);
        if (esp_http_client_perform(c) == ESP_OK) {
            int st = esp_http_client_get_status_code(c);
            ok = st == 200 || picco_http_is_redirect(c);
        }
        esp_http_client_cleanup(c);
    }
    free(body);
    if (ok && s_prev) {   /* the crash is reported: don't send it again */
        free(s_prev);
        s_prev = NULL;
    }
    s_uploading = false;
    return ok;
}

bool picco_logs_crash_pending(void) { return s_prev != NULL; }

static void upload_task(void *arg)
{
    /* picco_logs_upload claims/releases s_uploading itself. */
    bool ok = picco_logs_upload((const char *)arg);
    ESP_LOGI("picco.logs", "log upload %s", ok ? "stored in Drive" : "failed");
    picco_task_exit();
}

void picco_logs_upload_async(const char *why)
{
    if (s_uploading) return;   /* busy: the running upload carries the same tail */
    picco_task_spawn(upload_task, "picco_log", 6144, (void *)why, 2);
}
