/*
 * BOOX Picco — AI client (GET to the Apps Script: a GET survives its redirect).
 */
#include "picco_ai.h"
#include "picco_task.h"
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

static const char *TAG = "picco.ai";

#define AI_Q_MAX 400
#define AI_CTX_MAX 1200
#define AI_REPLY_MAX 16384   /* the script sends up to 3000 characters; JSON escapes can more than double them */

static picco_ai_status_t s_st;
static bool s_busy;   /* claimed/released with __atomic builtins */
static char s_task[12];
static char *s_q, *s_ctx;      /* PSRAM copies for the worker */
static char *s_text;           /* PSRAM */
static char *s_sugg;           /* PSRAM: suggested questions, one per line */
static bool s_quiet;           /* this job is the suggestions: leave the answer and status alone */

typedef struct { char *buf; size_t len; } body_t;

static esp_err_t on_http(esp_http_client_event_t *ev)
{
    body_t *b = (body_t *)ev->user_data;
    if (ev->event_id == HTTP_EVENT_ON_DATA && b && b->buf && ev->data_len > 0 &&
        !picco_http_is_redirect(ev->client)) {
        size_t n = (size_t)ev->data_len;
        if (b->len + n >= AI_REPLY_MAX) n = AI_REPLY_MAX - 1 - b->len;
        memcpy(b->buf + b->len, ev->data, n);
        b->len += n;
        b->buf[b->len] = '\0';
    }
    return ESP_OK;
}

static void url_encode(const char *in, char *out, size_t cap)
{
    static const char HEX[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && o + 4 < cap; ++p) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
            *p == '-' || *p == '_' || *p == '.' || *p == '~') {
            out[o++] = (char)*p;
        } else {
            out[o++] = '%';
            out[o++] = HEX[*p >> 4];
            out[o++] = HEX[*p & 15];
        }
    }
    out[o] = '\0';
}

/* strlcpy that never leaves a split UTF-8 sequence at the cut. */
static void copy_utf8(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src) return;
    size_t n = strlcpy(dst, src, cap);
    if (n < cap) return;                    /* fit whole */
    size_t len = cap - 1;
    while (len && ((unsigned char)dst[len - 1] & 0xC0) == 0x80) len--;
    if (len && (unsigned char)dst[len - 1] >= 0xC0) len--;  /* lead byte */
    dst[len] = '\0';
}

static void set_status(const char *m)
{
    strlcpy(s_st.status, m, sizeof(s_st.status));
    s_st.seq++;
}

static void ai_task(void *arg)
{
    char gas[256] = {0}, token[128] = {0};
    picco_sync_get_credentials(gas, sizeof(gas), token, sizeof(token));
    char *url = (char *)heap_caps_malloc(8192, MALLOC_CAP_SPIRAM);
    char *eq = (char *)heap_caps_malloc(AI_Q_MAX * 3 + 1, MALLOC_CAP_SPIRAM);
    char *ec = (char *)heap_caps_malloc(AI_CTX_MAX * 3 + 1, MALLOC_CAP_SPIRAM);
    char *etok = (char *)heap_caps_malloc(128 * 3 + 1, MALLOC_CAP_SPIRAM);
    body_t body = {(char *)heap_caps_malloc(AI_REPLY_MAX, MALLOC_CAP_SPIRAM), 0};
    const bool quiet = s_quiet;
    picco_ai_status_t keep = s_st;   /* restored after quiet work */
    if (!quiet) s_st.ok = false;   /* quiet: Follow stays visible */
    if (!url || !eq || !ec || !etok || !body.buf) {
        set_status("Out of memory");
    } else {
        body.buf[0] = '\0';
        url_encode(s_q ? s_q : "", eq, AI_Q_MAX * 3 + 1);
        url_encode(s_ctx ? s_ctx : "", ec, AI_CTX_MAX * 3 + 1);
        url_encode(token, etok, 128 * 3 + 1);
        snprintf(url, 8192, "%s?action=ai&token=%s&task=%s&q=%s&ctx=%s", gas, etok, s_task, eq, ec);
        esp_http_client_config_t cfg = {
            .url = url,
            .event_handler = on_http,
            .user_data = &body,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .timeout_ms = quiet ? 12000 : 45000,   /* suggestions must never hold Ask hostage */
            .max_redirection_count = 5,
            .buffer_size = 8192,
            .buffer_size_tx = 8192,
        };
        esp_http_client_handle_t c = esp_http_client_init(&cfg);
        esp_err_t err = c ? esp_http_client_perform(c) : ESP_ERR_NO_MEM;
        int code = c ? esp_http_client_get_status_code(c) : 0;
        if (c) esp_http_client_cleanup(c);
        if (err != ESP_OK || code != 200) {
            ESP_LOGW(TAG, "ai request: %s, HTTP %d", esp_err_to_name(err), code);
            set_status("Couldn't reach your Apps Script (Wi-Fi?)");
        } else {
            cJSON *r = cJSON_Parse(body.buf);
            const cJSON *ok = r ? cJSON_GetObjectItem(r, "ok") : NULL;
            const cJSON *text = r ? cJSON_GetObjectItem(r, "text") : NULL;
            const cJSON *e = r ? cJSON_GetObjectItem(r, "error") : NULL;
            if (quiet && cJSON_IsTrue(ok) && cJSON_IsString(text)) {
                if (!s_sugg) s_sugg = (char *)heap_caps_malloc(512, MALLOC_CAP_SPIRAM);
                if (s_sugg) copy_utf8(s_sugg, 512, text->valuestring);
            } else if (cJSON_IsTrue(ok) && cJSON_IsString(text)) {
                if (!s_text) s_text = (char *)heap_caps_malloc(AI_REPLY_MAX, MALLOC_CAP_SPIRAM);
                if (s_text) {
                    copy_utf8(s_text, AI_REPLY_MAX, text->valuestring);
                    s_st.ok = true;
                    set_status("Done");
                } else {
                    set_status("Out of memory");
                }
            } else {
                char m[64];
                if (cJSON_IsString(e)) {
                    snprintf(m, sizeof(m), "%.60s", e->valuestring);
                } else {
                    /* Not our JSON: say what it was, and log its start. */
                    ESP_LOGW(TAG, "ai reply not understood (%u bytes): %.200s", (unsigned)body.len, body.buf ? body.buf : "");
                    snprintf(m, sizeof(m), "%s", body.buf && body.buf[0] == '<' ? "The script sent a web page: deploy a new version"
                                                 : body.len >= AI_REPLY_MAX - 1 ? "Reply too long for the Picco"
                                                                                : "Unexpected reply (see log)");
                }
                set_status(m);
            }
            cJSON_Delete(r);
        }
    }
    free(url); free(eq); free(ec); free(etok); free(body.buf);
    free(s_q); free(s_ctx);
    s_q = s_ctx = NULL;
    if (quiet) {   /* the answer on screen and its status stay as they were */
        uint32_t seq = s_st.seq;
        s_st = keep;
        s_st.seq = seq;
        s_st.sugg_seq++;
    }
    s_quiet = false;
    __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
    s_st.busy = false;
    s_st.seq++;
    picco_task_exit();
}

bool picco_ai_configured(void)
{
    char gas[256] = {0}, token[128] = {0};
    picco_sync_get_credentials(gas, sizeof(gas), token, sizeof(token));
    return gas[0] && token[0];
}

esp_err_t picco_ai_start(const char *task, const char *question, const char *context)
{
    if (__atomic_exchange_n(&s_busy, true, __ATOMIC_ACQ_REL))
        return ESP_ERR_INVALID_STATE;
    if (!picco_ai_configured()) {
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        set_status("Set up your Apps Script first (Connect)");
        return ESP_ERR_INVALID_STATE;
    }
    strlcpy(s_task, task ? task : "ask", sizeof(s_task));
    strlcpy(s_st.task, s_task, sizeof(s_st.task));
    s_q = (char *)heap_caps_calloc(1, AI_Q_MAX + 1, MALLOC_CAP_SPIRAM);
    s_ctx = (char *)heap_caps_calloc(1, AI_CTX_MAX + 1, MALLOC_CAP_SPIRAM);
    if (!s_q || !s_ctx) { free(s_q); free(s_ctx); s_q = s_ctx = NULL;
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE); return ESP_ERR_NO_MEM; }
    if (question) copy_utf8(s_q, AI_Q_MAX + 1, question);
    if (context) copy_utf8(s_ctx, AI_CTX_MAX + 1, context);
    s_st.busy = true;
    set_status("Thinking...");
    if (!picco_task_spawn(ai_task, "picco_ai", 8192, NULL, 3)) {
        free(s_q); free(s_ctx); s_q = s_ctx = NULL;
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        s_st.busy = false;
        set_status("Out of memory");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t picco_ai_suggest_start(const char *context)
{
    if (__atomic_exchange_n(&s_busy, true, __ATOMIC_ACQ_REL))
        return ESP_ERR_INVALID_STATE;
    if (!picco_ai_configured()) {
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        return ESP_ERR_INVALID_STATE;
    }
    s_q = (char *)heap_caps_calloc(1, AI_Q_MAX + 1, MALLOC_CAP_SPIRAM);
    s_ctx = (char *)heap_caps_calloc(1, AI_CTX_MAX + 1, MALLOC_CAP_SPIRAM);
    if (!s_q || !s_ctx) { free(s_q); free(s_ctx); s_q = s_ctx = NULL;
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE); return ESP_ERR_NO_MEM; }
    if (context) copy_utf8(s_ctx, AI_CTX_MAX + 1, context);
    strlcpy(s_task, "suggest", sizeof(s_task));
    if (s_sugg) s_sugg[0] = '\0';   /* stale suggestions from last time aren't fresh ones */
    s_quiet = true;   /* not s_st.busy: nothing on screen says "Thinking" */
    if (!picco_task_spawn(ai_task, "picco_ai", 8192, NULL, 3)) {
        free(s_q); free(s_ctx); s_q = s_ctx = NULL;
        s_quiet = false;
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

const char *picco_ai_suggestions(void) { return s_sugg ? s_sugg : ""; }
bool picco_ai_busy(void) { return __atomic_load_n(&s_busy, __ATOMIC_ACQUIRE); }
bool picco_ai_suggest_pending(void) { return picco_ai_busy() && s_quiet; }

void picco_ai_get_status(picco_ai_status_t *out) { if (out) *out = s_st; }
const char *picco_ai_text(void) { return s_text ? s_text : ""; }
