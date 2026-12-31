/*
 * BOOX Picco — AI client (GET to the Apps Script: a GET survives its redirect).
 */
#include "picco_ai.h"
#include "picco_ai_parse.h"
#include "picco_heavy.h"
#include "picco_task.h"
#include "picco_sync.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "picco_http.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "picco.ai";

#define AI_Q_MAX 400
#define AI_CTX_MAX 1200
#define AI_REPLY_MAX 16384   /* the script sends up to 3000 characters; JSON escapes can more than double them */

static picco_ai_status_t s_st;
static bool s_busy;   /* claimed/released with __atomic builtins */
static char *s_text[2];        /* PSRAM double buffer: worker writes the
                                  inactive one, then swaps, so the UI
                                  never renders a half-written answer */
static int s_text_cur;         /* index the UI reads (atomic) */
static char *s_sugg;           /* PSRAM: suggested questions, one per line */
static bool s_quiet;           /* this job is the suggestions: leave the answer and status alone */
/* Hung-worker abandonment (briefing/store pattern): gen + start
 * stamp. The whole-task budget is 90 s (20 s quiet), but a worker
 * hung in TLS past it kept s_busy set forever, wedging Ask,
 * heavy_busy_what, sleep_blocked and USB drive enable (which
 * refuses while ai_busy) until reboot. Abandon bumps the gen and
 * clears busy/heavy; the per-job buffers below mean a late worker
 * frees only its own q/ctx, and every shared write (status, text
 * swap, suggestions, finish) is gen-guarded. */
static _Atomic uint32_t s_gen;
static _Atomic int64_t s_started_us;   /* Thinking clock + hung stamp */
static bool gen_current(uint32_t gen)
{
    return atomic_load(&s_gen) == gen;
}
typedef struct {
    uint32_t gen;
    bool quiet;
    char task[16];
    char *q, *ctx;      /* PSRAM copies, owned by the worker */
} ai_job_t;

static void set_status(const char *m)
{
    picco_ai_copy_status(s_st.status, sizeof(s_st.status), m);
    s_st.seq++;
}
static void set_status_gen(uint32_t gen, const char *m)
{
    if (gen_current(gen)) set_status(m);
}

static void ai_task(void *arg)
{
    ai_job_t *job = (ai_job_t *)arg;
    const uint32_t gen = job->gen;
    char gas[256] = {0}, token[128] = {0};
    picco_sync_get_credentials(gas, sizeof(gas), token, sizeof(token));
    char *url = (char *)heap_caps_malloc(8192, MALLOC_CAP_SPIRAM);
    char *eq = (char *)heap_caps_malloc(AI_Q_MAX * 3 + 1, MALLOC_CAP_SPIRAM);
    char *ec = (char *)heap_caps_malloc(AI_CTX_MAX * 3 + 1, MALLOC_CAP_SPIRAM);
    char *etok = (char *)heap_caps_malloc(128 * 3 + 1, MALLOC_CAP_SPIRAM);
    char *body_buf = (char *)heap_caps_malloc(AI_REPLY_MAX, MALLOC_CAP_SPIRAM);
    size_t body_len = 0;
    bool too_big = false;
    const bool quiet = job->quiet;
    bool quiet_ok = false;
    picco_ai_status_t keep = s_st;   /* restored after quiet work */
    if (!quiet && gen_current(gen)) s_st.ok = false;   /* quiet: Follow stays visible */
    if (!url || !eq || !ec || !etok || !body_buf) {
        set_status_gen(gen, "Out of memory");
    } else {
        body_buf[0] = '\0';
        picco_ai_url_encode(job->q ? job->q : "", eq, AI_Q_MAX * 3 + 1);
        picco_ai_url_encode(job->ctx ? job->ctx : "", ec, AI_CTX_MAX * 3 + 1);
        picco_ai_url_encode(token, etok, 128 * 3 + 1);
        if (!picco_ai_url_https(gas)) {
            /* The token rides in this URL: never send it over http. */
            set_status_gen(gen, "Apps Script URL must start https://");
            goto done;
        }
        for (int i = 0; i < 5; i++)   /* follower checks lowercase https */
            if (gas[i] >= 'A' && gas[i] <= 'Z') gas[i] = (char)(gas[i] - 'A' + 'a');
        int un = snprintf(url, 8192, "%s%saction=ai&token=%s&task=%s&q=%s&ctx=%s",
                          gas, strchr(gas, '?') ? "&" : "?", etok, job->task, eq, ec);
        if (un < 0 || un >= 8192) {   /* a cut URL asks the wrong thing */
            set_status_gen(gen, "Apps Script URL too long");
            goto done;
        }
        esp_http_client_config_t cfg = {
            .url = url,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .timeout_ms = quiet ? 12000 : 60000,   /* suggestions must never hold Ask hostage */
            .max_redirection_count = 5,
            .buffer_size = 8192,
            .buffer_size_tx = 8192,
        };
        esp_http_client_handle_t c = esp_http_client_init(&cfg);
        /* open_follow, not perform(): perform() follows redirects
         * internally and would silently downgrade https -> http with
         * the token in the URL; the follower rejects a downgrade
         * before any body is read. Oversize/truncated replies fail
         * honestly instead of parsing a clipped body. */
        /* Per-read timeouts alone let a trickling server hold the
         * heavy slot for hours: one byte just under each timeout.
         * The whole reply gets a wall-clock deadline too. */
        int64_t deadline_us = esp_timer_get_time() +
                              (quiet ? 20000000LL : 90000000LL);
        int code = c ? picco_http_open_follow_deadline(c, deadline_us) : 0;
        bool timed_out = esp_timer_get_time() > deadline_us;
        bool read_ok = code == 200 && !timed_out;
        if (read_ok) {
            int64_t want = esp_http_client_get_content_length(c);
            if (want > AI_REPLY_MAX - 1) { too_big = true; read_ok = false; }
            int r = 0;
            while (read_ok && (r = esp_http_client_read(
                       c, body_buf + body_len,
                       (int)(AI_REPLY_MAX - 1 - body_len))) > 0) {
                body_len += (size_t)r;
                if (esp_timer_get_time() > deadline_us) {
                    timed_out = true;
                    read_ok = false;
                    break;
                }
                if (body_len >= AI_REPLY_MAX - 1) {
                    char extra;
                    if (esp_http_client_read(c, &extra, 1) > 0) too_big = true;
                    break;
                }
            }
            if (r < 0) read_ok = false;
            if (want >= 0 && body_len != (size_t)want) read_ok = false;
            /* Chunked replies have no length to check: a dropped
             * connection mid-body must not parse as a whole answer. */
            /* Apps Script replies chunked and the completeness flag
             * can stay false after the whole JSON arrived (Ask dash
             * "doesn't work"): a body ending in } is whole; the JSON
             * parse below is the real judge. */
            if (want < 0 && !too_big && body_len > 0 &&
                !esp_http_client_is_complete_data_received(c)) {
                size_t e = body_len;
                while (e > 0 && (body_buf[e-1] == ' ' ||
                       body_buf[e-1] == '\n' || body_buf[e-1] == '\r' ||
                       body_buf[e-1] == '\t')) e--;
                if (e == 0 || body_buf[e-1] != '}') read_ok = false;
            }
            body_buf[body_len] = '\0';
        }
        if (c) {
            esp_http_client_close(c);
            esp_http_client_cleanup(c);
        }
        if (!read_ok) {
            ESP_LOGW(TAG, "ai request: HTTP %d, body %u B%s", code,
                     (unsigned)body_len, too_big ? " (too big)" : "");
            if (too_big) set_status_gen(gen, "Reply too long for the Picco");
            else if (timed_out) set_status_gen(gen, "Apps Script took too long - try again");
            else {
                char m[64];
                picco_ai_http_message(code, m, sizeof(m));
                set_status_gen(gen, m);
            }
        } else {
            cJSON *r = cJSON_Parse(body_buf);
            const cJSON *ok = r ? cJSON_GetObjectItem(r, "ok") : NULL;
            const cJSON *text = r ? cJSON_GetObjectItem(r, "text") : NULL;
            const cJSON *e = r ? cJSON_GetObjectItem(r, "error") : NULL;
            if (quiet) {
                /* A quiet job must never touch the answer on screen:
                 * falling through on a blank reply (or sugg OOM)
                 * swapped s_text under Harry's answer. */
                if (gen_current(gen) && cJSON_IsTrue(ok) && cJSON_IsString(text) &&
                    picco_ai_has_content(text->valuestring)) {
                    if (!s_sugg) s_sugg = (char *)heap_caps_malloc(512, MALLOC_CAP_SPIRAM);
                    if (s_sugg && gen_current(gen)) {
                        picco_ai_copy_answer(s_sugg, 512, text->valuestring);
                        quiet_ok = true;
                    }
                }
            } else if (gen_current(gen) && cJSON_IsTrue(ok) && cJSON_IsString(text) &&
                       picco_ai_has_content(text->valuestring)) {
                int next = 1 - __atomic_load_n(&s_text_cur, __ATOMIC_ACQUIRE);
                if (!s_text[next])
                    s_text[next] = (char *)heap_caps_malloc(AI_REPLY_MAX, MALLOC_CAP_SPIRAM);
                if (s_text[next]) {
                    picco_ai_copy_answer(s_text[next], AI_REPLY_MAX, text->valuestring);
                    if (gen_current(gen)) {
                        __atomic_store_n(&s_text_cur, next, __ATOMIC_RELEASE);
                        s_st.ok = true;
                        set_status_gen(gen, "Done");
                    }
                } else {
                    set_status_gen(gen, "Out of memory");
                }
            } else if (cJSON_IsTrue(ok)) {
                /* ok with no/empty/non-string text is not a web page
                 * or a mystery: say the answer came back empty. */
                set_status_gen(gen, "dash sent an empty answer - try again");
            } else {
                char m[64];
                if (cJSON_IsString(e) && e->valuestring[0]) {
                    picco_ai_copy_status(m, sizeof(m), e->valuestring);
                } else {
                    /* Not our JSON: say what it was, and log its start. */
                    ESP_LOGW(TAG, "ai reply not understood (%u bytes): %.200s", (unsigned)body_len, body_buf ? body_buf : "");
                    snprintf(m, sizeof(m), "%s", body_buf && body_buf[0] == '<' ? "The script sent a web page: deploy a new version"
                                                 : body_len >= AI_REPLY_MAX - 1 ? "Reply too long for the Picco"
                                                                                : "Unexpected reply (see log)");
                }
                set_status_gen(gen, m);
            }
            cJSON_Delete(r);
        }
    }
done:
    free(url); free(eq); free(ec); free(etok); free(body_buf);
    free(job->q); free(job->ctx); free(job);
    if (gen_current(gen)) {
        if (quiet) {   /* the answer on screen and its status stay as they were */
            uint32_t seq = s_st.seq;
            s_st = keep;
            s_st.seq = seq;
            if (quiet_ok) s_st.sugg_seq++;   /* failed fetch: no new suggestions */
        }
        s_quiet = false;
        /* Publish completion BEFORE releasing busy/heavy: the other way
         * round, a queued tap could start the next job in the gap and
         * this task's late busy/seq writes would clobber its status
         * (the UI then saved the old answer as the new app/note). */
        s_st.busy = false;
        s_st.seq++;
        picco_heavy_release(PICCO_HEAVY_AI);
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
    }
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
    if (!picco_ai_task_valid(task)) return ESP_ERR_INVALID_ARG;
    if (__atomic_exchange_n(&s_busy, true, __ATOMIC_ACQ_REL))
        return ESP_ERR_INVALID_STATE;
    /* One heavy TLS job at a time: Ask/translate used to run its
     * 8K-buffer TLS straight through sync/OTA/cards. */
    if (!picco_heavy_claim(PICCO_HEAVY_AI)) {
        char m[80];
        snprintf(m, sizeof(m), "Busy: %s running - try again in a bit",
                 picco_heavy_name(picco_heavy_owner()));
        s_st.ok = false;   /* a refusal is not a fresh completion */
        set_status(m);
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        return ESP_ERR_INVALID_STATE;
    }
    if (!picco_ai_configured()) {
        picco_heavy_release(PICCO_HEAVY_AI);
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        s_st.ok = false;
        set_status("Set up your Apps Script first (Connect)");
        return ESP_ERR_INVALID_STATE;
    }
    ai_job_t *job = (ai_job_t *)heap_caps_calloc(1, sizeof(ai_job_t),
                                                 MALLOC_CAP_SPIRAM);
    if (job) {
        job->q = (char *)heap_caps_calloc(1, AI_Q_MAX + 1, MALLOC_CAP_SPIRAM);
        job->ctx = (char *)heap_caps_calloc(1, AI_CTX_MAX + 1, MALLOC_CAP_SPIRAM);
    }
    if (!job || !job->q || !job->ctx) {
        if (job) { free(job->q); free(job->ctx); free(job); }
        picco_heavy_release(PICCO_HEAVY_AI);
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        s_st.ok = false;
        set_status("Out of memory");
        return ESP_ERR_NO_MEM; }
    strlcpy(job->task, task, sizeof(job->task));
    strlcpy(s_st.task, job->task, sizeof(s_st.task));
    if (question) picco_ai_copy_utf8(job->q, AI_Q_MAX + 1, question);
    if (context) picco_ai_copy_utf8(job->ctx, AI_CTX_MAX + 1, context);
    s_st.busy = true;
    s_st.ok = false;   /* the old answer is not this job's result */
    s_quiet = false;
    job->gen = atomic_fetch_add(&s_gen, 1) + 1;
    atomic_store(&s_started_us, esp_timer_get_time());
    set_status("Thinking...");
    if (!picco_task_spawn(ai_task, "picco_ai", 8192, job, 3)) {
        free(job->q); free(job->ctx); free(job);
        picco_heavy_release(PICCO_HEAVY_AI);
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        s_st.busy = false;
        s_st.ok = false;
        set_status("Out of memory");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t picco_ai_suggest_start(const char *context)
{
    if (__atomic_exchange_n(&s_busy, true, __ATOMIC_ACQ_REL))
        return ESP_ERR_INVALID_STATE;
    if (!picco_heavy_claim(PICCO_HEAVY_AI)) {
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        return ESP_ERR_INVALID_STATE;   /* quiet job: never queue behind TLS */
    }
    if (!picco_ai_configured()) {
        picco_heavy_release(PICCO_HEAVY_AI);
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        return ESP_ERR_INVALID_STATE;
    }
    ai_job_t *job = (ai_job_t *)heap_caps_calloc(1, sizeof(ai_job_t),
                                                 MALLOC_CAP_SPIRAM);
    if (job) {
        job->q = (char *)heap_caps_calloc(1, AI_Q_MAX + 1, MALLOC_CAP_SPIRAM);
        job->ctx = (char *)heap_caps_calloc(1, AI_CTX_MAX + 1, MALLOC_CAP_SPIRAM);
    }
    if (!job || !job->q || !job->ctx) {
        if (job) { free(job->q); free(job->ctx); free(job); }
        picco_heavy_release(PICCO_HEAVY_AI);
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE); return ESP_ERR_NO_MEM; }
    if (context) picco_ai_copy_utf8(job->ctx, AI_CTX_MAX + 1, context);
    strlcpy(job->task, "suggest", sizeof(job->task));
    job->quiet = true;
    /* Keep the last suggestions until fresh ones land: clearing
     * here meant a failed quiet fetch erased them for nothing. */
    s_quiet = true;   /* not s_st.busy: nothing on screen says "Thinking" */
    job->gen = atomic_fetch_add(&s_gen, 1) + 1;
    atomic_store(&s_started_us, esp_timer_get_time());
    if (!picco_task_spawn(ai_task, "picco_ai", 8192, job, 3)) {
        free(job->q); free(job->ctx); free(job);
        picco_heavy_release(PICCO_HEAVY_AI);
        s_quiet = false;
        __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void picco_ai_abandon_if_hung(void)
{
    if (!picco_worker_hung(picco_ai_busy(),
                           atomic_load(&s_started_us),
                           esp_timer_get_time()))
        return;
    ESP_LOGW(TAG, "ai worker hung >175s: abandoning");
    atomic_fetch_add(&s_gen, 1);
    picco_heavy_release(PICCO_HEAVY_AI);
    if (!s_quiet) {
        s_st.busy = false;
        s_st.ok = false;
        set_status("dash took too long - try again");
    }
    s_quiet = false;
    __atomic_store_n(&s_busy, false, __ATOMIC_RELEASE);
}

const char *picco_ai_suggestions(void) { return s_sugg ? s_sugg : ""; }
bool picco_ai_busy(void) { return __atomic_load_n(&s_busy, __ATOMIC_ACQUIRE); }
bool picco_ai_suggest_pending(void) { return picco_ai_busy() && s_quiet; }

void picco_ai_get_status(picco_ai_status_t *out)
{
    if (!out) return;
    *out = s_st;   /* may be torn mid-write: sanitize the copy */
    out->elapsed_s = 0;
    int64_t started_us = atomic_load(&s_started_us);
    if (out->busy && started_us) {
        int64_t us = esp_timer_get_time() - started_us;
        if (us > 0) out->elapsed_s = (uint32_t)(us / 1000000);
    }
    picco_ai_status_sane(out->task, sizeof(out->task),
                         out->status, sizeof(out->status));
}
const char *picco_ai_text(void)
{
    char *t = s_text[__atomic_load_n(&s_text_cur, __ATOMIC_ACQUIRE)];
    return t ? t : "";
}
