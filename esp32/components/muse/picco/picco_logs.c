/*
 * BOOX Picco: log lines kept for upload to Drive.
 *
 * - A 16 KB ring in PSRAM holds this start-up's lines.
 * - A small ring in RTC memory holds the newest lines too; it survives a crash
 *   or watchdog reset (not a power cut), so after one the upload carries what
 *   happened just before it.
 */
#include "picco_logs.h"
#include "picco_heavy.h"
#include "picco_safemode.h"
#include "picco_sync.h"
#include "picco_http.h"
#include "picco_ring.h"
#include "picco_task.h"
#include "muse_state.h"

#include <stdarg.h>
#include <stdatomic.h>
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
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "log_tee.h"
#include "freertos/FreeRTOS.h"

#define RAM_RING (16 * 1024)
#define RTC_RING 3000
#define RTC_MAGIC 0x50434C47u   /* "PCLG" */

static char *s_ring;
static size_t s_head, s_fill;   /* RAM ring: next write, bytes held */
static uint64_t s_total;        /* bytes ever written to the RAM ring */
static uint64_t s_sheet_sent;   /* s_total value last sent to the Logs sheet */
static bool s_sheet_started;    /* log_session sent this boot (sheet rewritten) */
static int64_t s_sheet_last_ms; /* last sheet append, for throttling */

typedef struct {
    uint32_t magic;
    uint32_t head, fill;
    char buf[RTC_RING];
} rtc_ring_t;
static RTC_NOINIT_ATTR rtc_ring_t s_rtc;

static char *s_prev;            /* the previous start-up's tail, after a crash.
                                 * Never freed: the UI diagnostics path reads
                                 * picco_logs_crash_tail() while an async
                                 * upload may finish, so freeing it here was
                                 * a use-after-free. 3 KB PSRAM until reboot. */
static bool s_prev_pending;     /* crash tail not yet reported */
static size_t s_prev_sent;      /* crash-tail bytes already sheet-appended */
/* Ring metadata is written by any logging task (tee lock held) and
 * read by the upload task: snapshot it under a spinlock so head/
 * fill/total never tear (64-bit total on a 32-bit core). */
static portMUX_TYPE s_ring_lock = portMUX_INITIALIZER_UNLOCKED;
static esp_reset_reason_t s_reason;

static void ring_put(char *buf, size_t cap, size_t *head, size_t *fill, const char *t, size_t n)
{
    picco_ring_put(buf, cap, head, fill, t, n);
}
static size_t ring_get(const char *buf, size_t cap, size_t head, size_t fill, char *out, size_t out_cap)
{
    return picco_ring_get(buf, cap, head, fill, out, out_cap);
}

typedef struct { size_t head, fill; uint64_t total; } ring_snap_t;
static ring_snap_t ring_snapshot(void)
{
    ring_snap_t sn;
    portENTER_CRITICAL(&s_ring_lock);
    sn.head = s_head; sn.fill = s_fill; sn.total = s_total;
    portEXIT_CRITICAL(&s_ring_lock);
    return sn;
}
/* Copy the newest `want` bytes (want <= fill at snapshot). Logging
 * continues during the copy; if it wrapped far enough to overwrite
 * the segment being copied, retry once with a fresh snapshot.
 * Returns bytes copied; *snap_out is the snapshot actually used. */
static size_t ring_copy_tail(char *out, size_t out_cap, size_t want,
                             ring_snap_t *snap_out)
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        ring_snap_t sn = ring_snapshot();
        size_t seg = want < sn.fill ? want : sn.fill;
        size_t n = ring_get(s_ring, RAM_RING, sn.head, seg, out, out_cap);
        ring_snap_t after = ring_snapshot();
        /* Segment covers totals [sn.total-seg, sn.total); it stays
         * intact while after.total - (sn.total-seg) <= RAM_RING. */
        if (after.total - (sn.total - seg) <= RAM_RING || attempt == 1) {
            if (snap_out) *snap_out = sn;
            return n;
        }
    }
    return 0;
}

/* log_tee sink: runs with the tee's lock held. Copy, never block, never log. */
static void on_line(const char *text, size_t len, size_t full, uint32_t token)
{
    (void)full;
    (void)token;
    if (s_ring) {
        portENTER_CRITICAL(&s_ring_lock);
        ring_put(s_ring, RAM_RING, &s_head, &s_fill, text, len);
        s_total += len;
        portEXIT_CRITICAL(&s_ring_lock);
    }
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
    static bool s_inited;
    if (s_inited) return;   /* second call would wipe the RTC crash ring */
    s_inited = true;
    s_reason = esp_reset_reason();
    bool rtc_ok = s_rtc.magic == RTC_MAGIC && s_rtc.head < RTC_RING && s_rtc.fill <= RTC_RING;
    if (rtc_ok && crashed(s_reason)) {
        s_prev = (char *)heap_caps_malloc(RTC_RING + 1, MALLOC_CAP_SPIRAM);
        if (s_prev) {
            ring_get(s_rtc.buf, RTC_RING, s_rtc.head, s_rtc.fill, s_prev, RTC_RING + 1);
            s_prev_pending = s_prev[0] != '\0';
        }
    }
    s_rtc.magic = RTC_MAGIC;
    s_rtc.head = s_rtc.fill = 0;
    s_ring = (char *)heap_caps_malloc(RAM_RING, MALLOC_CAP_SPIRAM);
    log_tee_add(&s_sink);
    ESP_LOGI("picco.logs", "last start-up ended: %s", reason_text(s_reason));
}

static _Atomic bool s_uploading;

/* POST text to a script action. Apps Script runs doPost, then 302s to the
 * result; re-POSTing there fails and the work is already done, so stop at
 * the 302. (That also means an old script without the action looks the
 * same as success — sheet logging just silently no-ops until deployed.) */
static bool post_action(const char *gas, const char *tok, const char *action,
                        const char *body, size_t len,
                        int64_t task_deadline_us)
{
    char url[512];
    int un = snprintf(url, sizeof(url), "%s?action=%s&token=%s&device=Picco", gas, action, tok);
    if (un < 0 || un >= (int)sizeof(url)) return false;   /* truncated token: fail loudly */
    /* Handler-less POST: a trickling reply resets the 20 s per-op
     * timeout on every chunk and holds the upload task (and its
     * heavy-slot claim) without limit. 65 s wall clock ends it. */
    picco_http_deadline_t dl = { picco_http_deadline_in_ms(65000), false };
    dl.deadline_us = picco_heavy_deadline_min(dl.deadline_us,
                                              task_deadline_us);
    if (picco_http_deadline_expired(dl.deadline_us)) return false;
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .event_handler = picco_http_deadline_ev,
        .user_data = &dl,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
        .timeout_ms = 20000,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    bool ok = false;
    if (c) {
        esp_http_client_set_header(c, "Content-Type", "text/plain; charset=utf-8");
        esp_http_client_set_post_field(c, body, (int)len);
        if (esp_http_client_perform(c) == ESP_OK) {
            int st = esp_http_client_get_status_code(c);
            ok = st == 200 || picco_http_is_redirect(c);
        }
        esp_http_client_cleanup(c);
    }
    return ok;
}

static size_t json_escape(char *out, size_t cap, const char *s, size_t n)
{
    size_t o = 0;
    for (size_t i = 0; i < n && o + 7 < cap; ++i) {
        unsigned char ch = (unsigned char)s[i];
        if (ch == '"' || ch == '\\') { out[o++] = '\\'; out[o++] = (char)ch; }
        else if (ch < 0x20) o += (size_t)snprintf(out + o, cap - o, "\\u%04x", ch);
        else out[o++] = (char)ch;
    }
    out[o] = '\0';
    return o;
}

/* snprintf into json at *o, clamped: the return is the would-be
 * length, so adding it raw can push o past cap and underflow the
 * next cap-o into a heap overflow (escaped lines expand 6x). */
static void json_addf(char *json, size_t cap, size_t *o, const char *fmt, ...)
{
    if (*o + 1 >= cap) return;
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(json + *o, cap - *o, fmt, ap);
    va_end(ap);
    if (n > 0) *o += (size_t)n < cap - *o ? (size_t)n : cap - *o - 1;
}

/* Mirror this session to the spreadsheet's Logs tab: first call rewrites
 * the tab (log_session), later calls append only lines not yet sent
 * (log_append, one JSON batch). Throttled to once a minute unless a crash
 * report is pending; runs inside the upload claim, never on the UI task. */
static void sheet_sync(const char *gas, const char *tok,
                       int64_t task_deadline_us)
{
    int64_t now_ms = esp_timer_get_time() / 1000;
    if (s_sheet_started && !s_prev_pending && now_ms - s_sheet_last_ms < 60000) return;
    if (!s_sheet_started) {
        char body[384];
        int n = snprintf(body, sizeof(body),
                         "{\"device\":\"Picco\",\"firmware\":\"%s\",\"boot_reason\":\"%s%s%s\"}",
                         esp_app_get_description()->version, reason_text(s_reason),
                         picco_safemode_active() ? " + SAFE MODE: " : "",
                         picco_safemode_reason());
        if (n < 0) return;
        if (n >= (int)sizeof(body)) n = (int)sizeof(body) - 1;
        if (!post_action(gas, tok, "log_session", body, (size_t)n,
                         task_deadline_us)) return;
        s_sheet_started = true;
        s_sheet_sent = 0;
    }
    ring_snap_t snap = ring_snapshot();
    uint64_t total = snap.total;
    bool prev_left = s_prev_pending && s_prev && s_prev[s_prev_sent];
    if (total == s_sheet_sent && !prev_left) { s_sheet_last_ms = now_ms; return; }

    /* Unsent segment of the ring (tail only if it wrapped past us).
     * s_sheet_sent can exceed total only if it was advanced past a
     * snapshot that later... it can't; clamp anyway, never underflow. */
    uint64_t want = total > s_sheet_sent ? total - s_sheet_sent : 0;
    size_t seg = want < snap.fill ? (size_t)want : snap.fill;
    char *raw = (char *)heap_caps_malloc(seg + 1, MALLOC_CAP_SPIRAM);
    /* Worst case per line: 400 chars escaped 6x + framing. The
     * per-line reserve check below stops the batch before a line
     * that cannot fit whole, so this cap only bounds batch size. */
    size_t json_cap = seg * 2 + RTC_RING * 2 + 4096;
    char *json = (char *)heap_caps_malloc(json_cap, MALLOC_CAP_SPIRAM);
    if (!raw || !json) { free(raw); free(json); return; }
    if (seg) {
        ring_snap_t used;
        size_t got = ring_copy_tail(raw, seg + 1, seg, &used);
        /* Copy may have retried on a newer snapshot: the segment is
         * the newest `got` bytes ending at used.total. */
        seg = got;
        total = used.total;
    } else {
        raw[0] = '\0';
    }

    size_t cap = json_cap, o = 0;
    json_addf(json, cap, &o, "{\"lines\":[");
    int lines = 0;
    /* After a crash, the previous start-up's tail goes first. */
    const char *srcs[2] = {prev_left ? s_prev + s_prev_sent : NULL, raw};
    size_t raw_consumed = 0;   /* bytes of raw actually put in this batch */
    size_t prev_consumed = 0;  /* same, for the crash tail */
    for (int s = 0; s < 2; ++s) {
        const char *p = srcs[s];
        if (!p) continue;
        /* Reserve: a 400-char line escapes to at most 2400 + framing.
         * Stopping before a line that cannot fit whole keeps the
         * JSON valid and the line for the next batch (it used to be
         * truncated in the JSON yet counted as sent). */
        while (*p && lines < 400 && o + 2600 < cap) {
            const char *eol = strchr(p, '\n');
            size_t ln = eol ? (size_t)(eol - p) : strlen(p);
            if (ln > 400) ln = 400;
            if (ln) {
                /* ESP log prefix "I (12345) tag: msg" -> level + ms. */
                char level = ' ', tbuf[16] = "";
                if (ln > 4 && strchr("IWE DV", p[0]) && p[1] == ' ' && p[2] == '(') {
                    level = p[0];
                    const char *close = memchr(p, ')', ln < 16 ? ln : 16);
                    if (close) snprintf(tbuf, sizeof(tbuf), "%.*s", (int)(close - p - 3), p + 3);
                }
                json_addf(json, cap, &o, "%s{\"t\":\"%s\",\"level\":\"%c\",\"line\":\"",
                          lines ? "," : "", tbuf, level == ' ' ? '-' : level);
                o += json_escape(json + o, cap - o, p, ln);
                json_addf(json, cap, &o, "\"}");
                lines++;
            }
            if (!eol) {
                if (s == 1) raw_consumed = seg;
                else prev_consumed = strlen(srcs[0]);
                break;
            }
            p = eol + 1;
            if (s == 1) raw_consumed = (size_t)(p - raw);
            else prev_consumed = (size_t)(p - srcs[0]);
        }
    }
    json_addf(json, cap, &o, "]}");
    /* Throttle even on failure: a dead script must not be retried
     * on every sync-finish upload. */
    s_sheet_last_ms = now_ms;
    if (!lines) {
        /* Only blank lines unsent: advance past them, nothing to post
         * (used to rescan the same blanks on every upload forever). */
        s_sheet_sent = total - (seg - raw_consumed);
        s_prev_sent += prev_consumed;
    } else if (post_action(gas, tok, "log_append", json, o,
                           task_deadline_us)) {
        /* Only advance past bytes actually sent; lines past the
         * 400-line/buffer cap go in the next batch, not dropped.
         * The crash tail resumes at s_prev_sent, not from the top. */
        s_sheet_sent = total - (seg - raw_consumed);
        s_prev_sent += prev_consumed;
    }
    free(raw);
    free(json);
}

bool picco_logs_upload(const char *why)
{
    /* Synchronous sync-finish upload: runs under the exempt SYNC
     * claim, per-POST 65 s deadlines only. The async path below
     * passes a whole-task budget instead. */
    return picco_logs_upload_budget(why, 0);
}

bool picco_logs_upload_budget(const char *why, int64_t task_deadline_us)
{
    /* One upload at a time, claimed here so the synchronous sync-finish
     * upload and the async crash-retry upload can't run together (both
     * read s_prev/s_ring and both could free(s_prev) — double-free). */
    if (atomic_exchange(&s_uploading, true)) return false;
    char gas[256] = {0}, tok[128] = {0};
    picco_sync_get_credentials(gas, sizeof(gas), tok, sizeof(tok));
    if (!gas[0] || !tok[0] || !s_ring) { atomic_store(&s_uploading, false); return false; }

    size_t cap = RAM_RING + RTC_RING + 1024;
    char *body = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!body) { atomic_store(&s_uploading, false); return false; }
    int8_t rssi = 0;
    wifi_ap_record_t ap = {0};
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) rssi = ap.rssi;
    muse_power_t pw = muse_state_power();
    int n = snprintf(body, cap,
                     "Picco log (%s)\nfirmware %s  uptime %llus  last start-up ended: %s%s%s\n"
                     "battery %d%% %dmV usb=%d charging=%d  wake_causes=0x%x\n"
                     "internal free %u (largest %u)  psram free %u  wifi rssi %d\n",
                     why ? why : "upload", esp_app_get_description()->version,
                     (unsigned long long)(esp_timer_get_time() / 1000000), reason_text(s_reason),
                     picco_safemode_active() ? " + SAFE MODE: " : "", picco_safemode_reason(),
                     pw.battery_pct, pw.battery_mv, pw.usb, pw.charging,
                     (unsigned)esp_sleep_get_wakeup_causes(),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), rssi);
    if (s_prev_pending && s_prev && s_prev[0]) {
        n += snprintf(body + n, cap - n, "\n--- before the crash ---\n%s\n--- this start-up ---\n", s_prev);
    } else {
        n += snprintf(body + n, cap - n, "\n");
    }
    if (n < (int)cap) n += (int)ring_copy_tail(body + n, cap - n, RAM_RING, NULL);

    if (n < 0) n = 0;
    if (n >= (int)cap) n = (int)cap - 1;
    bool ok = post_action(gas, tok, "log", body, (size_t)n,
                          task_deadline_us);
    free(body);
    sheet_sync(gas, tok, task_deadline_us);   /* Logs tab mirror */
    if (ok) s_prev_pending = false;   /* reported; buffer kept, see s_prev */
    atomic_store(&s_uploading, false);
    return ok;
}

bool picco_logs_crash_pending(void) { return s_prev_pending; }
const char *picco_logs_crash_tail(void) { return s_prev ? s_prev : ""; }
const char *picco_logs_reset_reason(void) { return reason_text(s_reason); }

static void upload_task(void *arg)
{
    /* Async upload claims the heavy slot: crash-log TLS used to run
     * straight through whatever sync/cards/OTA started after it.
     * (The synchronous sync-finish upload already holds SYNC and
     * must not claim.) Busy: skip; the caller retries in 2 min. */
    if (!picco_heavy_claim(PICCO_HEAVY_LOGS)) {
        ESP_LOGI("picco.logs", "log upload deferred: %s running",
                 picco_heavy_name(picco_heavy_owner()));
        picco_task_exit();
        return;
    }
    /* Whole-task budget: first upload stacks log + log_session
     * + log_append at 65 s each = 195 s, past the claim's 180 s
     * expiry (census 2026-12-29). Unsent lines stay unsent and
     * go in the next batch; s_sheet_sent only advances on a
     * landed POST. */
    bool ok = picco_logs_upload_budget(
        (const char *)arg, picco_http_deadline_in_ms(150000));
    picco_heavy_release(PICCO_HEAVY_LOGS);
    ESP_LOGI("picco.logs", "log upload %s", ok ? "stored in Drive" : "failed");
    picco_task_exit();
}

void picco_logs_upload_async(const char *why)
{
    if (atomic_load(&s_uploading)) return;   /* busy: the running upload carries the same tail */
    picco_task_spawn(upload_task, "picco_log", 6144, (void *)why, 2);
}
