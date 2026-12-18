/*
 * BOOX Picco — live typed turns to dash (the Muse agent) over Home Link.
 *
 * Why not muse_chat_link.c: on this board (CONFIG_MUSE_HATCH=n) that backend
 * only carries voice notes (WAV upload, 1 KB caption replies, 60 s timeout).
 * A fresh-news turn is typed text, a multi-KB reply, and minutes of agent
 * research, so this client speaks the same wire protocol itself:
 * subscribe first (replies never ride the /chat/stream response — that is
 * only an ack with message ids), then post {node_id, message,
 * output_modality:"text"}, then collect delta/final events correlated by
 * reply_to_message_id. Headers and event shapes mirror muse_chat_link.c.
 */
#include "picco_muse_text.h"
#include "picco_hw.h"
#include "muse_link.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/* Provided by the app glue (esp32/main/muse_glue.c): Link's node id, the
 * identity link.register sends. Every /chat/stream body must name it. */
const char *muse_chat_node_id(void);

static const char *TAG = "picco.muse";

#define REPLY_MAX 6144        /* committed finals + live delta, PSRAM */
#define SUB_LINE_MAX 16384        /* one subscription NDJSON line, PSRAM */
#define ACK_MAX 2048
#define SETTLE_US 8000000LL   /* quiet after a final: the turn is done */
#define TIMEOUT_US 120000000LL /* hard cap even with a partial reply */
#define NO_REPLY_TIMEOUT_US 45000000LL /* nothing arrived: cached briefing wins */
#define BRIEFING_CACHE "/sdcard/.picco_state/dash-briefing.txt"

static picco_muse_state_t s_state;
static SemaphoreHandle_t s_lock;
static char *s_committed;     /* PSRAM, finals joined */
static char *s_delta;         /* PSRAM, streaming text of the open message */
static char *s_reply;         /* PSRAM, committed + delta, for the UI */
static char *s_line;          /* PSRAM, subscription line gather */
static size_t s_line_len;
static bool s_line_overflow;
static char s_ack[ACK_MAX];
static size_t s_ack_len;
static int64_t s_sub_id, s_post_id;
/* Link req status semantics (noise_control.h): the HTTP status rides the
 * response head frame only; later body chunks carry status 0, and -1/-2/-3
 * end the stream. Latch the head status per request, like muse_chat_link's
 * on_frame (if (status) rx->status = status). Treating a final status-0
 * chunk as the HTTP status was the "dash didn't take it (0)" bug, and
 * gating subscription parsing on status==200 dropped every reply chunk. */
static int s_sub_status, s_post_status;
static uint32_t s_gen;        /* bumped per turn; stale frames dropped */
static char s_note_id[80], s_parent_id[80];
static char s_delta_msg[80];
static char s_seen[4][80];    /* final message ids already committed */
static int s_seen_count;
static bool s_have_final;
static int64_t s_started_us, s_last_event_us;
/* Diagnosis + one safe retry (Harry 2026-12-18: turn landed in his OTHER
 * dash account, reply never came back). Routing is by the paired VM
 * session, not node_id: subscribe {} and post ride the same Link session
 * to the VM the device key is bound to. So log identity/stage/ids, name
 * the stage in status, and retry ONCE only when the turn was never acked
 * (acked + no reply = wrong-account pairing or dropped reply; reposting
 * would duplicate the turn in that other account). */
static char s_stage[24] = "idle";
static bool s_acked, s_retried;
static int64_t s_retry_at_us;
static char s_prompt_full[1024];
static bool s_news_turn;

static void ensure_lock(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
}

static char *psram(size_t n)
{
    return (char *)heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static bool ensure_buffers(void)
{
    if (!s_committed) s_committed = psram(REPLY_MAX);
    if (!s_delta) s_delta = psram(REPLY_MAX);
    if (!s_reply) s_reply = psram(REPLY_MAX);
    if (!s_line) s_line = psram(SUB_LINE_MAX);
    return s_committed && s_delta && s_reply && s_line;
}

/* Append whole UTF-8 characters; never split a sequence at the cap. */
static void append_text(char *out, size_t cap, const char *text)
{
    size_t used = strlen(out), n = strlen(text);
    if (used + 1 >= cap) return;
    if (n >= cap - used) {
        n = cap - used - 1;
        while (n && ((unsigned char)text[n] & 0xC0) == 0x80) n--;
    }
    memcpy(out + used, text, n);
    out[used + n] = '\0';
}

static void rebuild_reply_locked(void)
{
    s_reply[0] = '\0';
    append_text(s_reply, REPLY_MAX, s_committed);
    if (s_delta[0]) {
        if (s_reply[0]) append_text(s_reply, REPLY_MAX, "\n\n");
        append_text(s_reply, REPLY_MAX, s_delta);
    }
    s_state.seq++;
}

static void set_status_locked(const char *msg)
{
    strlcpy(s_state.status, msg, sizeof(s_state.status));
    s_state.seq++;
    ESP_LOGI(TAG, "[%s] %s", s_stage, msg);
}

static void set_stage_locked(const char *stage, const char *msg)
{
    strlcpy(s_stage, stage, sizeof(s_stage));
    set_status_locked(msg);
}

static void save_reply_locked(void)
{
    if (!picco_sd_mounted() || !s_reply[0]) return;
    mkdir("/sdcard/muse", 0775);
    time_t now = time(NULL);
    struct tm t = {0};
    localtime_r(&now, &t);
    char path[128];
    snprintf(path, sizeof(path), "/sdcard/muse/%04d%02d%02d_%02d%02d%02d.txt",
             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "Prompt: %s\n----------------------------------------\n\n%s\n",
                s_state.prompt, s_reply);
        fclose(f);
    }
    if (s_state.news) {
        /* The briefing cache: what Today/Dash show when live is unreachable,
         * and what the cron-published briefing.txt would otherwise supply. */
        mkdir("/sdcard/.picco_state", 0775);
        char tmp[160];
        snprintf(tmp, sizeof(tmp), "%s.part", BRIEFING_CACHE);
        f = fopen(tmp, "wb");
        if (f) {
            fprintf(f, "dash briefing - %04d-%02d-%02d %02d:%02d\n\n%s\n",
                    t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, s_reply);
            if (fclose(f) == 0) {
                remove(BRIEFING_CACHE);
                rename(tmp, BRIEFING_CACHE);
            } else {
                remove(tmp);
            }
        }
    }
}

/* End the turn. Caller holds the lock; requests are cancelled outside it
 * (cancel may wait on Link's session task, which calls our callbacks). */
static void finish_locked(bool ok, const char *status, int64_t *cancel_sub, int64_t *cancel_post)
{
    *cancel_sub = s_sub_id;
    *cancel_post = s_post_id;
    s_sub_id = s_post_id = 0;
    s_gen++;
    s_state.busy = false;
    s_state.ok = ok;
    if (ok) save_reply_locked();
    set_status_locked(status);
}

static void cancel_both(int64_t sub, int64_t post)
{
    if (sub) muse_link_req_cancel(sub);
    if (post) muse_link_req_cancel(post);
}

/* Fail the turn; if dash never acked it and we have not retried, schedule
 * one re-send (tick fires it once Link is ready again). Caller holds lock. */
static void fail_locked(const char *status, int64_t *cancel_sub, int64_t *cancel_post)
{
    if (!s_acked && !s_retried && s_prompt_full[0]) {
        s_retried = true;
        s_retry_at_us = esp_timer_get_time() + 3000000LL;
        char msg[80];
        snprintf(msg, sizeof(msg), "%s failed - retrying once...", s_stage);
        finish_locked(false, msg, cancel_sub, cancel_post);
        return;
    }
    finish_locked(false, status, cancel_sub, cancel_post);
}

static bool related_locked(const char *msg, const char *reply_to)
{
    (void)msg;
    if (!s_note_id[0]) return true;   /* ack not in yet: provisional */
    if (!reply_to[0]) return true;    /* unparented live replies follow the turn */
    return strcmp(reply_to, s_note_id) == 0 || strcmp(reply_to, s_parent_id) == 0;
}

static bool seen_locked(const char *msg)
{
    for (int i = 0; i < s_seen_count; i++)
        if (strcmp(s_seen[i], msg) == 0) return true;
    return false;
}

static void commit_final_locked(const char *msg, const char *text)
{
    if (!text[0] || seen_locked(msg)) return;
    if (s_seen_count < 4) strlcpy(s_seen[s_seen_count++], msg, sizeof(s_seen[0]));
    if (s_committed[0]) append_text(s_committed, REPLY_MAX, "\n\n");
    append_text(s_committed, REPLY_MAX, text);
    if (strcmp(s_delta_msg, msg) == 0) {
        s_delta[0] = '\0';
        s_delta_msg[0] = '\0';
    }
    s_have_final = true;
    set_status_locked("dash is writing...");
    rebuild_reply_locked();
}

static const char *field_str(const cJSON *obj, const char *key)
{
    const char *v = cJSON_GetStringValue(cJSON_GetObjectItem(obj, key));
    return v ? v : "";
}

/* One subscription NDJSON line: {"type":"event","seq":N,"payload":{...}}.
 * Field names mirror muse_chat_link.c's row parser. Caller holds the lock. */
static void parse_event_locked(const char *line)
{
    cJSON *root = cJSON_Parse(line);
    if (!root) return;
    const cJSON *payload = cJSON_GetObjectItem(root, "payload");
    const cJSON *p = cJSON_IsObject(payload) ? payload : root;
    const char *event = field_str(p, "event_name");
    if (!event[0]) event = field_str(p, "event");
    const char *msg = field_str(p, "message_id");
    if (!msg[0]) msg = field_str(p, "id");
    const char *reply_to = field_str(p, "reply_to_message_id");
    if (!reply_to[0]) reply_to = field_str(p, "parent_message_id");
    const char *text = field_str(p, "display_text");
    if (!text[0]) text = field_str(p, "content");
    if (!text[0]) text = field_str(p, "text");
    const cJSON *ready = cJSON_GetObjectItem(p, "display_text_ready");
    bool is_ready = !cJSON_IsBool(ready) || cJSON_IsTrue(ready);

    bool related = msg[0] && related_locked(msg, reply_to);
    if (event[0] && strcmp(event, "delta.text_append") != 0)
        ESP_LOGI(TAG, "event %s msg=%s reply_to=%s note=%s parent=%s %s",
                 event, msg, reply_to, s_note_id, s_parent_id,
                 related ? "accepted" : "DROPPED (id mismatch)");
    if (related) {
        if (strcmp(event, "delta.text_append") == 0) {
            if (strcmp(s_delta_msg, msg) != 0) {
                /* A new streaming message: commit any un-finalized delta of
                 * the previous one rather than losing it. */
                if (s_delta[0] && s_delta_msg[0]) commit_final_locked(s_delta_msg, s_delta);
                s_delta[0] = '\0';
                strlcpy(s_delta_msg, msg, sizeof(s_delta_msg));
            }
            append_text(s_delta, REPLY_MAX, text);
            s_last_event_us = esp_timer_get_time();
            set_status_locked("dash is writing...");
            rebuild_reply_locked();
        } else if (strcmp(event, "delta.message_done") == 0 ||
                   (strcmp(event, "message.assistant") == 0 && is_ready)) {
            /* Final text wins; fall back to the accumulated delta. */
            const char *final = text[0] ? text
                                : (strcmp(s_delta_msg, msg) == 0 ? s_delta : "");
            char *copy = NULL;
            if (final == s_delta && s_delta[0]) {
                copy = psram(strlen(s_delta) + 1);
                if (copy) strcpy(copy, s_delta);
                final = copy ? copy : "";
            }
            commit_final_locked(msg, final);
            free(copy);
            s_last_event_us = esp_timer_get_time();
        }
    }
    cJSON_Delete(root);
}

typedef struct {
    uint32_t gen;
    bool sub;
} frame_ctx_t;
static frame_ctx_t s_sub_ctx, s_post_ctx;

static void on_sub_frame(void *ctx, int status, const uint8_t *data, size_t len, bool end)
{
    frame_ctx_t *fc = (frame_ctx_t *)ctx;
    ensure_lock();
    int64_t cancel_sub = 0, cancel_post = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (fc->gen != s_gen || !s_state.busy) {
        xSemaphoreGive(s_lock);
        return;
    }
    if (status) s_sub_status = status;
    if ((status < 0 && !s_have_final) || s_sub_status >= 400) {
        char msg[80];
        snprintf(msg, sizeof(msg), "dash reply failed (%d) - cached briefing below",
                 status ? status : s_sub_status);
        fail_locked(msg, &cancel_sub, &cancel_post);
        xSemaphoreGive(s_lock);
        cancel_both(0, cancel_post);   /* sub already ended */
        return;
    }
    if (s_sub_status == 200) {
        for (size_t i = 0; i < len; i++) {
            char c = (char)data[i];
            if (c == '\n') {
                if (!s_line_overflow && s_line_len > 0) {
                    s_line[s_line_len] = '\0';
                    parse_event_locked(s_line);
                }
                s_line_len = 0;
                s_line_overflow = false;
            } else if (s_line_len + 1 < SUB_LINE_MAX) {
                s_line[s_line_len++] = c;
            } else {
                s_line_overflow = true;   /* skip to the newline, keep going */
            }
        }
    }
    if ((end || status < 0) && s_state.busy && !s_have_final) {
        fail_locked("dash went quiet - cached briefing below", &cancel_sub, &cancel_post);
        xSemaphoreGive(s_lock);
        cancel_both(0, cancel_post);
        return;
    }
    xSemaphoreGive(s_lock);
}

static void on_post_frame(void *ctx, int status, const uint8_t *data, size_t len, bool end)
{
    frame_ctx_t *fc = (frame_ctx_t *)ctx;
    ensure_lock();
    int64_t cancel_sub = 0, cancel_post = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (fc->gen != s_gen || !s_state.busy) {
        xSemaphoreGive(s_lock);
        return;
    }
    if (status) s_post_status = status;
    if (len && s_ack_len + len < ACK_MAX) {
        memcpy(s_ack + s_ack_len, data, len);
        s_ack_len += len;
        s_ack[s_ack_len] = '\0';
    }
    if (!end && status >= 0) {
        xSemaphoreGive(s_lock);
        return;
    }
    s_post_id = 0;
    if (s_post_status != 200) {
        char msg[80];
        snprintf(msg, sizeof(msg), "dash didn't take it (%d) - cached briefing below",
                 s_post_status);
        fail_locked(msg, &cancel_sub, &cancel_post);
        xSemaphoreGive(s_lock);
        cancel_both(cancel_sub, 0);
        return;
    }
    cJSON *root = cJSON_Parse(s_ack);
    const cJSON *result = root ? cJSON_GetObjectItem(root, "result") : NULL;
    const cJSON *r = cJSON_IsObject(result) ? result : root;
    strlcpy(s_note_id, r ? field_str(r, "message_id") : "", sizeof(s_note_id));
    strlcpy(s_parent_id, r ? field_str(r, "reply_to_message_id") : "", sizeof(s_parent_id));
    cJSON_Delete(root);
    if (!s_note_id[0]) {
        fail_locked("dash didn't take it - cached briefing below", &cancel_sub, &cancel_post);
        xSemaphoreGive(s_lock);
        cancel_both(cancel_sub, 0);
        return;
    }
    s_acked = true;
    ESP_LOGI(TAG, "turn acked note=%s parent=%s, waiting on dash", s_note_id, s_parent_id);
    set_stage_locked("waiting", s_state.news ? "dash is researching fresh news..."
                                             : "dash is thinking...");
    xSemaphoreGive(s_lock);
}

static bool open_req(bool sub, const char *path, int64_t *out_id)
{
    char req_id[40];
    snprintf(req_id, sizeof(req_id), "muse-%08" PRIx32 "-%08" PRIx32, esp_random(), esp_random());
    const char *headers[] = {"x-request-id", req_id, "x-app-id", "hatch-web",
                             "Content-Type", "application/json",
                             "Accept", sub ? "application/x-ndjson" : "application/json", NULL};
    frame_ctx_t *fc = sub ? &s_sub_ctx : &s_post_ctx;
    fc->gen = s_gen;
    fc->sub = sub;
    *out_id = muse_link_req_open("POST", path, headers, false,
                                 sub ? on_sub_frame : on_post_frame, fc);
    return *out_id != 0;
}

static esp_err_t send_turn_retry(const char *prompt, bool news, bool is_retry)
{
    if (!prompt || !prompt[0]) return ESP_ERR_INVALID_ARG;
    ensure_lock();
    if (!muse_link_req_ready()) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_state.news = news;
        set_status_locked("Pair with Muse and connect Wi-Fi first");
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    const char *node = muse_chat_node_id();
    if (!node || !node[0]) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_state.news = news;
        set_status_locked("dash isn't reachable yet - try again");
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_state.busy) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    if (!ensure_buffers()) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }
    s_gen++;
    s_committed[0] = s_delta[0] = s_reply[0] = '\0';
    s_line_len = 0;
    s_line_overflow = false;
    s_ack_len = 0;
    s_ack[0] = '\0';
    s_sub_status = s_post_status = 0;
    s_note_id[0] = s_parent_id[0] = s_delta_msg[0] = '\0';
    s_seen_count = 0;
    s_have_final = false;
    s_acked = false;
    if (!is_retry) s_retried = false;
    s_retry_at_us = 0;
    strlcpy(s_prompt_full, prompt, sizeof(s_prompt_full));
    s_news_turn = news;
    ESP_LOGI(TAG, "turn start node=%s link_ready=%d dma_free=%u dma_largest=%u internal_free=%u%s",
             node, (int)muse_link_req_ready(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             is_retry ? " (retry)" : "");
    s_started_us = s_last_event_us = esp_timer_get_time();
    strlcpy(s_state.prompt, prompt, sizeof(s_state.prompt));
    s_state.busy = true;
    s_state.ok = false;
    s_state.news = news;
    set_stage_locked("subscribe", "Asking dash...");
    xSemaphoreGive(s_lock);

    /* Subscribe BEFORE posting, so no reply event can slip past. */
    int64_t sub_id = 0, post_id = 0;
    bool ok = open_req(true, "/chat/subscribe", &sub_id) &&
              muse_link_req_send(sub_id, "{}", 2, true, 5000);
    if (ok) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_sub_id = sub_id;
        xSemaphoreGive(s_lock);
    }
    if (ok) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        set_stage_locked("post", "Sending to dash...");
        xSemaphoreGive(s_lock);
    }
    cJSON *body = NULL;
    char *json = NULL;
    if (ok) {
        body = cJSON_CreateObject();
        if (body) {
            cJSON_AddStringToObject(body, "node_id", node);
            cJSON_AddStringToObject(body, "message", prompt);
            cJSON_AddStringToObject(body, "output_modality", "text");
            json = cJSON_PrintUnformatted(body);
        }
        ok = json && open_req(false, "/chat/stream", &post_id) &&
             muse_link_req_send(post_id, json, strlen(json), true, 5000);
        if (ok) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_post_id = post_id;
            xSemaphoreGive(s_lock);
        }
    }
    cJSON_Delete(body);
    free(json);
    if (!ok) {
        int64_t cancel_sub = 0, cancel_post = 0;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_state.busy) fail_locked("Couldn't reach dash - cached briefing below",
                                      &cancel_sub, &cancel_post);
        xSemaphoreGive(s_lock);
        cancel_both(sub_id ? sub_id : cancel_sub, post_id ? post_id : cancel_post);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "typed turn sent to dash (%u bytes%s)", (unsigned)strlen(prompt),
             news ? ", fresh news" : "");
    return ESP_OK;
}

esp_err_t picco_muse_send_text(const char *prompt)
{
    return send_turn_retry(prompt, false, false);
}

esp_err_t picco_muse_fresh_news(void)
{
    /* The prompt is the product: a true agent researches NOW, in dash's
     * voice, shaped for a 480x800 e-ink page. Keep it under the reply cap. */
    return send_turn_retry(
        "Fresh news for my Picco e-ink reader, please - research what is "
        "actually new right now, don't just recap old headlines. I will "
        "not type: this is tap-driven. Reply in EXACTLY this plain-text "
        "format, under 4500 characters, no markdown tables/links/images:\n"
        "One intro line in your dash voice with the date/time researched.\n"
        "Then 6-8 articles, ONE PER PAGE on my reader, separated by a "
        "blank line. Each article: a short headline line, then 2-3 "
        "bullet points each starting with '- '. Cover Richmond and "
        "Vancouver BC, Canada, the world, tech, and manga. Name your "
        "source inline (e.g. CBC, Richmond News); say so if "
        "unconfirmed.\n"
        "Then a line that is exactly: OPTIONS:\n"
        "Then 4 numbered tappable choices, each under 60 characters, e.g. "
        "'1. Read more: <top story>', '2. New items', '3. Categories', "
        "'4. More local'. Always include New items and Categories. When I "
        "tap a choice it comes back to you as my next message - answer in "
        "this same bullets + OPTIONS format every time (Categories means: "
        "offer Local / Canada / World / Tech / Manga as the options).",
        true, false);
}

esp_err_t picco_muse_tap_option(const char *choice)
{
    if (!choice || !choice[0]) return ESP_ERR_INVALID_ARG;
    char q[640];
    snprintf(q, sizeof(q),
             "[Tapped on my Picco] %.120s\nAnswer in the same format: "
             "one article per page (headline + 2-3 bullets, blank line "
             "between), then OPTIONS: with 4 numbered tappable choices "
             "(always include New items and Categories). Plain text, "
             "under 4500 characters. If I tapped New items, research "
             "again and give DIFFERENT stories than your last reply - "
             "never repeat the same items.",
             choice);
    return send_turn_retry(q, true, false);
}

void picco_muse_cancel(void)
{
    ensure_lock();
    int64_t cancel_sub = 0, cancel_post = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_retry_at_us = 0;
    if (s_state.busy) finish_locked(s_reply[0] != '\0', "Stopped", &cancel_sub, &cancel_post);
    xSemaphoreGive(s_lock);
    cancel_both(cancel_sub, cancel_post);
}

void picco_muse_tick(void)
{
    if (!s_lock) return;
    /* One safe retry of a never-acked turn, once Link is back. */
    bool fire_retry = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_state.busy && s_retry_at_us && esp_timer_get_time() > s_retry_at_us
        && muse_link_req_ready()) {
        s_retry_at_us = 0;
        fire_retry = true;
    }
    xSemaphoreGive(s_lock);
    if (fire_retry) {
        ESP_LOGI(TAG, "retrying never-acked turn once");
        send_turn_retry(s_prompt_full, s_news_turn, true);
        return;
    }
    int64_t cancel_sub = 0, cancel_post = 0;
    bool done = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_state.busy) {
        int64_t now = esp_timer_get_time();
        uint32_t elapsed = (uint32_t)((now - s_started_us) / 1000000);
        if (elapsed != s_state.elapsed_s) {
            s_state.elapsed_s = elapsed;
            s_state.seq++;   /* the status line's clock */
        }
        if (s_have_final && now - s_last_event_us > SETTLE_US) {
            finish_locked(true, "Fresh from dash", &cancel_sub, &cancel_post);
            done = true;
        } else if (now - s_started_us > TIMEOUT_US ||
                   (s_reply[0] == '\0' &&
                    now - s_started_us > NO_REPLY_TIMEOUT_US)) {
            /* Never a silent minute-plus (Harry): no reply in 45 s
             * falls back to the cached briefing with a clear status;
             * a partial reply gets up to the 2 min hard cap. */
            bool have = s_reply[0] != '\0';
            if (have) {
                finish_locked(true, "dash took long - here's what arrived",
                              &cancel_sub, &cancel_post);
            } else if (s_acked) {
                /* Dash took the turn but no reply event arrived: the
                 * Picco is likely paired to a different dash account/VM
                 * than the one Harry is watching (2026-12-18). Cached
                 * briefing shows below; re-pairing is Harry's fix. */
                finish_locked(false,
                              "dash got it, no reply - paired to another dash? cached below",
                              &cancel_sub, &cancel_post);
            } else {
                fail_locked("dash timed out - cached briefing below",
                            &cancel_sub, &cancel_post);
            }
            done = true;
        }
    }
    xSemaphoreGive(s_lock);
    if (done) cancel_both(cancel_sub, cancel_post);
}

void picco_muse_get_state(picco_muse_state_t *out)
{
    if (!out) return;
    ensure_lock();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_state;
    out->connected = muse_link_req_ready();
    xSemaphoreGive(s_lock);
}

const char *picco_muse_reply(void)
{
    return s_reply ? s_reply : "";
}
