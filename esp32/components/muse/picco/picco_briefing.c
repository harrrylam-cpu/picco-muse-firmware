/*
 * BOOX Picco — briefing.txt fallback fetch (see picco_briefing.h).
 * Fetch discipline mirrors picco_store.c's fetch_to_file: 8 KB header
 * buffer (GitHub's redirect headers overflow smaller), .part + rename,
 * content-length integrity, size cap.
 */
#include "picco_briefing.h"
#include "picco_task.h"
#include "picco_hw.h"
#include "picco_http.h"
#include "picco_heavy.h"
#include "picco_newsresume.h"
#include "picco_store_text.h" /* picco_store_swap_in */

#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"

static const char *TAG = "picco.briefing";

#define BRIEFING_URL "https://raw.githubusercontent.com/harrrylam-cpu/picco-muse-firmware/main-fjunjr/store/briefing.txt"
#define BRIEFING_MAX (16 * 1024)

static _Atomic bool s_busy;
/* Hung-worker abandonment (store/cards pattern): gen + start
 * stamp. The fetch budget is 45 s, but a worker hung in TLS/SD
 * past it kept s_busy set forever, wedging briefing refresh and
 * pinning sleep_blocked/heavy_busy_what until reboot (unbounded
 * awake). Abandon bumps the gen and clears busy/heavy; every
 * worker write (swap-in, cache invalidation, seq, finish) is
 * gen-guarded so a late worker cannot clobber its successor. */
static _Atomic uint32_t s_gen;
static _Atomic int64_t s_started_us;
static bool gen_current(uint32_t gen)
{
    return atomic_load(&s_gen) == gen;
}
static uint32_t s_seq;
static char *s_text;          /* PSRAM cache of the file */
static time_t s_text_mtime;
static off_t s_text_size = -1;   /* FAT mtime ticks are 2 s: size too */
static bool s_canonical_bad;      /* corrupt canonical remove() couldn't drop */

static void fetch_task(void *arg)
{
    uint32_t gen = (uint32_t)(uintptr_t)arg;
    mkdir("/sdcard/.picco_state", 0775);
    esp_http_client_config_t cfg = {
        .url = BRIEFING_URL,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000,
        .max_redirection_count = 5,
        .buffer_size = 8192,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    int64_t deadline_us = esp_timer_get_time() + 45000000LL;
    char tmp[160];
    /* Per-generation .part: an abandoned worker still writing
     * must not interleave with its successor's download. */
    snprintf(tmp, sizeof(tmp), "%s.part%u", PICCO_BRIEFING_PATH,
             (unsigned)gen);
    FILE *f = c ? fopen(tmp, "wb") : NULL;
    esp_err_t err = ESP_FAIL;
    size_t total = 0;
    int64_t want = -1;
    if (c && f && picco_http_open_follow_deadline(c, deadline_us) >= 0 &&
        esp_http_client_get_status_code(c) == 200) {
        want = esp_http_client_get_content_length(c);
        uint8_t buf[1024];
        int n = 0;
        err = want > BRIEFING_MAX ? ESP_FAIL : ESP_OK;
        while (err == ESP_OK &&
               (n = esp_http_client_read(c, (char *)buf, sizeof(buf))) > 0) {
            total += (size_t)n;
            if (esp_timer_get_time() > deadline_us) { err = ESP_FAIL; break; }
            if (total > BRIEFING_MAX || fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
                err = ESP_FAIL;
                break;
            }
        }
        if (n < 0) err = ESP_FAIL;
        /* Chunked body (no Content-Length): a dropped connection also ends
         * the loop with read==0; only accept a complete body. */
        if (err == ESP_OK && want < 0 &&
            !esp_http_client_is_complete_data_received(c)) err = ESP_FAIL;
    }
    if (f && fclose(f) != 0 && err == ESP_OK) err = ESP_FAIL;
    if (err == ESP_OK && (total == 0 ||
                          (want >= 0 && total != (size_t)want))) err = ESP_FAIL;
    if (err == ESP_OK) {
        /* A captive portal / proxy error page answers 200 with
         * HTML: it must not replace the cached briefing. The
         * real file holds headline + "- " bullet articles. */
        char *chk = (char *)heap_caps_calloc(1, BRIEFING_MAX + 1,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        FILE *rf = chk ? fopen(tmp, "rb") : NULL;
        if (!rf) {
            err = ESP_FAIL;
        } else {
            size_t got = fread(chk, 1, BRIEFING_MAX, rf);
            fclose(rf);
            chk[got] = '\0';
            if (got != total || picco_news_article_count(chk) < 1)
                err = ESP_FAIL;
        }
        free(chk);
    }
    if (c) esp_http_client_cleanup(c);
    if (err == ESP_OK && !gen_current(gen)) err = ESP_FAIL; /* abandoned */
    if (err == ESP_OK) {
        /* Swap in without ever deleting a .bak that is the only
         * briefing left (crash mid-swap parked it there): the
         * shared helper keeps it until the new copy lands. */
        char bak[160];
        snprintf(bak, sizeof(bak), "%s.bak", PICCO_BRIEFING_PATH);
        if (!picco_store_swap_in(tmp, PICCO_BRIEFING_PATH, bak))
            err = ESP_FAIL;
    } else {
        remove(tmp);
    }
    ESP_LOGI(TAG, "briefing.txt fetch: %s (%u bytes)",
             err == ESP_OK ? "ok" : "failed, keeping cache", (unsigned)total);
    if (gen_current(gen)) {
        s_text_mtime = 0;   /* force reload on next read */
        s_text_size = -1;
        s_canonical_bad = false;   /* re-judged on next read */
        s_seq++;
        picco_heavy_release(PICCO_HEAVY_BRIEFING);
        atomic_store(&s_busy, false);
    }
    picco_task_exit();
}

esp_err_t picco_briefing_refresh_start(void)
{
    if (!picco_sd_mounted()) return ESP_ERR_INVALID_STATE;
    /* Busy-exchange before the re-entrant heavy claim (see picco_sync.c). */
    if (atomic_exchange(&s_busy, true)) return ESP_ERR_INVALID_STATE;
    if (!picco_heavy_claim(PICCO_HEAVY_BRIEFING)) {
        atomic_store(&s_busy, false);
        return ESP_ERR_INVALID_STATE;   /* cache shows; retry later */
    }
    uint32_t gen = atomic_fetch_add(&s_gen, 1) + 1;
    atomic_store(&s_started_us, esp_timer_get_time());
    if (!picco_task_spawn(fetch_task, "picco_brief", 8192,
                          (void *)(uintptr_t)gen, 3)) {
        picco_heavy_release(PICCO_HEAVY_BRIEFING);
        atomic_store(&s_busy, false);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool picco_briefing_busy(void) { return atomic_load(&s_busy); }

void picco_briefing_abandon_if_hung(void)
{
    if (!picco_worker_hung(atomic_load(&s_busy),
                           atomic_load(&s_started_us),
                           esp_timer_get_time()))
        return;
    ESP_LOGW(TAG, "briefing worker hung >175s: abandoning");
    atomic_fetch_add(&s_gen, 1);
    picco_heavy_release(PICCO_HEAVY_BRIEFING);
    atomic_store(&s_busy, false);
}
uint32_t picco_briefing_seq(void) { return s_seq; }

/* Crash mid-swap parks the only briefing in .bak (both the fetch
 * above and the live-turn cache save swap the same way): read it
 * instead of showing no briefing until the next fetch lands. */
static const char *briefing_path(struct stat *st, bool skip_canonical)
{
    if (!skip_canonical && stat(PICCO_BRIEFING_PATH, st) == 0)
        return PICCO_BRIEFING_PATH;
    static char bak[160];
    snprintf(bak, sizeof(bak), "%s.bak", PICCO_BRIEFING_PATH);
    if (stat(bak, st) == 0) return bak;
    return NULL;
}

static const char *briefing_text_inner(bool skip_canonical)
{
    struct stat st;
    const char *path = briefing_path(&st, skip_canonical);
    if (!path) {
        /* Deleted on the card (USB): don't serve the stale cache
         * until reboot. SD out / transient error: keep it. */
        if (errno == ENOENT && picco_sd_mounted() && s_text) {
            s_text[0] = '\0';
            s_text_mtime = 0;
            s_text_size = -1;
        }
        return s_text ? s_text : "";
    }
    if (s_text && s_text_mtime == st.st_mtime &&
        s_text_size == st.st_size) return s_text;
    if (!s_text)
        s_text = (char *)heap_caps_calloc(1, BRIEFING_MAX + 1,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_text) return "";
    FILE *f = fopen(path, "rb");
    if (!f) return s_text[0] ? s_text : "";   /* transient SD error: keep cache */
    size_t got = fread(s_text, 1, BRIEFING_MAX, f);
    fclose(f);
    /* A file past the cap cuts mid-article: don't split UTF-8,
     * but keep a complete character ending exactly at the cut. */
    if (got == BRIEFING_MAX && st.st_size > BRIEFING_MAX) {
        s_text[BRIEFING_MAX] = '\0';
        got = picco_news_utf8_fit(s_text, BRIEFING_MAX);
    }
    s_text[got] = '\0';
    /* A complete canonical with no article in it is corrupt (torn
     * write, HTML error page an older build saved): the fetch
     * judge requires an article, so this never came from a good
     * fetch. Drop it and serve the .bak instead of pinning the
     * corrupt copy under its fresh mtime for 6 hours. Not while
     * a fetch is swapping files underneath us. */
    if (strcmp(path, PICCO_BRIEFING_PATH) == 0 && !atomic_load(&s_busy) &&
        got == (size_t)(st.st_size > BRIEFING_MAX ? BRIEFING_MAX
                                                  : st.st_size) &&
        picco_news_article_count(s_text) < 1) {
        s_canonical_bad = remove(PICCO_BRIEFING_PATH) != 0;
        s_text[0] = '\0';   /* don't serve the corrupt copy from RAM */
        s_text_mtime = 0;
        s_text_size = -1;
        /* Skip the canonical explicitly: if remove() failed (read-only
         * attribute, SD error) it is still there and still corrupt, so
         * resolving normally would recurse into it until the stack
         * blows. Depth is now at most 2, and the .bak serves either way. */
        return briefing_text_inner(true);
    }
    if (strcmp(path, PICCO_BRIEFING_PATH) == 0 &&
        picco_news_article_count(s_text) >= 1)
        s_canonical_bad = false;
    /* Only cache under this mtime if the read was complete; a transient
     * short SD read must not pin a truncated briefing for the boot. */
    size_t want = st.st_size > BRIEFING_MAX ? BRIEFING_MAX : (size_t)st.st_size;
    if (got == want || (st.st_size > BRIEFING_MAX && got + 3 >= want)) {
        s_text_mtime = st.st_mtime;
        s_text_size = st.st_size;
    }
    return s_text;
}

const char *picco_briefing_text(void)
{
    return briefing_text_inner(false);
}

bool picco_briefing_stale(uint32_t max_age_s)
{
    struct stat st;
    if (!briefing_path(&st, false)) return true;
    /* Fresh mtime but no article: corrupt cache is stale now,
     * not in 6 hours (text() drops it and serves the .bak). */
    if (picco_news_article_count(picco_briefing_text()) < 1) return true;
    /* Corrupt canonical still on the card (remove() failed) serving
     * the .bak: its fresh mtime must not pin stale=false for 6 hours
     * or the fetch that could repair it never runs. */
    if (s_canonical_bad) return true;
    if (!briefing_path(&st, false)) return true;   /* text() may have dropped it */
    time_t now = time(NULL);
    if (now < 1700000000) return false;   /* clock unset: don't churn */
    if (st.st_mtime > now + 300) return true;   /* written under a fast clock: refresh */
    return now - st.st_mtime > (time_t)max_age_s;
}
