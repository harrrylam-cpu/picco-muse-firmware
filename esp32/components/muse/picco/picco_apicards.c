/* Cached API cards — see picco_apicards.h. */
#include "picco_apicards.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

#ifndef PICCO_APICARDS_HOST_TEST
#include "picco_http.h"
#include "picco_sync.h"
#include "picco_hw.h"
#include "picco_task.h"

#include <sys/stat.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#endif

/* ── Pure parsing ─────────────────────────────────────────────────── */

static bool num_field(const cJSON *obj, const char *key, double *out)
{
    const cJSON *v = obj ? cJSON_GetObjectItemCaseSensitive(obj, key) : NULL;
    if (!cJSON_IsNumber(v)) return false;
    *out = v->valuedouble;
    return isfinite(*out);
}

static const char *weather_text(int code)
{
    if (code == 0) return "clear sky";
    if (code == 1) return "mostly clear";
    if (code == 2) return "partly cloudy";
    if (code == 3) return "overcast";
    if (code == 45 || code == 48) return "fog";
    if (code >= 51 && code <= 57) return "drizzle";
    if (code >= 61 && code <= 67) return "rain";
    if (code >= 71 && code <= 77) return "snow";
    if (code >= 80 && code <= 82) return "showers";
    if (code == 85 || code == 86) return "snow showers";
    if (code >= 95) return "thunderstorm";
    return "changeable";
}

bool picco_api_parse_weather(const char *json, char *body, size_t body_cap,
                             char *sub, size_t sub_cap)
{
    if (!json || !body || !sub || body_cap < 32 || sub_cap < 16) return false;
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    const cJSON *cur = cJSON_GetObjectItemCaseSensitive(root, "current");
    double temp = 0, feels = 0, wind = 0, code = -1;
    bool ok = num_field(cur, "temperature_2m", &temp) &&
              num_field(cur, "weather_code", &code) &&
              code >= 0 && code <= 99 && temp > -60 && temp < 60;
    if (ok) {
        if (!num_field(cur, "apparent_temperature", &feels)) feels = temp;
        if (!num_field(cur, "wind_speed_10m", &wind) || wind < 0 || wind > 300) wind = 0;
        snprintf(body, body_cap, "Vancouver %dC, %s. Feels %dC, wind %d km/h.",
                 (int)lround(temp), weather_text((int)code),
                 (int)lround(feels), (int)lround(wind));
        /* Daily high/low + rain chance when present; else plain sub. */
        const cJSON *daily = cJSON_GetObjectItemCaseSensitive(root, "daily");
        const cJSON *hi = daily ? cJSON_GetObjectItemCaseSensitive(daily, "temperature_2m_max") : NULL;
        const cJSON *lo = daily ? cJSON_GetObjectItemCaseSensitive(daily, "temperature_2m_min") : NULL;
        const cJSON *rain = daily ? cJSON_GetObjectItemCaseSensitive(daily, "precipitation_probability_max") : NULL;
        const cJSON *hi0 = cJSON_IsArray(hi) ? cJSON_GetArrayItem(hi, 0) : NULL;
        const cJSON *lo0 = cJSON_IsArray(lo) ? cJSON_GetArrayItem(lo, 0) : NULL;
        const cJSON *rain0 = cJSON_IsArray(rain) ? cJSON_GetArrayItem(rain, 0) : NULL;
        if (cJSON_IsNumber(hi0) && cJSON_IsNumber(lo0) && cJSON_IsNumber(rain0))
            snprintf(sub, sub_cap, "High %dC, low %dC, rain %d%% - Open-Meteo",
                     (int)lround(hi0->valuedouble), (int)lround(lo0->valuedouble),
                     (int)lround(rain0->valuedouble));
        else
            snprintf(sub, sub_cap, "Open-Meteo, Vancouver");
    }
    cJSON_Delete(root);
    return ok;
}

bool picco_api_parse_air(const char *json, char *body, size_t body_cap,
                         char *sub, size_t sub_cap)
{
    if (!json || !body || !sub || body_cap < 32 || sub_cap < 16) return false;
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    const cJSON *cur = cJSON_GetObjectItemCaseSensitive(root, "current");
    double aqi = 0, pm = 0, uv = -1;
    bool ok = num_field(cur, "us_aqi", &aqi) && aqi >= 0 && aqi <= 500 &&
              num_field(cur, "pm2_5", &pm) && pm >= 0 && pm < 2000;
    if (ok) {
        const char *band = aqi <= 50 ? "good" : aqi <= 100 ? "moderate" :
                           aqi <= 150 ? "unhealthy for some" :
                           aqi <= 200 ? "unhealthy" : "very unhealthy";
        if (!num_field(cur, "uv_index", &uv) || uv < 0 || uv > 20) uv = -1;
        if (uv >= 0)
            snprintf(body, body_cap, "Vancouver air %d (%s). PM2.5 %d, UV %d.",
                     (int)lround(aqi), band, (int)lround(pm), (int)lround(uv));
        else
            snprintf(body, body_cap, "Vancouver air %d (%s). PM2.5 %d.",
                     (int)lround(aqi), band, (int)lround(pm));
        snprintf(sub, sub_cap, "US AQI, Open-Meteo model");
    }
    cJSON_Delete(root);
    return ok;
}

bool picco_api_parse_fx(const char *json, char *body, size_t body_cap,
                        char *sub, size_t sub_cap)
{
    if (!json || !body || !sub || body_cap < 32 || sub_cap < 16) return false;
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    /* Frankfurter v2 /rates: [{"date":..,"base":"CAD","quote":"USD","rate":..}] */
    const cJSON *row = cJSON_IsArray(root) ? cJSON_GetArrayItem(root, 0) : NULL;
    double rate = 0;
    const cJSON *quote = row ? cJSON_GetObjectItemCaseSensitive(row, "quote") : NULL;
    const cJSON *date = row ? cJSON_GetObjectItemCaseSensitive(row, "date") : NULL;
    bool ok = row && num_field(row, "rate", &rate) && rate > 0.1 && rate < 10 &&
              cJSON_IsString(quote) && strcmp(quote->valuestring, "USD") == 0;
    if (ok) {
        snprintf(body, body_cap, "CAD/USD %.4f. One loonie buys %.1f US cents.",
                 rate, rate * 100.0);
        if (cJSON_IsString(date) && strlen(date->valuestring) == 10)
            snprintf(sub, sub_cap, "Reference rate %.10s - Frankfurter", date->valuestring);
        else
            snprintf(sub, sub_cap, "Daily reference rate - Frankfurter");
    }
    cJSON_Delete(root);
    return ok;
}

bool picco_api_parse_cache(const char *text, int64_t *epoch,
                           char *body, size_t body_cap,
                           char *sub, size_t sub_cap)
{
    if (!text || !epoch || !body || !sub || body_cap < 8 || sub_cap < 8) return false;
    char *end = NULL;
    long long ep = strtoll(text, &end, 10);
    if (end == text || !end || *end != '\n' || ep < 1700000000LL) return false;
    const char *b = end + 1;
    const char *nl = strchr(b, '\n');
    if (!nl || nl == b) return false;
    size_t blen = (size_t)(nl - b);
    if (blen >= body_cap) return false;
    memcpy(body, b, blen);
    body[blen] = '\0';
    const char *s = nl + 1;
    size_t slen = strcspn(s, "\r\n");
    if (slen >= sub_cap) slen = sub_cap - 1;
    memcpy(sub, s, slen);
    sub[slen] = '\0';
    *epoch = (int64_t)ep;
    return true;
}

void picco_api_age_label(int64_t epoch, int64_t now, char *out, size_t cap)
{
    if (!out || cap < 8) return;
    if (now < 1700000000LL || epoch > now + 300) {
        snprintf(out, cap, "cached");
        return;
    }
    int64_t age = now - epoch;
    if (age < 120) snprintf(out, cap, "just now");
    else if (age < 3600) snprintf(out, cap, "%dm ago", (int)(age / 60));
    else if (age < 86400) snprintf(out, cap, "%dh ago", (int)(age / 3600));
    else snprintf(out, cap, "%dd ago", (int)(age / 86400));
}

/* ── Fetch + cache (firmware only) ────────────────────────────────── */

bool picco_api_parse_stocks(const char *text)
{
    if (!text) return false;
    int good = 0;
    const char *p = text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 0 && len < 64) {
            char line[64];
            memcpy(line, p, len);
            line[len] = '\0';
            char *c1 = strchr(line, ',');
            char *c2 = c1 ? strchr(c1 + 1, ',') : NULL;
            if (c1 && c2 && c1 > line && c1 - line <= 8) {
                char *end = NULL;
                double price = strtod(c1 + 1, &end);
                long long epoch = strtoll(c2 + 1, &end, 10);
                bool sym_ok = true;
                for (char *q = line; q < c1; q++)
                    if (!((*q >= 'A' && *q <= 'Z') || *q == '.' || *q == '-'))
                        sym_ok = false;
                if (sym_ok && price > 0.01 && price < 100000.0 &&
                    epoch > 1700000000LL)
                    good++;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    return good >= 4;
}

#ifndef PICCO_APICARDS_HOST_TEST

static const char *TAG = "picco.apicards";

typedef struct {
    const char *path;
    const char *url;
    uint32_t max_age_s;
    bool (*parse)(const char *, char *, size_t, char *, size_t);
} api_src_t;

/* Vancouver hardcoded (Harry: no location awareness). */
static const api_src_t SOURCES[PICCO_API_COUNT] = {
    [PICCO_API_WEATHER] = {
        "/sdcard/.picco_state/card-weather.txt",
        "https://api.open-meteo.com/v1/forecast?latitude=49.28&longitude=-123.12"
        "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m"
        "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max"
        "&timezone=America%2FVancouver&forecast_days=1",
        3600, picco_api_parse_weather,
    },
    [PICCO_API_AIR] = {
        "/sdcard/.picco_state/card-air.txt",
        "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=49.28&longitude=-123.12"
        "&current=us_aqi,pm2_5,uv_index",
        3600, picco_api_parse_air,
    },
    [PICCO_API_MARKETS] = {
        "/sdcard/.picco_state/card-markets.txt",
        "https://api.frankfurter.dev/v2/rates?base=cad&quotes=usd",
        12 * 3600, picco_api_parse_fx,
    },
    [PICCO_API_STOCKS] = {
        "/sdcard/.picco_state/stocks.txt",
        NULL,   /* URL built from sync credentials at fetch time */
        3600, NULL,
    },
};

#define API_JSON_MAX 8192

static _Atomic bool s_busy;

static bool cache_epoch(const char *path, int64_t *epoch)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char head[32];
    size_t got = fread(head, 1, sizeof(head) - 1, f);
    fclose(f);
    head[got] = '\0';
    char *end = NULL;
    long long ep = strtoll(head, &end, 10);
    if (end == head || ep < 1700000000LL) return false;
    *epoch = (int64_t)ep;
    return true;
}

static bool src_stale(const api_src_t *src)
{
    time_t now = time(NULL);
    if (now < 1700000000) return false;   /* clock unset: don't churn */
    if (!src->url) {   /* stocks.txt: staleness by file mtime */
        struct stat st;
        if (stat(src->path, &st) != 0) return true;
        return (int64_t)now - (int64_t)st.st_mtime >
               (int64_t)src->max_age_s;
    }
    int64_t epoch = 0;
    if (!cache_epoch(src->path, &epoch)) return true;
    if (epoch > (int64_t)now + 300) return true;   /* fast-clock stamp */
    return (int64_t)now - epoch > (int64_t)src->max_age_s;
}

bool picco_apicards_stale(void)
{
    for (int i = 0; i < PICCO_API_COUNT; i++)
        if (src_stale(&SOURCES[i])) return true;
    return false;
}

bool picco_apicards_busy(void) { return atomic_load(&s_busy); }

bool picco_apicards_read(picco_api_kind_t kind, char *body, size_t body_cap,
                         char *sub, size_t sub_cap, int64_t *epoch_out)
{
    if (kind < 0 || kind >= PICCO_API_COUNT || kind == PICCO_API_STOCKS)
        return false;
    FILE *f = fopen(SOURCES[kind].path, "rb");
    if (!f) return false;
    char text[384];
    size_t got = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[got] = '\0';
    int64_t epoch = 0;
    if (!picco_api_parse_cache(text, &epoch, body, body_cap, sub, sub_cap))
        return false;
    if (epoch_out) *epoch_out = epoch;
    return true;
}

/* One bounded GET into a PSRAM buffer. NULL on any failure. */
static char *fetch_json(const char *url)
{
    char *buf = (char *)heap_caps_calloc(1, API_JSON_MAX + 1,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return NULL;
    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .max_redirection_count = 5,
        .buffer_size = 8192,   /* header buffer, like briefing/store */
        .user_agent = "Picco e-reader (personal device)",
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    size_t total = 0;
    bool ok = false;
    if (c && picco_http_open_follow(c) == 200) {
        int n;
        ok = true;
        while ((n = esp_http_client_read(c, buf + total, API_JSON_MAX - total)) > 0) {
            total += (size_t)n;
            if (total >= API_JSON_MAX) { ok = false; break; }   /* oversize: refuse whole */
        }
        if (n < 0 || total == 0) ok = false;
    }
    if (c) esp_http_client_cleanup(c);
    if (!ok) {
        free(buf);
        return NULL;
    }
    buf[total] = '\0';
    return buf;
}

static bool write_cache(const char *path, const char *body, const char *sub)
{
    char tmp[128];
    snprintf(tmp, sizeof(tmp), "%.100s.part", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    int wrote = fprintf(f, "%lld\n%.180s\n%.70s\n",
                        (long long)time(NULL), body, sub);
    bool ok = wrote > 0 && fclose(f) == 0;
    if (!ok) {
        remove(tmp);
        return false;
    }
    if (rename(tmp, path) != 0) {
        remove(path);
        ok = rename(tmp, path) == 0;
    }
    if (!ok) remove(tmp);
    return ok;
}

static void fetch_task(void *arg)
{
    (void)arg;
    mkdir("/sdcard/.picco_state", 0775);
    for (int i = 0; i < PICCO_API_COUNT; i++) {
        const api_src_t *src = &SOURCES[i];
        if (!src_stale(src)) continue;
        if (i == PICCO_API_STOCKS) {
            /* Live quotes via Harry's Apps Script GOOGLEFINANCE.
             * Pre-deploy the action is unknown: validation fails
             * and the starter snapshot / old cache stays. */
            char gas[256] = {0}, token[128] = {0};
            picco_sync_get_credentials(gas, sizeof(gas),
                                       token, sizeof(token));
            bool ok = false;
            if (gas[0] && token[0]) {
                char url[512];
                snprintf(url, sizeof(url),
                         "%.200s?action=stocks&token=%.100s", gas, token);
                char *text = fetch_json(url);
                if (text && picco_api_parse_stocks(text)) {
                    char tmp[128];
                    snprintf(tmp, sizeof(tmp), "%.100s.part", src->path);
                    FILE *f = fopen(tmp, "wb");
                    if (f) {
                        ok = fputs(text, f) >= 0 && fclose(f) == 0;
                        if (ok && rename(tmp, src->path) != 0) {
                            remove(src->path);
                            ok = rename(tmp, src->path) == 0;
                        }
                        if (!ok) remove(tmp);
                    }
                }
                free(text);
            }
            ESP_LOGI(TAG, "stocks: %s",
                     ok ? "live quotes cached" : "failed, keeping cache");
            continue;
        }
        char *json = fetch_json(src->url);
        char body[192], sub[80];
        bool ok = json && src->parse(json, body, sizeof(body), sub, sizeof(sub)) &&
                  write_cache(src->path, body, sub);
        ESP_LOGI(TAG, "card %d: %s", i, ok ? "cached" : "failed, keeping cache");
        free(json);
    }
    atomic_store(&s_busy, false);
    picco_task_exit();
}

esp_err_t picco_apicards_refresh_start(void)
{
    if (!picco_sd_mounted()) return ESP_ERR_INVALID_STATE;
    if (!picco_apicards_stale()) return ESP_ERR_INVALID_STATE;
    /* Claim atomically: UI tick and quiet wake both call this. */
    if (atomic_exchange(&s_busy, true)) return ESP_ERR_INVALID_STATE;
    if (!picco_task_spawn(fetch_task, "picco_cards", 8192, NULL, 3)) {
        atomic_store(&s_busy, false);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

#endif /* !PICCO_APICARDS_HOST_TEST */
