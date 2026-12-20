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
#include "picco_heavy.h"
#include "picco_sync.h"
#include "picco_newsresume.h"
#include "picco_muse_seen.h"
#include "muse_link.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "cJSON.h"
#include "esp_attr.h"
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

#define REPLY_MAX 16384        /* committed finals + live delta, PSRAM:
                                * 11k batch + OPTIONS + interim finals */
#define SUB_LINE_MAX 32768        /* one subscription NDJSON line, PSRAM:
                                * a final event carries the whole reply
                                * JSON-escaped; 16k overflow skipped it */
#define ACK_MAX 2048
#define SETTLE_US 8000000LL   /* quiet after a final: the turn is done */
#define TIMEOUT_US 360000000LL /* partial reply: cap only once events stop */
#define TIMEOUT_QUIET_US 60000000LL /* ...for this long (deltas extend) */
#define TIMEOUT_ABS_US 600000000LL /* absolute cap, partial or not */
#define NO_REPLY_TIMEOUT_US 150000000LL /* silent research/compose can pass
                                * 90 s (Harry: batch fetched, reply in
                                * chat, Picco showed nothing) */
#define BRIEFING_CACHE "/sdcard/.picco_state/dash-briefing.txt"

static picco_muse_state_t s_state;
static SemaphoreHandle_t s_lock;
static StaticSemaphore_t s_lock_buf;
static _Atomic int s_lock_state;   /* 0 unmade, 1 making, 2 ready */
static char *s_committed;     /* PSRAM, finals joined */
static char *s_delta;         /* PSRAM, streaming text of the open message */
static char *s_reply;         /* PSRAM, committed + delta, for the UI */
static char *s_reply_snap;    /* PSRAM, locked snapshot handed to UI */
static char *s_line;          /* PSRAM, subscription line gather */
static size_t s_line_len;
static bool s_line_overflow;
static EXT_RAM_BSS_ATTR char s_ack[ACK_MAX];
static size_t s_ack_len;
static bool s_ack_overflow;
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
static picco_muse_seen_t s_seen;   /* final ids already committed (ring) */
static bool s_have_final;
static bool s_truncated;   /* reply hit REPLY_MAX: never complete/cache */
static int64_t s_started_us, s_last_event_us;
/* Diagnosis + one safe retry (Harry 2026-12-18: turn landed in his OTHER
 * dash account, reply never came back). Routing is by the paired VM
 * session, not node_id: subscribe {} and post ride the same Link session
 * to the VM the device key is bound to. So log identity/stage/ids, name
 * the stage in status, and retry ONCE only when the turn was never acked
 * (acked + no reply = wrong-account pairing or dropped reply; reposting
 * would duplicate the turn in that other account). */
static char s_stage[24] = "idle";
static bool s_acked, s_retried, s_timeout_retried;
static int64_t s_retry_at_us;
static EXT_RAM_BSS_ATTR char s_prompt_full[4096];
static char s_prefs[512];   /* thumbs up/down topics, UI-owned text */

static void ensure_lock(void);

void picco_muse_set_prefs(const char *prefs)
{
    ensure_lock();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (prefs) {
        /* Whole UTF-8: a byte cut sent a split topic to dash. */
        size_t n = picco_news_utf8_fit(prefs, sizeof(s_prefs) - 1);
        memcpy(s_prefs, prefs, n);
        s_prefs[n] = '\0';
    } else s_prefs[0] = '\0';
    xSemaphoreGive(s_lock);
}

static void append_prefs(char *prompt, size_t cap)
{
    ensure_lock();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_prefs[0]) {
        size_t used = strlen(prompt);
        const char *hdr =
            "\nHarry's topic preferences (thumbs up/down): ";
        size_t room = cap > used + 1 ? cap - used - 1 : 0;
        if (room <= strlen(hdr)) { xSemaphoreGive(s_lock); return; }
        /* Fit prefs to the room actually left: snprintf's byte cut
         * could split a UTF-8 topic at the prompt cap. */
        size_t fit = room - strlen(hdr);
        if (fit > 400) fit = 400;
        snprintf(prompt + used, cap - used, "%s%.*s", hdr,
                 (int)picco_news_utf8_fit(s_prefs, fit), s_prefs);
    }
    xSemaphoreGive(s_lock);
}
/* Whole-UTF-8 prompt copy: strlcpy's byte cut left a split
 * sequence in the saved prompt, and Retry re-sent the tofu. */
static void copy_prompt_full(const char *prompt)
{
    size_t n = picco_news_utf8_fit(prompt, sizeof(s_prompt_full) - 1);
    memcpy(s_prompt_full, prompt, n);
    s_prompt_full[n] = '\0';
}

static bool s_news_turn;
static bool s_briefing_turn;   /* Fresh news only: themed batches must
                                * not overwrite the briefing cache or
                                * pollute the seen-headlines list */
static bool s_heavy_held;          /* we own PICCO_HEAVY_DASH */
static bool s_sync_paused_by_us;   /* sync parked for this turn */
static bool s_queued;              /* turn waiting for heavy slot/link */
static uint32_t s_turn;            /* ownership token, see picco_muse_state_t */
/* Return-path counters (Harry re-paired 2026-12-18: turn landed in
 * this chat, dash replied, Picco showed nothing). Logged at finish
 * so the next log names the exact drop point. */
static int s_ev_seen, s_ev_accepted, s_ev_dropped;
/* Seq spaces differ: live events (delta.*, agent.status) carry the
 * stream seq; message.* rows carry the row seq. One shared dedupe
 * dropped the assistant final as a "duplicate" after deltas. */
static int64_t s_last_seq_live;
static int64_t s_last_seq_row;
static bool s_sub_ended;
static int s_sub_resubscribes;
static int64_t s_sub_retry_at_us;

/* First callers race (UI send/cancel/get_state vs Link frame
 * callbacks): a plain if(!s_lock) create made two mutexes, one leaked,
 * tasks then took different mutexes. Static storage also means the
 * handle can never be NULL from OOM. */
static void ensure_lock(void)
{
    int expected = 0;
    if (__atomic_compare_exchange_n(&s_lock_state, &expected, 1, false,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        s_lock = xSemaphoreCreateMutexStatic(&s_lock_buf);
        __atomic_store_n(&s_lock_state, 2, __ATOMIC_RELEASE);
        return;
    }
    while (__atomic_load_n(&s_lock_state, __ATOMIC_ACQUIRE) != 2)
        vTaskDelay(1);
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
    if (!s_reply_snap) s_reply_snap = psram(REPLY_MAX);
    if (!s_line) s_line = psram(SUB_LINE_MAX);
    return s_committed && s_delta && s_reply && s_reply_snap && s_line; /* snap memcpy'd unchecked */
}

/* Give up the heavy slot. Caller holds s_lock. If sync parked for
 * this turn, hand ownership back to sync BEFORE unparking it, so it
 * can never wake while dash (or nobody) still owns the slot. Every
 * exit path that claimed the slot must come through here. */
static void release_heavy_locked(void)
{
    if (!s_heavy_held) return;
    s_heavy_held = false;
    if (s_sync_paused_by_us) {
        s_sync_paused_by_us = false;
        /* Only hand back to a sync that is still there: transferring
         * to a finished sync leaks the slot forever. (Sync's finish
         * also waits for this hand-back, so running is the norm.) */
        picco_sync_status_t sy;
        picco_sync_get_status(&sy);
        if (!sy.running ||
            !picco_heavy_transfer(PICCO_HEAVY_DASH, PICCO_HEAVY_SYNC))
            picco_heavy_release(PICCO_HEAVY_DASH);
        picco_sync_pause_for_dash(false);
        ESP_LOGI(TAG, "dash heavy slot handed back: sync resumed");
    } else {
        picco_heavy_release(PICCO_HEAVY_DASH);
    }
}

/* Append whole UTF-8 characters; never split a sequence at the cap. */
static void append_text(char *out, size_t cap, const char *text)
{
    size_t used = strlen(out), n = strlen(text);
    if (used + 1 >= cap) { if (n) s_truncated = true; return; }
    if (n >= cap - used) {
        s_truncated = true;   /* silent tail loss cached as complete */
        /* Whole characters only: walking back over continuations
         * alone kept the lead byte of a split sequence (tofu). */
        n = picco_news_utf8_fit(text, cap - used - 1);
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

/* What is actually below the status line depends on the turn:
 * "cached briefing below" on a story/typed turn was just wrong. */
static const char *below_locked(void)
{
    if (s_state.news && s_briefing_turn) return "cached briefing below";
    if (s_state.news) return "articles below";
    return "tap Retry";
}

static void save_reply_locked(bool complete)
{
    if (!picco_sd_mounted() || !picco_muse_has_content(s_reply)) return;
    mkdir("/sdcard/muse", 0775);
    time_t now = time(NULL);
    struct tm t = {0};
    localtime_r(&now, &t);
    char path[128];
    bool dated = t.tm_year + 1900 >= 2025 && t.tm_year + 1900 <= 2099;
    if (dated)
        snprintf(path, sizeof(path),
                 "/sdcard/muse/%04d%02d%02d_%02d%02d%02d.txt",
                 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour,
                 t.tm_min, t.tm_sec);
    else   /* pre-NTP: no 1970-dated archive files */
        strlcpy(path, "/sdcard/muse/undated.txt", sizeof(path));
    /* Two finishes in one second (cancel + retry) must not truncate
     * the first saved reply. */
    struct stat st;
    for (int seq = 2; seq < 100 && stat(path, &st) == 0; seq++)
        if (dated)
            snprintf(path, sizeof(path),
                     "/sdcard/muse/%04d%02d%02d_%02d%02d%02d_%d.txt",
                     t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour,
                     t.tm_min, t.tm_sec, seq);
        else
            snprintf(path, sizeof(path), "/sdcard/muse/undated_%d.txt", seq);
    FILE *f = fopen(path, "wb");
    if (f) {
        if (fprintf(f, "Prompt: %s\n----------------------------------------\n\n%s\n",
                    s_state.prompt, s_reply) < 0)
            ESP_LOGW(TAG, "saved reply write failed: %s", path);
        if (fclose(f) != 0)
            ESP_LOGW(TAG, "saved reply close failed: %s", path);
    }
    if (s_state.news && s_briefing_turn) {
        /* Seen headlines: never repeat an article (Harry). Headline =
         * a non-bullet line after a blank line (or at the top). */
        mkdir("/sdcard/.picco_state", 0775);   /* before seen file */
        {
            /* Existing tail, for dedupe against the file itself:
             * a cancel/partial save records seen headlines, then
             * the retry of the same batch appended them all again,
             * burning the ~25-headline exclusion tail on repeats. */
            static EXT_RAM_BSS_ATTR char seen_tail[8192];
            seen_tail[0] = '\0';
            bool seen_torn_line = false;
            FILE *rf = fopen("/sdcard/.picco_state/seen-headlines.txt", "rb");
            if (rf) {
                if (fseek(rf, 0, SEEK_END) == 0) {
                    long sz = ftell(rf);
                    long want = sz > (long)sizeof(seen_tail) - 1
                                    ? (long)sizeof(seen_tail) - 1 : sz;
                    if (sz > 0 && want > 0 &&
                        fseek(rf, sz - want, SEEK_SET) == 0) {
                        size_t rd = fread(seen_tail, 1, (size_t)want, rf);
                        seen_tail[rd] = '\0';
                        seen_torn_line = rd > 0 && seen_tail[rd - 1] != '\n';
                        if (sz > want) {
                            /* Drop the partial first line: it could
                             * false-match a shorter headline. */
                            char *nl = strchr(seen_tail, '\n');
                            if (nl) memmove(seen_tail, nl + 1,
                                            strlen(nl + 1) + 1);
                            else seen_tail[0] = '\0';
                        }
                    }
                }
                fclose(rf);
            }
            FILE *sf = fopen("/sdcard/.picco_state/seen-headlines.txt", "ab");
            if (sf) {
                /* A torn last line (crash mid-append) would glue the
                 * next headline onto it, losing both exclusions. */
                if (seen_torn_line) fputc('\n', sf);
                /* Dedupe within the batch too. */
                static EXT_RAM_BSS_ATTR char batch[40][96];
                int batch_n = 0;
                const char *p = s_reply;
                bool line_start = true, prev_blank = true;
                while (*p) {
                    const char *eol = strchr(p, '\n');
                    size_t len = eol ? (size_t)(eol - p) : strlen(p);
                    char head[96];
                    if (line_start && prev_blank &&
                        picco_news_seen_headline(p, len, head,
                                                 sizeof(head))) {
                        bool dup = picco_news_seen_contains(seen_tail,
                                                            head);
                        for (int i = 0; i < batch_n && !dup; i++)
                            dup = strcasecmp(batch[i], head) == 0;
                        if (!dup) {
                            if (batch_n < 40)
                                strlcpy(batch[batch_n++], head,
                                        sizeof(batch[0]));
                            fputs(head, sf);
                            fputc('\n', sf);
                        }
                    }
                    /* CRLF blank line is "\r", not empty: without
                     * this every CRLF headline was missed. */
                    prev_blank = (len == 0 || (len == 1 && p[0] == '\r'));
                    line_start = true;
                    if (!eol) break;
                    p = eol + 1;
                }
                if (fclose(sf) != 0)
                    ESP_LOGW(TAG, "seen-headlines close failed");
            }
        }
        /* The briefing cache: what Today/Dash show when live is
         * unreachable. Only a settled, complete batch may replace
         * it: Stop/timeout partials (2 articles in) used to wipe
         * the good cached briefing. Seen headlines above still
         * record partials — Harry saw those articles. */
        if (!complete) return;
        char tmp[160], bak[160];
        snprintf(tmp, sizeof(tmp), "%s.part", BRIEFING_CACHE);
        snprintf(bak, sizeof(bak), "%s.bak", BRIEFING_CACHE);
        f = fopen(tmp, "wb");
        if (f) {
            bool ok = dated
                ? fprintf(f, "dash briefing - %04d-%02d-%02d %02d:%02d\n\n%s\n",
                          t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                          t.tm_hour, t.tm_min, s_reply) >= 0
                : fprintf(f, "dash briefing\n\n%s\n", s_reply) >= 0;
            if (fclose(f) != 0) ok = false;
            if (!ok) {
                remove(tmp);   /* truncated cache never replaces good */
            } else {
                /* .bak swap: FAT rename won't overwrite, and
                 * remove-first lost the only cache on failure. */
                remove(bak);
                bool parked = rename(BRIEFING_CACHE, bak) == 0;
                if (rename(tmp, BRIEFING_CACHE) == 0) {
                    if (parked) remove(bak);
                } else {
                    if (parked) rename(bak, BRIEFING_CACHE);
                    remove(tmp);
                }
            }
        }
    }
}

/* End the turn. Caller holds the lock; requests are cancelled outside it
 * (cancel may wait on Link's session task, which calls our callbacks). */
static void finish_locked(bool ok, bool complete, const char *status,
                          int64_t *cancel_sub, int64_t *cancel_post)
{
    *cancel_sub = s_sub_id;
    *cancel_post = s_post_id;
    s_sub_id = s_post_id = 0;
    ESP_LOGI(TAG, "turn end ok=%d events=%d accepted=%d dropped=%d resub=%d reply=%uB",
             (int)ok, s_ev_seen, s_ev_accepted, s_ev_dropped,
             s_sub_resubscribes, (unsigned)(s_reply ? strlen(s_reply) : 0));
    s_gen++;
    release_heavy_locked();
    s_state.busy = false;
    s_queued = false;
    s_state.ok = ok;
    s_state.failed = !ok && !s_retry_at_us;   /* not while auto-retry waits */
    if (ok) save_reply_locked(complete);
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
        finish_locked(false, false, msg, cancel_sub, cancel_post);
        return;
    }
    finish_locked(false, false, status, cancel_sub, cancel_post);
}

/* Stored ids are 80-byte slots; a longer wire id stored by plain
 * truncation never compared equal to its full form, so its final
 * was dropped as id-mismatch. Store/compare the hashed slot form
 * (picco_muse_seen_slot) everywhere an id is kept. */
static void store_id(char dst[80], const char *id)
{
    if (!id || !id[0]) { dst[0] = '\0'; return; }
    picco_muse_seen_slot(id, dst);
}
static bool id_eq(const char *a, const char *b)
{
    if (!a || !b || !a[0] || !b[0]) return false;
    char sa[80], sb[80];
    picco_muse_seen_slot(a, sa);
    picco_muse_seen_slot(b, sb);
    return strcmp(sa, sb) == 0;
}

static bool related_locked(const char *msg, const char *reply_to)
{
    if (msg[0] && s_note_id[0] && id_eq(msg, s_note_id)) return false;
    if (!s_note_id[0]) return true;   /* ack not in yet: provisional */
    if (!reply_to[0]) return true;    /* unparented live replies follow the turn */
    if (id_eq(reply_to, s_note_id) || id_eq(reply_to, s_parent_id))
        return true;
    /* The streaming message we already accepted owns its done/final. */
    if (msg[0] && s_delta_msg[0] && id_eq(msg, s_delta_msg)) return true;
    return false;
}

/* Parent/thread fallback: the assistant row's reply_to may name a
 * thread/parent id the ack never gave us. While a turn is active and
 * acked, an assistant/delta event is dash answering this turn (the
 * subscription is this paired session's own stream) — accept it and
 * log the mismatch instead of silently dropping the reply. */
static bool fallback_locked(const char *event, const char *msg)
{
    /* No !s_have_final gate: an interim final (tool-call turn) used to
     * disable the fallback, then the real batch final/deltas with a
     * thread id the ack never named were dropped as id-mismatch. */
    if (!s_state.busy || !s_acked || !msg[0]) return false;
    if (id_eq(msg, s_note_id)) return false;   /* our own echo */
    return strcmp(event, "delta.text_append") == 0 ||
           strcmp(event, "delta.message_start") == 0 ||
           strcmp(event, "delta.message_done") == 0 ||
           strcmp(event, "message.assistant") == 0;
}

static bool seen_locked(const char *msg)
{
    return picco_muse_seen_contains(&s_seen, msg);
}

static void commit_final_locked(const char *msg, const char *text)
{
    /* Blank final: not a reply, and not recorded seen — the same
     * message's real final must still land after it. */
    if (!picco_muse_has_content(text)) return;
    if (msg[0]) {
        if (seen_locked(msg)) return;
        picco_muse_seen_add(&s_seen, msg);
    } else {
        /* Id-less final: dedupe repeats by text hash, else a
         * re-delivered final appended the whole batch twice. */
        char synth[24];
        snprintf(synth, sizeof(synth), "txt:%08x",
                 (unsigned)picco_news_hash(text));
        if (seen_locked(synth)) return;
        picco_muse_seen_add(&s_seen, synth);
    }
    if (s_committed[0]) append_text(s_committed, REPLY_MAX, "\n\n");
    append_text(s_committed, REPLY_MAX, text);
    if (id_eq(s_delta_msg, msg)) {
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

/* An id field as text: string, or an integer number (a numeric
 * message_id read as "" dropped the whole final as id-less).
 * Writes into buf only for numbers; returns "" when absent/junk. */
static const char *field_id(const cJSON *obj, const char *key,
                            char *buf, size_t cap)
{
    const cJSON *v = cJSON_GetObjectItem(obj, key);
    const char *str = cJSON_GetStringValue(v);
    if (str) return str;
    if (cJSON_IsNumber(v) && v->valuedouble > 0 &&
        v->valuedouble < 9.0e15 &&
        v->valuedouble == (double)(int64_t)v->valuedouble) {
        snprintf(buf, cap, "%lld", (long long)(int64_t)v->valuedouble);
        return buf;
    }
    return "";
}

static const char *field2_id(const cJSON *a, const cJSON *b,
                             const char *key, char *buf, size_t cap)
{
    const char *v = field_id(a, key, buf, cap);
    return v[0] ? v : field_id(b, key, buf, cap);
}

/* One subscription NDJSON line. Wire shape (muse_chat_link.c /
 * apps harness): {"event":"delta.text_append","payload":{...},
 * "seq":N,"type":"event"} — the event name is at the ROOT, fields
 * inside payload. The old parser looked for the event inside the
 * payload only, so every real reply event parsed as event="" and
 * was silently dropped (Harry 2026-12-18, after re-pairing).
 * Caller holds the lock. */
static const char *field2(const cJSON *a, const cJSON *b, const char *key)
{
    const char *v = field_str(a, key);
    return v[0] ? v : field_str(b, key);
}

static void parse_event_locked(const char *line)
{
    cJSON *root = cJSON_Parse(line);
    if (!root) {
        s_ev_dropped++;
        ESP_LOGW(TAG, "event DROPPED (bad JSON, %uB): %.120s",
                 (unsigned)strlen(line), line);
        return;
    }
    const cJSON *payload = cJSON_GetObjectItem(root, "payload");
    const cJSON *p = cJSON_IsObject(payload) ? payload : root;
    const char *event = field2(root, p, "event");
    if (!event[0]) event = field2(root, p, "event_name");
    char msg_buf[32], reply_buf[32];
    const char *msg = field2_id(p, root, "message_id",
                                msg_buf, sizeof(msg_buf));
    if (!msg[0]) msg = field2_id(p, root, "id", msg_buf, sizeof(msg_buf));
    const char *reply_to = field2_id(p, root, "reply_to_message_id",
                                     reply_buf, sizeof(reply_buf));
    if (!reply_to[0])
        reply_to = field2_id(p, root, "parent_message_id",
                             reply_buf, sizeof(reply_buf));
    if (!reply_to[0])
        reply_to = field2_id(p, root, "thread_id",
                             reply_buf, sizeof(reply_buf));
    const char *text = field2(p, root, "display_text");
    if (!text[0]) text = field2(p, root, "content");
    if (!text[0]) text = field2(p, root, "text");
    const cJSON *ready = cJSON_GetObjectItem(p, "display_text_ready");
    if (!cJSON_IsBool(ready)) ready = cJSON_GetObjectItem(root, "display_text_ready");
    bool is_ready = !cJSON_IsBool(ready) || cJSON_IsTrue(ready);
    const cJSON *seqj = cJSON_GetObjectItem(root, "seq");
    double seqd = cJSON_IsNumber(seqj) ? seqj->valuedouble : 0;
    /* A huge/NaN seq cast to int64 is UB; junk seq = no dedupe. */
    int64_t seq = (seqd > 0 && seqd < 9.0e18) ? (int64_t)seqd : 0;

    s_ev_seen++;
    bool row_space = strncmp(event, "message.", 8) == 0;
    int64_t *last_seq = row_space ? &s_last_seq_row : &s_last_seq_live;
    /* The assistant final is never seq-deduped: losing it loses the
     * whole reply; a repeat final is harmless (same text wins). */
    bool is_final = strcmp(event, "message.assistant") == 0;
    if (!is_final && seq > 0 && seq <= *last_seq) {
        s_ev_dropped++;
        ESP_LOGI(TAG, "event %s DROPPED (duplicate %s seq %lld <= %lld)",
                 event, row_space ? "row" : "live",
                 (long long)seq, (long long)*last_seq);
        cJSON_Delete(root);
        return;
    }
    if (seq > 0 && seq > *last_seq) *last_seq = seq;

    if (strcmp(event, "agent.status") == 0) {
        /* A status naming a different turn (other chat/device on
         * the session) must not keep this turn alive to the cap. */
        if ((msg[0] || reply_to[0]) && s_note_id[0] &&
            !related_locked(msg, reply_to) &&
            !id_eq(msg, s_note_id)) {
            s_ev_dropped++;
            cJSON_Delete(root);
            return;
        }
        /* Dash is alive and working: keep the turn open, say so. */
        s_ev_accepted++;
        s_last_event_us = esp_timer_get_time();
        const char *act = field2(p, root, "activity_code");
        ESP_LOGI(TAG, "event agent.status activity=%s (dash working)", act);
        set_status_locked(s_state.news ? "dash is researching fresh news..."
                                       : "dash is working...");
        cJSON_Delete(root);
        return;
    }
    if (strcmp(event, "message.user") == 0) {
        /* Our own turn echoing back: proof the post landed. */
        s_ev_accepted++;
        if (msg[0] && (id_eq(msg, s_note_id) ||
                       id_eq(msg, s_parent_id)))
            s_acked = true;
        ESP_LOGI(TAG, "event message.user msg=%s (turn echo, acked=%d)",
                 msg, (int)s_acked);
        /* Only our echo resets the no-reply clock. */
        if (s_acked && msg[0] &&
            (id_eq(msg, s_note_id) ||
             id_eq(msg, s_parent_id)))
            s_last_event_us = esp_timer_get_time();
        cJSON_Delete(root);
        return;
    }

    /* Id-less events still count when reply_to names our turn. */
    bool related = (msg[0] || reply_to[0]) &&
                   related_locked(msg, reply_to);
    bool fallback = !related && fallback_locked(event, msg);
    if (strcmp(event, "delta.text_append") != 0 || fallback)
        ESP_LOGI(TAG, "event %s msg=%s reply_to=%s note=%s parent=%s %s",
                 event[0] ? event : "(none)", msg, reply_to,
                 s_note_id, s_parent_id,
                 related ? "accepted" : fallback ? "accepted (parent/thread fallback)"
                                                  : "DROPPED (id mismatch)");
    if (!related && !fallback) {
        s_ev_dropped++;
        cJSON_Delete(root);
        return;
    }
    s_ev_accepted++;
    s_last_event_us = esp_timer_get_time();
    if ((strcmp(event, "delta.message_start") == 0 ||
         strcmp(event, "delta.text_append") == 0) && seen_locked(msg)) {
        /* Repeat stream of a final already committed: appending it
         * again showed the same text twice (committed + delta). */
        ESP_LOGI(TAG, "event %s msg=%s DROPPED (final already committed)",
                 event, msg);
    } else if (strcmp(event, "delta.message_start") == 0) {
        if (!id_eq(s_delta_msg, msg)) {
            if (s_delta[0] && s_delta_msg[0])
                commit_final_locked(s_delta_msg, s_delta);
            s_delta[0] = '\0';
            store_id(s_delta_msg, msg);
        }
        set_status_locked("dash is writing...");
    } else if (strcmp(event, "delta.text_append") == 0) {
        if (!id_eq(s_delta_msg, msg)) {
            /* A new streaming message: commit any un-finalized delta
             * of the previous one rather than losing it. */
            if (s_delta[0] && s_delta_msg[0])
                commit_final_locked(s_delta_msg, s_delta);
            s_delta[0] = '\0';
            store_id(s_delta_msg, msg);
        }
        append_text(s_delta, REPLY_MAX, text);
        /* Partial deltas render live: seq bump redraws the page. */
        set_status_locked("dash is writing...");
        rebuild_reply_locked();
    } else if (strcmp(event, "delta.message_done") == 0 ||
               strcmp(event, "message.assistant") == 0) {
        if (!is_ready && strcmp(event, "message.assistant") == 0) {
            /* Persisted row before its text is ready: keep streaming,
             * remember the message so its final is related. */
            if (!s_delta_msg[0]) store_id(s_delta_msg, msg);
            ESP_LOGI(TAG, "event message.assistant msg=%s not ready yet", msg);
            set_status_locked("dash is writing...");
            cJSON_Delete(root);
            return;
        }
        /* Final text wins; fall back to the accumulated delta. */
        const char *final = picco_muse_has_content(text) ? text
                            : (id_eq(s_delta_msg, msg) ? s_delta : "");
        char *copy = NULL;
        if (final == s_delta && s_delta[0]) {
            copy = psram(strlen(s_delta) + 1);
            if (copy) strcpy(copy, s_delta);
            final = copy ? copy : "";
        }
        if (picco_muse_has_content(final)) commit_final_locked(msg, final);
        else ESP_LOGW(TAG, "event %s msg=%s DROPPED (empty final, no delta)",
                      event, msg);
        free(copy);
    } else {
        s_ev_dropped++;
        ESP_LOGI(TAG, "event %s DROPPED (unhandled type)", event);
    }
    cJSON_Delete(root);
}

/* A transport error after reply text arrived must not discard it:
 * finish with what we have (saved, shown) instead of failed+Retry
 * reposting a turn dash already answered. Caller holds lock.
 * Returns true when the turn was finished here. */
static bool salvage_reply_locked(const char *what, int64_t *cancel_sub,
                                 int64_t *cancel_post)
{
    if (!picco_muse_has_content(s_reply)) return false;
    char msg[80];
    snprintf(msg, sizeof(msg), "%s - here's what arrived", what);
    finish_locked(true, s_have_final && !s_truncated, msg, cancel_sub, cancel_post);
    return true;
}

/* Frame token passed BY VALUE in the ctx pointer: the old shared
 * static ctx was mutated in place by open_req, so a queued frame
 * from the previous turn (cancel is async) arrived carrying the new
 * generation and was parsed into the new turn. Token = gen<<8 |
 * per-open epoch; only the current token per slot is accepted. */
static uint32_t s_sub_token, s_post_token, s_frame_epoch;

static void on_sub_frame(void *ctx, int status, const uint8_t *data, size_t len, bool end)
{
    uint32_t token = (uint32_t)(uintptr_t)ctx;
    ensure_lock();
    int64_t cancel_sub = 0, cancel_post = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (token != s_sub_token || !s_state.busy) {
        xSemaphoreGive(s_lock);
        return;
    }
    if (status) s_sub_status = status;
    if (s_sub_status >= 400) {
        char msg[80];
        snprintf(msg, sizeof(msg), "dash reply failed (%d) - %s",
                 s_sub_status, below_locked());
        ESP_LOGW(TAG, "subscribe HTTP %d - failing turn", s_sub_status);
        if (!salvage_reply_locked("dash reply cut off",
                                  &cancel_sub, &cancel_post))
            fail_locked(msg, &cancel_sub, &cancel_post);
        xSemaphoreGive(s_lock);
        cancel_both(0, cancel_post);   /* sub already ended */
        return;
    }
    /* Parse on 200 AND on status 0 (body chunk before/without the
     * head status latched): gating on ==200 dropped reply chunks. */
    if (s_sub_status == 0 || s_sub_status == 200) {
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
                if (!s_line_overflow)
                    ESP_LOGW(TAG, "event line overflow (>%dB) - skipping line",
                             SUB_LINE_MAX);
                s_line_overflow = true;   /* skip to the newline, keep going */
                s_truncated = true;       /* a final may be in that line */
            }
        }
    }
    if ((end || status < 0) && s_line_len > 0 && !s_line_overflow &&
        (s_sub_status == 0 || s_sub_status == 200)) {
        /* Final frame without its trailing newline (stream cut right
         * after the JSON): parse it instead of discarding the reply. */
        s_line[s_line_len] = '\0';
        parse_event_locked(s_line);
        s_line_len = 0;
    }
    if ((end || status < 0) && s_state.busy && !s_have_final) {
        /* The subscription stream ended mid-turn (Link recycle, DMA
         * teardown...). Don't fail the turn: tick re-subscribes (up
         * to twice) so dash's reply still has a way back. */
        s_sub_id = 0;
        s_sub_ended = true;
        s_sub_retry_at_us = esp_timer_get_time() + 1000000LL;
        ESP_LOGW(TAG, "subscribe ended mid-turn (status=%d end=%d) - will re-subscribe",
                 status, (int)end);
        set_status_locked("Reconnecting to dash...");
    }
    xSemaphoreGive(s_lock);
}

static void on_post_frame(void *ctx, int status, const uint8_t *data, size_t len, bool end)
{
    uint32_t token = (uint32_t)(uintptr_t)ctx;
    ensure_lock();
    int64_t cancel_sub = 0, cancel_post = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (token != s_post_token || !s_state.busy) {
        xSemaphoreGive(s_lock);
        return;
    }
    if (status > 0) s_post_status = status;   /* terminal -1 must not overwrite a latched 200 */
    if (len) {
        /* Copy the part that fits: dropping a straddling chunk whole
         * lost message_id and fell back to parent matching. Overflow
         * is remembered: a truncated ack parsed as whole could yield
         * a wrong id from a torn JSON string. */
        size_t room = ACK_MAX - 1 - s_ack_len;
        size_t take = len < room ? len : room;
        if (take < len) s_ack_overflow = true;
        memcpy(s_ack + s_ack_len, data, take);
        s_ack_len += take;
        s_ack[s_ack_len] = '\0';
    }
    if (!end && status >= 0) {
        xSemaphoreGive(s_lock);
        return;
    }
    s_post_id = 0;
    if (s_post_status != 200) {
        char msg[80];
        snprintf(msg, sizeof(msg), "dash didn't take it (%d) - %s",
                 s_post_status, below_locked());
        /* Reply can beat the post error back over the subscription. */
        if (!salvage_reply_locked("dash reply arrived",
                                  &cancel_sub, &cancel_post))
            fail_locked(msg, &cancel_sub, &cancel_post);
        xSemaphoreGive(s_lock);
        cancel_both(cancel_sub, 0);
        return;
    }
    ESP_LOGI(TAG, "chat/stream ack (%uB): %.300s",
             (unsigned)s_ack_len, s_ack);
    if (s_ack_overflow)
        ESP_LOGW(TAG, "ack truncated at %dB - id may be missing", ACK_MAX);
    cJSON *root = s_ack_overflow ? NULL : cJSON_Parse(s_ack);
    const cJSON *result = root ? cJSON_GetObjectItem(root, "result") : NULL;
    const cJSON *r = cJSON_IsObject(result) ? result : root;
    char id_buf[32];
    store_id(s_note_id, r ? field_id(r, "message_id", id_buf, sizeof(id_buf)) : "");
    if (!s_note_id[0] && r)
        store_id(s_note_id, field_id(r, "id", id_buf, sizeof(id_buf)));
    store_id(s_parent_id, r ? field_id(r, "reply_to_message_id", id_buf, sizeof(id_buf)) : "");
    if (!s_parent_id[0] && r)
        store_id(s_parent_id, field_id(r, "parent_message_id", id_buf, sizeof(id_buf)));
    if (!s_parent_id[0] && r)
        store_id(s_parent_id, field_id(r, "thread_id", id_buf, sizeof(id_buf)));
    if (!s_parent_id[0] && r)
        store_id(s_parent_id, field_id(r, "chat_id", id_buf, sizeof(id_buf)));
    cJSON_Delete(root);
    if (!s_note_id[0]) {
        /* HTTP 200 but no id we recognise: the turn landed (Harry saw
         * it in chat) — keep waiting and let the parent/thread
         * fallback accept dash's reply instead of failing here. */
        ESP_LOGW(TAG, "ack without message id - waiting with fallback matching");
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
    uint32_t token = (s_gen << 8) | (++s_frame_epoch & 0xff);
    if (!token) token = 1;
    if (sub) s_sub_token = token; else s_post_token = token;
    *out_id = muse_link_req_open("POST", path, headers, false,
                                 sub ? on_sub_frame : on_post_frame,
                                 (void *)(uintptr_t)token);
    return *out_id != 0;
}

static esp_err_t send_turn_retry(const char *prompt, bool news,
                                 bool briefing, bool is_retry)
{
    if (!prompt || !prompt[0]) return ESP_ERR_INVALID_ARG;
    ensure_lock();
    /* A second send while a turn is running must not touch anything:
     * not the prompt, not the queued state, and above all not the
     * heavy slot the running turn owns (releasing it mid-turn let
     * sync/cards TLS overlap dash again). Queued turns may still be
     * replaced / fired by tick, so only reject a running turn. */
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_state.busy && !s_queued) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreGive(s_lock);
    /* Heavy slot: sync/cards/briefing TLS must never overlap a dash
     * turn (f601ee1 DMA starvation). Sync parks for us; cards and
     * briefing are bounded, so queue until they finish. */
    if (!s_heavy_held) {
        picco_heavy_t owner = picco_heavy_owner();
        bool take = false;
        if (owner == PICCO_HEAVY_NONE) take = picco_heavy_claim(PICCO_HEAVY_DASH);
        else if (owner == PICCO_HEAVY_SYNC && picco_sync_paused_for_dash()) {
            take = picco_heavy_transfer(PICCO_HEAVY_SYNC, PICCO_HEAVY_DASH);
            if (take) s_sync_paused_by_us = true;
        }
        if (!take) {
            ensure_buffers();
            xSemaphoreTake(s_lock, portMAX_DELAY);
            if (s_state.busy && !s_queued) {   /* a turn is already running */
                xSemaphoreGive(s_lock);
                return ESP_ERR_INVALID_STATE;
            }
            if (owner == PICCO_HEAVY_SYNC) picco_sync_pause_for_dash(true);
            if (prompt != s_prompt_full)
                copy_prompt_full(prompt);
            s_news_turn = news; s_state.news = news;
            s_briefing_turn = briefing;
            if (!is_retry) { s_retried = false; s_timeout_retried = false; s_turn++; }
            s_retry_at_us = esp_timer_get_time() + 1000000LL;
            s_queued = true;
            s_state.busy = true;
            s_state.elapsed_s = 0;   /* not the last turn's clock */
            if (!news && s_reply) s_reply[0] = '\0';
            s_started_us = esp_timer_get_time();
            set_status_locked(owner == PICCO_HEAVY_SYNC
                                  ? "Queued - pausing sync for dash..."
                                  : "Queued - waiting for downloads...");
            xSemaphoreGive(s_lock);
            return ESP_OK;
        }
        s_heavy_held = true;
    }
    if (!muse_link_req_ready() && !is_retry) {
        /* Queue until link ready (tunnel down during sync/DMA):
         * tick retries with backoff instead of failing the tap. */
        ensure_buffers();
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (prompt != s_prompt_full)
            copy_prompt_full(prompt);
        s_news_turn = news; s_state.news = news; s_retried = false; s_turn++;
        s_briefing_turn = briefing;
        s_timeout_retried = false; s_state.failed = false;
        s_queued = true;
        s_state.busy = true;
        s_state.elapsed_s = 0;
        if (!news && s_reply) s_reply[0] = '\0';
        s_started_us = esp_timer_get_time();
        s_retry_at_us = esp_timer_get_time() + 5000000LL;
        set_status_locked("Queued - waiting for dash link...");
        /* Don't squat on the heavy slot (or a parked sync) while the
         * link is down: tick re-claims when it fires. */
        release_heavy_locked();
        xSemaphoreGive(s_lock);
        return ESP_OK;
    }
    if (!muse_link_req_ready()) {
        /* Retry fired but the link dropped again: re-queue with
         * backoff and hand the slot back (sync unparks only after
         * the transfer inside release_heavy_locked). Returning
         * bare here leaked the slot with sync parked. */
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_retry_at_us = esp_timer_get_time() + 5000000LL;
        if (s_state.busy) s_queued = true;
        set_status_locked("Queued - waiting for dash link...");
        release_heavy_locked();
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    const char *node = muse_chat_node_id();
    if (!node || !node[0]) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_state.news = news;
        s_briefing_turn = briefing;
        s_state.busy = false;
        s_queued = false;
        s_retry_at_us = 0;
        set_status_locked("dash isn't reachable yet - try again");
        release_heavy_locked();
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_state.busy && !s_queued) {
        /* Defensive only: the guard at entry rejects a second send
         * before it can claim anything. Never release the slot
         * here — it belongs to the turn already running. */
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    if (!ensure_buffers()) {
        /* Hand the slot back (transferring to parked sync before
         * unparking it) and end any queued turn, instead of
         * leaking PICCO_HEAVY_DASH with sync parked forever. */
        s_state.busy = false;
        s_queued = false;
        s_state.ok = false;
        s_retry_at_us = 0;
        s_briefing_turn = briefing;
        char oom[80];
        snprintf(oom, sizeof(oom), "Out of memory - %s", below_locked());
        set_status_locked(oom);
        release_heavy_locked();
        xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }
    s_gen++;
    uint32_t gen = s_gen;   /* this send's generation: callbacks may finish
                             * the turn (and Harry start another) while the
                             * subscribe/post below block up to 5 s each */
    if (!is_retry) s_turn++;
    s_queued = false;
    s_committed[0] = s_delta[0] = s_reply[0] = '\0';
    s_line_len = 0;
    s_line_overflow = false;
    s_ack_len = 0;
    s_ack_overflow = false;
    s_ack[0] = '\0';
    s_sub_status = s_post_status = 0;
    s_note_id[0] = s_parent_id[0] = s_delta_msg[0] = '\0';
    picco_muse_seen_clear(&s_seen);
    s_have_final = false;
    s_truncated = false;
    s_ev_seen = s_ev_accepted = s_ev_dropped = 0;
    s_last_seq_live = s_last_seq_row = 0;
    s_sub_ended = false;
    s_sub_resubscribes = 0;
    s_sub_retry_at_us = 0;
    s_acked = false;
    if (!is_retry) { s_retried = false; s_timeout_retried = false; }
    s_retry_at_us = 0;
    if (prompt != s_prompt_full)
        copy_prompt_full(prompt);
    s_news_turn = news;
    s_briefing_turn = briefing;
    ESP_LOGI(TAG, "turn start node=%s link_ready=%d dma_free=%u dma_largest=%u internal_free=%u%s",
             node, (int)muse_link_req_ready(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             is_retry ? " (retry)" : "");
    s_started_us = s_last_event_us = esp_timer_get_time();
    s_state.elapsed_s = 0;
    /* Whole UTF-8: a byte cut left tofu in the saved prompt. */
    size_t pn = picco_news_utf8_fit(prompt, sizeof(s_state.prompt) - 1);
    memcpy(s_state.prompt, prompt, pn);
    s_state.prompt[pn] = '\0';
    s_state.busy = true;
    s_state.ok = false;
    s_state.failed = false;
    s_state.news = news;
    set_stage_locked("subscribe", "Asking dash...");
    xSemaphoreGive(s_lock);

    /* Subscribe BEFORE posting, so no reply event can slip past. */
    int64_t sub_id = 0, post_id = 0;
    bool ok = open_req(true, "/chat/subscribe", &sub_id) &&
              muse_link_req_send(sub_id, "{}", 2, true, 5000);
    if (ok) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_state.busy && gen == s_gen) s_sub_id = sub_id;
        else ok = false;   /* turn already ended/replaced: don't adopt ids
                            * into (or fail) a successor turn */
        xSemaphoreGive(s_lock);
        if (!ok) muse_link_req_cancel(sub_id);
    }
    if (ok) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_state.busy && gen == s_gen)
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
            if (s_state.busy && gen == s_gen) s_post_id = post_id;
            else ok = false;
            xSemaphoreGive(s_lock);
            if (!ok) muse_link_req_cancel(post_id);
        }
    }
    cJSON_Delete(body);
    free(json);
    if (!ok) {
        int64_t cancel_sub = 0, cancel_post = 0;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_state.busy && gen == s_gen) {
            char msg[80];
            snprintf(msg, sizeof(msg), "Couldn't reach dash - %s",
                     below_locked());
            fail_locked(msg, &cancel_sub, &cancel_post);
        }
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
    return send_turn_retry(prompt, false, false, false);
}

/* Seen-headline exclusion list (tail of the SD file) appended to
 * every news prompt so batches never repeat articles. */
static void append_seen_exclusion(char *prompt, size_t cap)
{
    FILE *f = fopen("/sdcard/.picco_state/seen-headlines.txt", "rb");
    if (!f) return;
    /* A failed fseek/ftell on a flaky SD read gave sz=-1 and
     * fread(tail, 1, (size_t)-1) — a stack overflow. Bail instead. */
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return; }
    long sz = ftell(f);
    if (sz <= 0) { fclose(f); return; }
    long want = sz > 2500 ? 2500 : sz;
    if (fseek(f, sz - want, SEEK_SET) != 0) { fclose(f); return; }
    char tail[2501];
    size_t rd = fread(tail, 1, (size_t)want, f);
    fclose(f);
    if (rd > sizeof(tail) - 1) rd = sizeof(tail) - 1;
    tail[rd] = '\0';
    const char *start = tail;
    if (sz > want) {   /* drop the partial first line */
        const char *nl = strchr(tail, '\n');
        start = nl ? nl + 1 : tail + rd;   /* one giant line: none whole */
    }
    if (sz > 65536 && start[0]) {
        /* Append-only forever, only the tail is ever read: compact
         * back to it (tmp + rename, old file kept on any failure). */
        const char *tmp = "/sdcard/.picco_state/seen-headlines.txt.part";
        FILE *wf = fopen(tmp, "wb");
        if (wf) {
            size_t n = strlen(start);
            bool ok = fwrite(start, 1, n, wf) == n;
            if (fclose(wf) != 0) ok = false;
            if (ok) {
                const char *bak =
                    "/sdcard/.picco_state/seen-headlines.txt.bak";
                remove(bak);
                bool parked = rename(
                    "/sdcard/.picco_state/seen-headlines.txt", bak) == 0;
                if (rename(tmp,
                           "/sdcard/.picco_state/seen-headlines.txt") == 0) {
                    if (parked) remove(bak);
                } else {
                    if (parked)
                        rename(bak,
                               "/sdcard/.picco_state/seen-headlines.txt");
                    remove(tmp);
                }
            } else {
                remove(tmp);
            }
        }
    }
    if (!start[0]) return;
    size_t used = strlen(prompt);
    const char *hdr = "\nDo NOT repeat any of these seen headlines or "
                      "their stories:\n";
    size_t room = cap > used + strlen(hdr) + 1
                      ? cap - used - strlen(hdr) - 1 : 0;
    /* Whole headlines/UTF-8 only: a byte-truncated tail sent invalid
     * UTF-8 to dash and half a headline excludes nothing. */
    size_t fit = picco_news_utf8_fit(start, room);
    /* Back to a whole headline only when actually truncated: a
     * tail whose last line lacks a newline (torn append) is whole
     * and its newest headline must still be excluded. */
    if (fit < strlen(start))
        while (fit && start[fit - 1] != '\n') fit--;
    if (fit) snprintf(prompt + used, cap - used, "%s%.*s", hdr,
                      (int)fit, start);
}

esp_err_t picco_muse_fresh_news(void)
{
    /* Doomscroll batch (Harry): 25 articles, headline + at least 5
     * short bullets each, NO intro/title-only page, no repeats. */
    static char prompt[4096];
    snprintf(prompt, sizeof(prompt), "%s",
        "Fresh news doomscroll batch for my Picco e-ink reader - "
        "research what is actually new right now. Tap-driven, I will "
        "not type. Reply in EXACTLY this plain-text format, under "
        "11000 characters, no markdown tables/links/images, NO intro "
        "line and NO title-only page - start immediately with the "
        "first headline:\n"
        "25 articles separated by a blank line. Each article: a short "
        "headline line, then AT LEAST 5 short bullet points each "
        "starting with '- ' (keep bullets tight, about 12 words, so "
        "25 articles fit). More to read per article, not less. Cover "
        "Richmond/Vancouver BC, Canada, world, tech, manga, sports, "
        "stocks and science. Name the source in a bullet; say so if "
        "unconfirmed. Never repeat an article or headline.\n"
        "End EACH article with one line: SUGGESTIONS: t1 | t2 | t3 "
        "| t4 | t5 | t6 | t7 | t8 (8 related categories/topics for "
        "THAT article, under 20 chars each; first 4 are categories).\n"
        "Then a line that is exactly: OPTIONS:\n"
        "Then 4 numbered choices under 60 chars, always including "
        "'New items' and 'Categories'.");
    append_prefs(prompt, sizeof(prompt));
    append_seen_exclusion(prompt, sizeof(prompt));
    return send_turn_retry(prompt, true, true, false);
}

esp_err_t picco_muse_tap_option(const char *choice, bool briefing)
{
    if (!choice || !choice[0]) return ESP_ERR_INVALID_ARG;
    static char q[4096];
    snprintf(q, sizeof(q),
             "[Tapped on my Picco] %.*s\nAnswer in the same doomscroll "
             "format: articles one per page, headline + at least 5 short "
             "bullets, blank line between, NO intro or title-only page, "
             "then OPTIONS: with 4 choices (always New items and "
             "Categories). End each article with SUGGESTIONS: a | b | "
             "c | d | e | f | g | h (8 related categories/topics for "
             "that article, first 4 categories). Plain text "
             "under 11000 characters. For a new "
             "batch give 25 articles. Never repeat a seen article.",
             (int)picco_news_utf8_fit(choice, 160), choice);
    append_prefs(q, sizeof(q));
    /* Seen headlines are news-only: appending them to a Trivia/
     * Adventure prompt wasted budget and confused the theme. */
    if (briefing) append_seen_exclusion(q, sizeof(q));
    return send_turn_retry(q, true, briefing, false);
}

void picco_muse_cancel(void)
{
    ensure_lock();
    int64_t cancel_sub = 0, cancel_post = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_retry_at_us = 0;
    if (s_state.busy) {
        /* finish_locked transfers the heavy slot back to sync
         * BEFORE unparking it. Unparking first (the old order) let
         * sync wake and start TLS while dash still owned the slot. */
        bool heavy_held = s_heavy_held;
        /* Queued news turn: s_reply is still the PREVIOUS batch.
         * Counting it as this turn's salvage re-saved the old
         * reply (and its seen headlines) as a new archive file. */
        finish_locked(!s_queued && picco_muse_has_content(s_reply),
                      false, "Stopped", &cancel_sub, &cancel_post);
        if (!heavy_held) {
            /* Queued turn: we never took the slot, sync still owns
             * it, so clearing its park request now is safe. */
            picco_sync_pause_for_dash(false);
        }
    } else {
        /* No turn running: clear any stale park request and slot. */
        release_heavy_locked();
        picco_sync_pause_for_dash(false);
    }
    xSemaphoreGive(s_lock);
    cancel_both(cancel_sub, cancel_post);
}

esp_err_t picco_muse_retry_last(void)
{
    ensure_lock();
    static char prompt[4096];   /* not 4k of UI stack */
    bool news, briefing;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_state.busy || !s_prompt_full[0]) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    strlcpy(prompt, s_prompt_full, sizeof(prompt));
    news = s_news_turn;
    briefing = s_briefing_turn;
    s_timeout_retried = false;   /* Harry's tap re-arms the auto-retry */
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "retry-last tap: re-sending prompt verbatim");
    return send_turn_retry(prompt, news, briefing, false);
}

void picco_muse_tick(void)
{
    ensure_lock();
    /* One safe retry of a never-acked turn, once Link is back. */
    bool fire_retry = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if ((!s_state.busy || s_queued) && s_retry_at_us && esp_timer_get_time() > s_retry_at_us
        && muse_link_req_ready()
        && (picco_heavy_owner() == PICCO_HEAVY_NONE ||
            picco_heavy_owner() == PICCO_HEAVY_DASH ||
            (picco_heavy_owner() == PICCO_HEAVY_SYNC &&
             picco_sync_paused_for_dash()))) {
        s_retry_at_us = 0;
        fire_retry = true;
    }
    xSemaphoreGive(s_lock);
    if (fire_retry) {
        ESP_LOGI(TAG, "auto-retrying turn once (same prompt)");
        send_turn_retry(s_prompt_full, s_news_turn, s_briefing_turn, true);
        return;
    }
    /* Re-subscribe if the reply stream ended mid-turn. */
    bool fire_resub = false;
    uint32_t gen = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_state.busy && s_sub_ended && s_sub_resubscribes < 2 &&
        esp_timer_get_time() > s_sub_retry_at_us && muse_link_req_ready()) {
        s_sub_ended = false;
        s_sub_resubscribes++;
        s_line_len = 0;          /* a partial line from the dead stream */
        s_line_overflow = false; /* must not prefix the new stream */
        gen = s_gen;
        fire_resub = true;
    }
    xSemaphoreGive(s_lock);
    if (fire_resub) {
        int64_t sub_id = 0;
        bool ok = open_req(true, "/chat/subscribe", &sub_id) &&
                  muse_link_req_send(sub_id, "{}", 2, true, 5000);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (ok && s_state.busy && gen == s_gen) {
            s_sub_id = sub_id;
            s_sub_status = 0;
            ESP_LOGI(TAG, "re-subscribed (%d) - reply path reopened",
                     s_sub_resubscribes);
            set_status_locked(s_state.news ? "dash is researching fresh news..."
                                           : "dash is thinking...");
            xSemaphoreGive(s_lock);
        } else {
            if (s_state.busy && gen == s_gen) {
                s_sub_ended = true;   /* tick tries again / times out */
                s_sub_retry_at_us = esp_timer_get_time() + 3000000LL;
            }
            xSemaphoreGive(s_lock);
            if (sub_id) muse_link_req_cancel(sub_id);
        }
        return;
    }
    int64_t cancel_sub = 0, cancel_post = 0;
    bool done = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_state.busy && !s_queued && s_sub_ended &&
        s_sub_resubscribes >= 2 && !s_have_final &&
        esp_timer_get_time() > s_sub_retry_at_us) {
        /* Subscription dead for good: no reply can arrive, so
         * "Reconnecting..." until the 150 s no-reply timeout was
         * a lie. Salvage partial text, else retry/fail now. */
        ESP_LOGW(TAG, "subscribe exhausted resubscribes - ending turn");
        if (salvage_reply_locked("dash reply cut off",
                                 &cancel_sub, &cancel_post)) {
            done = true;
        } else if (s_acked && !s_timeout_retried && s_prompt_full[0]) {
            s_timeout_retried = true;
            s_retry_at_us = esp_timer_get_time() + 3000000LL;
            finish_locked(false, false, "dash link dropped - retrying once...",
                          &cancel_sub, &cancel_post);
            done = true;
        } else {
            char msg[80];
            snprintf(msg, sizeof(msg), "dash link dropped - %s",
                     below_locked());
            fail_locked(msg, &cancel_sub, &cancel_post);
            done = true;
        }
    }
    if (s_state.busy && s_queued) {
        /* Queued clock ticks too (it showed the last turn's elapsed
         * forever), and a queue that never fires (link down, heavy
         * owner wedged) must not hold the device awake all night:
         * same 10-minute cap as a running turn. */
        int64_t now = esp_timer_get_time();
        uint32_t elapsed = (uint32_t)((now - s_started_us) / 1000000);
        if (elapsed != s_state.elapsed_s) {
            s_state.elapsed_s = elapsed;
            s_state.seq++;
        }
        if (now - s_started_us > TIMEOUT_ABS_US) {
            bool heavy_held = s_heavy_held;
            s_retry_at_us = 0;
            char msg[80];
            snprintf(msg, sizeof(msg), "dash queued too long - %s",
                     below_locked());
            finish_locked(false, false, msg, &cancel_sub, &cancel_post);
            if (!heavy_held) picco_sync_pause_for_dash(false);
            done = true;
        }
    }
    if (s_state.busy && !s_queued) {
        int64_t now = esp_timer_get_time();
        uint32_t elapsed = (uint32_t)((now - s_started_us) / 1000000);
        if (elapsed != s_state.elapsed_s) {
            s_state.elapsed_s = elapsed;
            s_state.seq++;   /* the status line's clock */
        }
        if (s_have_final && s_acked && now - s_last_event_us > SETTLE_US) {
            /* Ack gate: a pre-ack replay final must not settle the
             * turn before dash even took it. Truncated replies are
             * shown/saved but never replace the briefing cache. */
            finish_locked(true, !s_truncated,
                              s_state.news ? "Fresh from dash"
                                           : "dash replied",
                              &cancel_sub, &cancel_post);
            done = true;
        } else if (now - s_started_us > TIMEOUT_ABS_US ||
                   (now - s_started_us > TIMEOUT_US &&
                    now - s_last_event_us > TIMEOUT_QUIET_US) ||
                   (!picco_muse_has_content(s_reply) &&
                    now - (s_last_event_us > s_started_us ? s_last_event_us
                                                           : s_started_us)
                        > NO_REPLY_TIMEOUT_US)) {
            /* No event at all for 150 s (agent.status/deltas reset
             * the clock, so real research isn't cut off), or a
             * partial reply whose events stopped: finish/retry with
             * the reason logged, never a silent fetching-forever. */
            ESP_LOGW(TAG, "turn timeout elapsed=%us acked=%d final=%d "
                          "events=%d accepted=%d dropped=%d reply=%uB",
                     (unsigned)elapsed, (int)s_acked, (int)s_have_final,
                     s_ev_seen, s_ev_accepted, s_ev_dropped,
                     (unsigned)strlen(s_reply));
            bool have = picco_muse_has_content(s_reply);
            if (have) {
                finish_locked(true, false, "dash took long - here's what arrived",
                              &cancel_sub, &cancel_post);
            } else if (s_acked) {
                /* Dash took the turn but no reply event arrived: the
                 * Picco is likely paired to a different dash account/VM
                 * than the one Harry is watching (2026-12-18). Cached
                 * briefing shows below; re-pairing is Harry's fix. */
                ESP_LOGW(TAG, "acked but no reply events accepted "
                              "(seen=%d dropped=%d) - check pairing/subscribe",
                         s_ev_seen, s_ev_dropped);
                if (!s_timeout_retried && s_prompt_full[0]) {
                    /* Retry once, same prompt, no typing (Harry).
                     * Seen-headlines stop repeat articles; a late
                     * original reply is accepted into the retry turn
                     * by the fallback matcher. */
                    s_timeout_retried = true;
                    s_retry_at_us = now + 3000000LL;
                    finish_locked(false, false, "dash took long - retrying once...",
                                  &cancel_sub, &cancel_post);
                } else {
                    finish_locked(false, false,
                                  "dash got it, no reply - tap Retry",
                                  &cancel_sub, &cancel_post);
                }
            } else {
                char msg[80];
                snprintf(msg, sizeof(msg), "dash timed out - %s",
                         below_locked());
                fail_locked(msg, &cancel_sub, &cancel_post);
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
    out->pending = s_state.busy || s_retry_at_us != 0;
    out->turn = s_turn;
    out->connected = muse_link_req_ready();
    xSemaphoreGive(s_lock);
}

const char *picco_muse_reply(void)
{
    /* Locked snapshot: returning s_reply itself let the UI render a
     * torn/empty page while the Link task rewrote it mid-delta.
     * Callers use the text immediately (parse/render), so one shared
     * snapshot refreshed per call is enough. */
    ensure_lock();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_reply) {
        xSemaphoreGive(s_lock);
        return "";
    }
    if (!s_reply_snap) s_reply_snap = psram(REPLY_MAX);
    if (!s_reply_snap) {   /* OOM: old unlocked behaviour beats blank */
        const char *r = s_reply;
        xSemaphoreGive(s_lock);
        return r;
    }
    memcpy(s_reply_snap, s_reply, strlen(s_reply) + 1);
    xSemaphoreGive(s_lock);
    return s_reply_snap;
}
