/* Cached API cards — see picco_apicards.h. */
#include "picco_apicards.h"
#include "picco_stocks.h"  /* watchlist: validator == reader */
#include "picco_store_text.h" /* picco_store_swap_in */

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
#include "picco_heavy.h"
#include "esp_timer.h"

#include <sys/stat.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "muse_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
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
    /* WMO codes are a sparse set, not ranges: 52/62/72 and friends
     * are not conditions Open-Meteo emits, so don't invent one. */
    switch (code) {
    case 0: return "clear sky";
    case 1: return "mostly clear";
    case 2: return "partly cloudy";
    case 3: return "overcast";
    case 45: return "fog";
    case 48: return "freezing fog";
    case 51: return "light drizzle";
    case 53: return "drizzle";
    case 55: return "heavy drizzle";
    case 56: case 57: return "freezing drizzle";
    case 61: return "light rain";
    case 63: return "rain";
    case 65: return "heavy rain";
    case 66: case 67: return "freezing rain";
    case 71: return "light snow";
    case 73: return "snow";
    case 75: return "heavy snow";
    case 77: return "snow grains";
    case 80: return "light showers";
    case 81: return "showers";
    case 82: return "heavy showers";
    case 85: case 86: return "snow showers";
    case 95: return "thunderstorm";
    case 96: case 99: return "thunderstorm with hail";
    case 97: return "heavy thunderstorm";   /* no-hail models (GEM) */
    default: return "changeable";
    }
}

/* Open-Meteo local timestamps look like "2026-12-19T04:15". The
 * date picks the matching daily row (a forecast fetched either side
 * of midnight must not label yesterday's high/low as today's), and
 * the time tells Harry how old the observation itself is. */
static bool weather_stamp(const cJSON *cur, char date[11], char at[16])
{
    const cJSON *t = cur ? cJSON_GetObjectItemCaseSensitive(cur, "time") : NULL;
    date[0] = at[0] = '\0';
    if (!cJSON_IsString(t) || strlen(t->valuestring) < 16 ||
        t->valuestring[4] != '-' || t->valuestring[7] != '-' ||
        t->valuestring[10] != 'T' || t->valuestring[13] != ':')
        return false;
    for (int i = 0; i < 16; i++) {
        if (i == 4 || i == 7 || i == 10 || i == 13) continue;
        if (t->valuestring[i] < '0' || t->valuestring[i] > '9') return false;
    }
    int yr = (t->valuestring[0] - '0') * 1000 + (t->valuestring[1] - '0') * 100 +
             (t->valuestring[2] - '0') * 10 + t->valuestring[3] - '0';
    int mo = (t->valuestring[5] - '0') * 10 + t->valuestring[6] - '0';
    int dy = (t->valuestring[8] - '0') * 10 + t->valuestring[9] - '0';
    int hh = (t->valuestring[11] - '0') * 10 + t->valuestring[12] - '0';
    int mm = (t->valuestring[14] - '0') * 10 + t->valuestring[15] - '0';
    /* A real date, and nothing but optional :SS after the minutes:
     * "2026-02-31T04:15junk" used to stamp the card (and pick no
     * daily row, silently dropping the high/low). */
    static const int mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int dmax = (mo >= 1 && mo <= 12) ? mdays[mo - 1] : 0;
    if (mo == 2 && yr % 4 == 0 && (yr % 100 != 0 || yr % 400 == 0)) dmax = 29;
    if (yr < 2020 || yr > 2100 || mo < 1 || mo > 12 || dy < 1 || dy > dmax ||
        hh > 23 || mm > 59)
        return false;
    if (t->valuestring[16] == ':') {
        if (t->valuestring[17] < '0' || t->valuestring[17] > '9' ||
            t->valuestring[18] < '0' || t->valuestring[18] > '9' ||
            t->valuestring[19] != '\0' ||
            (t->valuestring[17] - '0') * 10 + t->valuestring[18] - '0' > 59)
            return false;
    } else if (t->valuestring[16] != '\0') {
        return false;
    }
    memcpy(date, t->valuestring, 10);
    date[10] = '\0';
    int h12 = hh % 12;
    if (h12 == 0) h12 = 12;
    snprintf(at, 16, "%d:%02d %s", h12, mm, hh < 12 ? "am" : "pm");
    return true;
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
              code >= 0 && code <= 99 && code == (int)code &&
              temp >= -60 && temp <= 60;
    if (ok) {
        if (!num_field(cur, "apparent_temperature", &feels) ||
            feels < -60 || feels > 60) feels = temp;
        /* Missing/null/absurd wind is unknown, not a calm 0 km/h:
         * omit the clause instead of inventing a reading. */
        bool wind_ok = num_field(cur, "wind_speed_10m", &wind) &&
                       wind >= 0 && wind <= 300;
        char wind_txt[24] = "";
        if (wind_ok)
            snprintf(wind_txt, sizeof(wind_txt), ", wind %d km/h",
                     (int)lround(wind));
        char date[11], at[16];
        bool stamped = weather_stamp(cur, date, at);
        snprintf(body, body_cap, "Vancouver %dC, %s. Feels %dC%s%s%s%s",
                 (int)lround(temp), weather_text((int)code),
                 (int)lround(feels), wind_txt,
                 stamped ? " (" : ".", stamped ? at : "",
                 stamped ? ")." : "");
        /* Daily high/low + rain chance for the observation's own
         * date when present. Each piece stands alone: a null rain
         * probability (common for past days) must not throw away a
         * good high/low, and vice versa. */
        const cJSON *daily = cJSON_GetObjectItemCaseSensitive(root, "daily");
        const cJSON *days = daily ? cJSON_GetObjectItemCaseSensitive(daily, "time") : NULL;
        const cJSON *hi = daily ? cJSON_GetObjectItemCaseSensitive(daily, "temperature_2m_max") : NULL;
        const cJSON *lo = daily ? cJSON_GetObjectItemCaseSensitive(daily, "temperature_2m_min") : NULL;
        const cJSON *rain = daily ? cJSON_GetObjectItemCaseSensitive(daily, "precipitation_probability_max") : NULL;
        int idx = 0;
        bool time_present = cJSON_IsString(
            cur ? cJSON_GetObjectItemCaseSensitive(cur, "time") : NULL);
        if (cJSON_IsArray(days) && (stamped || time_present)) {
            /* Stamped: only the observation's own row counts; a
             * present-but-invalid stamp means a corrupt payload,
             * so no row is trusted. No time field at all: the
             * fetch just happened, so daily[0] is today, same as
             * when the daily time array is absent entirely. */
            idx = -1;
            const cJSON *d;
            int i = 0;
            cJSON_ArrayForEach(d, days) {
                if (cJSON_IsString(d) && strcmp(d->valuestring, date) == 0) {
                    idx = i;
                    break;
                }
                i++;
            }
        }
        const cJSON *hi0 = idx >= 0 && cJSON_IsArray(hi) ? cJSON_GetArrayItem(hi, idx) : NULL;
        const cJSON *lo0 = idx >= 0 && cJSON_IsArray(lo) ? cJSON_GetArrayItem(lo, idx) : NULL;
        const cJSON *rain0 = idx >= 0 && cJSON_IsArray(rain) ? cJSON_GetArrayItem(rain, idx) : NULL;
        bool hilo = cJSON_IsNumber(hi0) && cJSON_IsNumber(lo0) &&
            isfinite(hi0->valuedouble) && isfinite(lo0->valuedouble) &&
            hi0->valuedouble >= -60 && hi0->valuedouble <= 60 &&
            lo0->valuedouble >= -60 && lo0->valuedouble <= 60 &&
            hi0->valuedouble >= lo0->valuedouble;
        bool rainy = cJSON_IsNumber(rain0) && isfinite(rain0->valuedouble) &&
            rain0->valuedouble >= 0 && rain0->valuedouble <= 100;
        if (hilo && rainy)
            snprintf(sub, sub_cap, "High %dC, low %dC, rain %d%% - Open-Meteo",
                     (int)lround(hi0->valuedouble), (int)lround(lo0->valuedouble),
                     (int)lround(rain0->valuedouble));
        else if (hilo)
            snprintf(sub, sub_cap, "High %dC, low %dC - Open-Meteo",
                     (int)lround(hi0->valuedouble), (int)lround(lo0->valuedouble));
        else if (rainy)
            snprintf(sub, sub_cap, "Rain chance %d%% - Open-Meteo",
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
        /* Band on the rounded value Harry sees: raw 50.4 used to
         * print "air 50 (moderate)" though 50 is the good band. */
        long aqi_r = lround(aqi);
        const char *band = aqi_r <= 50 ? "good" : aqi_r <= 100 ? "moderate" :
                           aqi_r <= 150 ? "unhealthy for some" :
                           aqi_r <= 200 ? "unhealthy" :
                           aqi_r <= 300 ? "very unhealthy" : "hazardous";
        if (!num_field(cur, "uv_index", &uv) || uv < 0 || uv > 20) uv = -1;
        if (uv >= 0)
            snprintf(body, body_cap, "Vancouver air %d (%s). PM2.5 %d, UV %d.",
                     (int)lround(aqi), band, (int)lround(pm), (int)lround(uv));
        else
            snprintf(body, body_cap, "Vancouver air %d (%s). PM2.5 %d.",
                     (int)lround(aqi), band, (int)lround(pm));
        char date[11], at[16];
        if (weather_stamp(cur, date, at))
            snprintf(sub, sub_cap, "US AQI, Open-Meteo model, %s", at);
        else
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
    /* Frankfurter v2 /rates: [{"date":..,"base":"CAD","quote":"USD","rate":..}]
     * Scan for the CAD/USD row: another pair listed first must not
     * fail (or worse, be taken as) the loonie rate. */
    const cJSON *row = NULL;
    double rate = 0;
    if (cJSON_IsArray(root)) {
        const cJSON *cand;
        cJSON_ArrayForEach(cand, root) {
            const cJSON *base =
                cJSON_GetObjectItemCaseSensitive(cand, "base");
            const cJSON *quote =
                cJSON_GetObjectItemCaseSensitive(cand, "quote");
            double r = 0;
            if (cJSON_IsString(base) &&
                strcmp(base->valuestring, "CAD") == 0 &&
                cJSON_IsString(quote) &&
                strcmp(quote->valuestring, "USD") == 0 &&
                num_field(cand, "rate", &r) && r > 0.1 && r < 10) {
                row = cand;
                rate = r;
                break;
            }
        }
    }
    const cJSON *date = row ? cJSON_GetObjectItemCaseSensitive(row, "date") : NULL;
    bool ok = row != NULL;
    if (ok) {
        snprintf(body, body_cap, "CAD/USD %.4f. One loonie buys %.1f US cents.",
                 rate, rate * 100.0);
        const char *ds = cJSON_IsString(date) ? date->valuestring : NULL;
        bool date_ok = ds && strlen(ds) == 10 && ds[4] == '-' && ds[7] == '-';
        if (date_ok)
            for (int i = 0; i < 10; i++)
                if (i != 4 && i != 7 && (ds[i] < '0' || ds[i] > '9'))
                    date_ok = false;
        if (date_ok) {
            int yr = (ds[0] - '0') * 1000 + (ds[1] - '0') * 100 +
                     (ds[2] - '0') * 10 + ds[3] - '0';
            int mo = (ds[5] - '0') * 10 + ds[6] - '0';
            int dy = (ds[8] - '0') * 10 + ds[9] - '0';
            static const int mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
            int dmax = (mo >= 1 && mo <= 12) ? mdays[mo - 1] : 0;
            if (mo == 2 && yr % 4 == 0 && (yr % 100 != 0 || yr % 400 == 0))
                dmax = 29;
            date_ok = yr >= 2020 && yr <= 2100 && dy >= 1 && dy <= dmax;
        }
        if (date_ok)
            snprintf(sub, sub_cap, "Reference rate %.10s - Frankfurter", ds);
        else
            snprintf(sub, sub_cap, "Daily reference rate - Frankfurter");
    }
    cJSON_Delete(root);
    return ok;
}


/* Copy src into dst, collapsing whitespace and dropping control /
 * non-ASCII bytes (card fonts are Latin-1-ish; provider text is
 * UTF-8). Truncates with "..." when it does not fit. */
static void card_text(char *dst, size_t cap, const char *src)
{
    if (!dst || cap < 8) return;
    dst[0] = '\0';
    if (!src) return;
    size_t o = 0;
    bool space = true;   /* also trims leading space */
    for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
        unsigned char c = *p;
        if (c >= 0x80) {
            /* Transliterate common Latin-1 / punctuation instead of
             * dropping letters ("Montreal" kept its e, smart quotes
             * become plain ones); other UTF-8 is skipped whole. */
            char rep = 0;
            if (c == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) {
                int cp = 0xC0 + (p[1] & 0x3F);   /* U+00C0..U+00FF */
                if ((cp >= 0xC0 && cp <= 0xC6) ||
                    (cp >= 0xE0 && cp <= 0xE6)) rep = 'a';
                else if (cp == 0xC7 || cp == 0xE7) rep = 'c';
                else if ((cp >= 0xC8 && cp <= 0xCB) ||
                         (cp >= 0xE8 && cp <= 0xEB)) rep = 'e';
                else if ((cp >= 0xCC && cp <= 0xCF) ||
                         (cp >= 0xEC && cp <= 0xEF)) rep = 'i';
                else if (cp == 0xD1 || cp == 0xF1) rep = 'n';
                else if ((cp >= 0xD2 && cp <= 0xD6) || cp == 0xD8 ||
                         (cp >= 0xF2 && cp <= 0xF6) || cp == 0xF8) rep = 'o';
                else if ((cp >= 0xD9 && cp <= 0xDC) ||
                         (cp >= 0xF9 && cp <= 0xFC)) rep = 'u';
                else if (cp == 0xDD || cp == 0xFD || cp == 0xFF) rep = 'y';
                else if (cp == 0xDF) rep = 's';
                p++;
            } else if (c == 0xC2 && p[1] >= 0xA0 && p[1] <= 0xBF) {
                /* NBSP must stay a space or words glue together
                 * ("10 km" -> "10km"); degree/middot likewise. */
                if (p[1] == 0xA0 || p[1] == 0xB0) rep = ' ';
                else if (p[1] == 0xAB || p[1] == 0xBB) rep = '"';
                else if (p[1] == 0xB7) rep = '.';
                p++;
            } else if (c == 0xE2 && p[1] == 0x80 && p[2]) {
                if (p[2] == 0x98 || p[2] == 0x99) rep = '\'';
                else if (p[2] == 0x9C || p[2] == 0x9D) rep = '"';
                else if (p[2] == 0x93 || p[2] == 0x94) rep = '-';
                else if (p[2] == 0xA6) rep = '.';
                p += 2;
            } else {
                while ((p[1] & 0xC0) == 0x80) p++;
            }
            if (!rep) continue;
            c = (unsigned char)rep;
        }
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c < 0x20 || c == 0x7f) continue;
        if (c == ' ' && space) continue;
        space = c == ' ';
        if (o + 5 >= cap) {                   /* room for "..." + NUL */
            if (o >= 3) memcpy(dst + o - 0, "...", 4);
            else memcpy(dst, "...", 4);
            return;
        }
        dst[o++] = (char)c;
        dst[o] = '\0';
    }
    while (o && dst[o - 1] == ' ') dst[--o] = '\0';
}

static const char *str_field(const cJSON *obj, const char *key)
{
    const cJSON *v = obj ? cJSON_GetObjectItemCaseSensitive(obj, key) : NULL;
    return cJSON_IsString(v) && v->valuestring[0] ? v->valuestring : NULL;
}

bool picco_api_parse_alerts(const char *json, char *body, size_t body_cap,
                            char *sub, size_t sub_cap)
{
    if (!json || !body || !sub || body_cap < 32 || sub_cap < 16) return false;
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    const cJSON *feats = cJSON_GetObjectItemCaseSensitive(root, "features");
    bool ok = cJSON_IsArray(feats);
    /* Truncated page (more matched than returned): an ended-only
     * page is inconclusive, never an all-clear. */
    bool truncated = false;
    if (ok) {
        const cJSON *nm = cJSON_GetObjectItemCaseSensitive(
            root, "numberMatched");
        if (cJSON_IsNumber(nm) &&
            nm->valuedouble > cJSON_GetArraySize(feats))
            truncated = true;
    }
    if (ok && cJSON_GetArraySize(feats) == 0 && !truncated) {
        snprintf(body, body_cap, "No weather alerts for Metro Vancouver.");
        snprintf(sub, sub_cap, "Environment Canada");
    } else if (ok) {
        /* Most severe usable feature wins: a statement listed
         * first must not hide the warning behind it, and one
         * malformed feature must not hide either. */
        ok = false;
        int best_score = -1;  /* severity*2 + home-area tie-break */
        bool any_ended = false;  /* named but ended: evidence of none */
        bool any_unusable = false; /* nameless/unreadable: not evidence */
        int usable = 0;          /* distinct active alerts, for "(+more)" */
        char first_name[128] = "";
        char best_body[192] = "", best_type[32] = "";
        const cJSON *feat;
        cJSON_ArrayForEach(feat, feats) {
            const cJSON *props =
                cJSON_GetObjectItemCaseSensitive(feat, "properties");
            const char *name = str_field(props, "alert_name_en");
            if (!name) { any_unusable = true; continue; }
            /* The collection keeps ended alerts (status_en
             * "ended"): one listed first read as a live warning
             * on the lock card, and ate a limit=3 slot. */
            const char *status = str_field(props, "status_en");
            if (status) {
                char sclean[32];
                card_text(sclean, sizeof(sclean), status);
                for (char *q = sclean; *q; q++)
                    if (*q >= 'A' && *q <= 'Z') *q = (char)(*q + 32);
                if (strcmp(sclean, "ended") == 0 ||
                    strcmp(sclean, "cancelled") == 0 ||
                    strcmp(sclean, "canceled") == 0 ||
                    strcmp(sclean, "expired") == 0) {
                    any_ended = true;
                    continue;
                }
            }
            char clean[128];
            card_text(clean, sizeof(clean), name);
            if (!clean[0]) { any_unusable = true; continue; }
            /* Same alert issued for several areas counts once:
             * only "is there a second distinct alert" matters
             * for the "(+more nearby)" label. */
            if (!first_name[0]) {
                snprintf(first_name, sizeof(first_name), "%s", clean);
                usable = 1;
            } else if (strcmp(first_name, clean) != 0) {
                usable = 2;
            }
            const char *area = str_field(props, "feature_name_en");
            const char *type = str_field(props, "alert_type");
            char aclean[64] = {0}, tclean[32] = {0};
            if (area) card_text(aclean, sizeof(aclean), area);
            if (type) card_text(tclean, sizeof(tclean), type);
            /* Severity from a known type; an unknown/missing
             * type falls back to the name itself (a generic
             * type must not bury a "wind warning" at score 0
             * under an earlier statement). */
            char tlow[32];
            snprintf(tlow, sizeof(tlow), "%s", tclean);
            for (char *q = tlow; *q; q++)
                if (*q >= 'A' && *q <= 'Z') *q = (char)(*q + 32);
            bool known_type = strcmp(tlow, "warning") == 0 ||
                              strcmp(tlow, "watch") == 0 ||
                              strcmp(tlow, "advisory") == 0 ||
                              strcmp(tlow, "statement") == 0;
            const char *sev = known_type ? tclean : clean;
            int score = 0;
            for (const char *s = sev; *s; s++) {
                char w[10];
                size_t wi = 0;
                while (s[wi] && wi < sizeof(w) - 1) {
                    char ch = s[wi];
                    w[wi++] = (char)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
                }
                w[wi] = '\0';
                if (strncmp(w, "warning", 7) == 0) score = 3;
                else if (score < 2 && strncmp(w, "watch", 5) == 0) score = 2;
                else if (score < 1 && strncmp(w, "advisory", 8) == 0) score = 1;
                if (score == 3) break;
            }
            /* Equal severity: Harry's own area wins over feed
             * order (the same wind warning for Surrey/Langley
             * listed first hid the Richmond one). Severity still
             * dominates: a warning elsewhere beats a home
             * statement. */
            int rank = score * 2;
            for (const char *s = aclean; *s; s++) {
                char w[9];
                size_t wi = 0;
                while (s[wi] && wi < sizeof(w) - 1) {
                    char ch = s[wi];
                    w[wi++] = (char)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
                }
                w[wi] = '\0';
                if (strncmp(w, "richmond", 8) == 0) { rank++; break; }
            }
            if (rank <= best_score) continue;
            best_score = rank;
            if (aclean[0])
                snprintf(best_body, sizeof(best_body), "%.90s - %.60s",
                         clean, aclean);
            else
                snprintf(best_body, sizeof(best_body), "%.150s", clean);
            snprintf(best_type, sizeof(best_type), "%s", tclean);
            ok = true;
        }
        if (ok) {
            snprintf(body, body_cap, "%s", best_body);
            snprintf(sub, sub_cap, "Environment Canada %.20s%s",
                     best_type[0] ? best_type : "alert",
                     usable > 1 ? " (+more nearby)" : "");
        } else {
            /* Features existed but every named one had ended:
             * that is "no alerts", not a parse failure that keeps
             * yesterday's warning cached as current. A name that
             * merely cleans to nothing (whitespace, CJK-only) is
             * not evidence of none: that stays a failure, so the
             * old cache survives instead of an all-clear. */
            if (any_ended && !any_unusable && !truncated) {
                snprintf(body, body_cap,
                         "No weather alerts for Metro Vancouver.");
                snprintf(sub, sub_cap, "Environment Canada");
                ok = true;
            }
        }
    }
    cJSON_Delete(root);
    return ok;
}

bool picco_api_parse_lemmy(const char *json, char *body, size_t body_cap,
                           char *sub, size_t sub_cap)
{
    if (!json || !body || !sub || body_cap < 32 || sub_cap < 16) return false;
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    const cJSON *posts = cJSON_GetObjectItemCaseSensitive(root, "posts");
    /* First post whose title survives card_text wins: a CJK-only
     * or malformed top post must not freeze the card on its old
     * cache when the reply carries more posts. */
    const cJSON *p0 = NULL;
    bool ok = false;
    if (cJSON_IsArray(posts)) {
        const cJSON *cand;
        cJSON_ArrayForEach(cand, posts) {
            const cJSON *post =
                cJSON_GetObjectItemCaseSensitive(cand, "post");
            /* A deleted/removed top post is not AskLemmy's top
             * post any more, however hot it was. */
            if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(
                    post, "deleted")) ||
                cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(
                    post, "removed")))
                continue;
            const char *name = str_field(post, "name");
            if (!name) continue;
            card_text(body, body_cap, name);
            if (!body[0]) continue;
            p0 = cand;
            ok = true;
            break;
        }
    }
    if (ok) {
        const cJSON *counts = cJSON_GetObjectItemCaseSensitive(p0, "counts");
        double score = 0, comments = 0;
        if (num_field(counts, "score", &score) &&
            num_field(counts, "comments", &comments) &&
            score > -100000000 && score < 100000000 &&
            comments >= 0 && comments < 100000000)
            snprintf(sub, sub_cap, "AskLemmy - %d point%s, %d comment%s",
                     (int)score, (int)score == 1 ? "" : "s",
                     (int)comments, (int)comments == 1 ? "" : "s");
        else
            snprintf(sub, sub_cap, "AskLemmy, lemmy.world");
        ok = body[0] != '\0';
    }
    cJSON_Delete(root);
    return ok;
}

bool picco_api_parse_wiki(const char *json, char *body, size_t body_cap,
                          char *sub, size_t sub_cap)
{
    if (!json || !body || !sub || body_cap < 32 || sub_cap < 16) return false;
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    const char *title = str_field(root, "title");
    const char *extract = str_field(root, "extract");
    if (!extract) extract = str_field(root, "description");
    bool ok = title && extract;
    if (ok) {
        char t[64], e[160];
        card_text(t, sizeof(t), title);
        card_text(e, sizeof(e), extract);
        snprintf(body, body_cap, "%.60s: %.120s", t, e);
        snprintf(sub, sub_cap, "Wikipedia, random article");
        ok = t[0] && e[0];
    }
    cJSON_Delete(root);
    return ok;
}

/* First <tag>...</tag> content after `from`, CDATA unwrapped. */
static bool xml_tag_text(const char *from, const char *tag,
                         char *out, size_t cap)
{
    char open[24], close[24];
    snprintf(open, sizeof(open), "<%.16s>", tag);
    snprintf(close, sizeof(close), "</%.16s>", tag);
    const char *a = from ? strstr(from, open) : NULL;
    if (!a) return false;
    a += strlen(open);
    const char *b = strstr(a, close);
    if (!b || b == a) return false;
    size_t n = (size_t)(b - a);
    if (n >= cap) n = cap - 1;
    memcpy(out, a, n);
    out[n] = '\0';
    /* CDATA, possibly after whitespace ("<title>\n<![CDATA[..]]>"):
     * unwrapped only when nothing but blanks precede it, else the
     * stripper would swallow the whole section as one tag. */
    const char *cd = strstr(out, "<![CDATA[");
    if (cd) {
        bool blanks = true;
        for (const char *p = out; p < cd; p++)
            if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
                blanks = false;
        if (blanks) {
            memmove(out, cd + 9, strlen(cd + 9) + 1);
            char *end = strstr(out, "]]>");
            if (end) *end = '\0';
        }
    }
    return out[0] != '\0';
}

/* One HTML entity body (between & and ;) as a card character.
 * APOD text is full of &#8217; / &mdash; / &nbsp; - undecoded,
 * they printed literally on the card. Unknown entities become a
 * space, never literal "&foo;" text and never glued words. */
static char entity_char(const char *e, size_t n)
{
    static const struct { const char *name; char ch; } NAMED[] = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'},
        {"apos", '\''}, {"nbsp", ' '}, {"mdash", '-'}, {"ndash", '-'},
        {"hellip", '.'}, {"rsquo", '\''}, {"lsquo", '\''},
        {"rdquo", '"'}, {"ldquo", '"'}, {"deg", ' '}, {"middot", '.'},
        {"bull", '.'}, {"laquo", '"'}, {"raquo", '"'}, {"times", 'x'},
        {"divide", '/'}, {"eacute", 'e'}, {"egrave", 'e'},
        {"agrave", 'a'}, {"ccedil", 'c'}, {"ntilde", 'n'},
        {"ouml", 'o'}, {"uuml", 'u'}, {"auml", 'a'}, {"copy", ' '},
        {"reg", ' '}, {"trade", ' '}, {"minus", '-'},
    };
    if (n && e[0] == '#') {
        long cp = 0;
        bool any = false;
        size_t i = 1;
        int base = 10;
        if (i < n && (e[i] == 'x' || e[i] == 'X')) { base = 16; i++; }
        for (; i < n; i++) {
            int d = e[i] >= '0' && e[i] <= '9' ? e[i] - '0' :
                    base == 16 && e[i] >= 'a' && e[i] <= 'f' ? e[i] - 'a' + 10 :
                    base == 16 && e[i] >= 'A' && e[i] <= 'F' ? e[i] - 'A' + 10 : -1;
            if (d < 0) return ' ';
            cp = cp * base + d;
            if (cp > 0x10FFFF) return ' ';
            any = true;
        }
        if (!any) return ' ';
        if (cp >= 32 && cp < 127) return (char)cp;
        if (cp == 8216 || cp == 8217) return '\'';
        if (cp == 8220 || cp == 8221) return '"';
        if (cp == 8211 || cp == 8212 || cp == 8722) return '-';
        if (cp == 8230) return '.';
        if (cp >= 192 && cp <= 255) {   /* Latin-1 letters, base form */
            if (cp <= 198 || (cp >= 224 && cp <= 230)) return 'a';
            if (cp == 199 || cp == 231) return 'c';
            if (cp <= 203 || (cp >= 232 && cp <= 235)) return 'e';
            if (cp <= 207 || (cp >= 236 && cp <= 239)) return 'i';
            if (cp == 209 || cp == 241) return 'n';
            if (cp <= 216 || (cp >= 242 && cp <= 248)) return 'o';
            if (cp <= 220 || (cp >= 249 && cp <= 252)) return 'u';
            if (cp == 221 || cp == 253 || cp == 255) return 'y';
        }
        return ' ';
    }
    for (size_t i = 0; i < sizeof(NAMED) / sizeof(NAMED[0]); i++)
        if (strlen(NAMED[i].name) == n &&
            strncmp(e, NAMED[i].name, n) == 0)
            return NAMED[i].ch;
    return ' ';
}

/* Strip HTML tags + entities, in place-ish via dst. */
static void strip_html_text(char *dst, size_t cap, const char *src)
{
    char raw[512];
    size_t o = 0;
    bool in_tag = false;
    for (const char *p = src; *p && o + 1 < sizeof(raw); p++) {
        if (*p == '<') { in_tag = true; continue; }
        if (*p == '>') { in_tag = false; raw[o++] = ' '; continue; }
        if (in_tag) continue;
        if (*p == '&') {
            /* Entity: & + 2..10 alnum/# + ; - "R&D" and "AT&T;"
             * are text, not entities, and stay literal. */
            size_t n = 0;
            while (n < 11 && p[1 + n] &&
                   ((p[1 + n] >= 'a' && p[1 + n] <= 'z') ||
                    (p[1 + n] >= 'A' && p[1 + n] <= 'Z') ||
                    (p[1 + n] >= '0' && p[1 + n] <= '9') ||
                    p[1 + n] == '#'))
                n++;
            if (n >= 2 && p[1 + n] == ';') {
                raw[o++] = entity_char(p + 1, n);
                p += n + 1;
                continue;
            }
        }
        raw[o++] = *p;
    }
    raw[o] = '\0';
    card_text(dst, cap, raw);
}

bool picco_api_parse_nasa(const char *xml, char *body, size_t body_cap,
                          char *sub, size_t sub_cap)
{
    if (!xml || !body || !sub || body_cap < 32 || sub_cap < 16) return false;
    const char *item = strstr(xml, "<item>");
    if (!item) item = strstr(xml, "<item ");
    if (!item) return false;
    char title[160], desc[512];
    if (!xml_tag_text(item, "title", title, sizeof(title))) return false;
    char t[96];
    strip_html_text(t, sizeof(t), title);
    if (!t[0]) return false;
    if (xml_tag_text(item, "description", desc, sizeof(desc))) {
        char d[160];
        strip_html_text(d, sizeof(d), desc);
        if (d[0]) snprintf(body, body_cap, "%.80s - %.100s", t, d);
        else snprintf(body, body_cap, "%.150s", t);
    } else {
        snprintf(body, body_cap, "%.150s", t);
    }
    snprintf(sub, sub_cap, "NASA picture of the day");
    return true;
}

bool picco_api_parse_tide_station(const char *json, char *id, size_t id_cap)
{
    if (!json || !id || id_cap < 16) return false;
    id[0] = '\0';
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    /* Scan for the Vancouver row: a reply listing another
     * station first must not fail (or worse, be taken) whole.
     * An exact code match anywhere beats a codeless row listed
     * before it; codeless is only a fallback (the query already
     * asked for code=07735, so a lone codeless row is it). */
    const cJSON *row = root;
    if (cJSON_IsArray(root)) {
        row = NULL;
        const cJSON *fallback = NULL;
        const cJSON *cand;
        cJSON_ArrayForEach(cand, root) {
            const char *cc = str_field(cand, "code");
            if (cc && strcmp(cc, "07735") == 0) { row = cand; break; }
            if (!cc && !fallback) fallback = cand;
        }
        if (!row) row = fallback;
    }
    const char *v = str_field(row, "id");
    const char *code = str_field(row, "code");
    bool ok = v && strlen(v) < id_cap && strlen(v) >= 8 &&
              (!code || strcmp(code, "07735") == 0);
    bool hex = false;
    if (ok) {
        for (const char *p = v; *p; p++) {
            if ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') ||
                (*p >= 'A' && *p <= 'F')) hex = true;
            else if (*p != '-') ok = false;
        }
        ok = ok && hex;   /* "--------" is not a station id */
    }
    if (ok) snprintf(id, id_cap, "%s", v);
    cJSON_Delete(root);
    return ok;
}

/* "2026-12-18T13:33:00Z" -> epoch (UTC, no TZ database needed). */
static bool iso_utc_epoch(const char *s, int64_t *out)
{
    int y, mo, d, h, mi, sec = 0;
    /* Strict digit positions: sscanf %d on a 20-digit year is UB,
     * and "2026-2-3T4:5" is not the feed's shape. */
    if (!s || strlen(s) < 16 || s[4] != '-' || s[7] != '-' ||
        s[10] != 'T' || s[13] != ':')
        return false;
    for (int i = 0; i < 16; i++) {
        if (i == 4 || i == 7 || i == 10 || i == 13) continue;
        if (s[i] < '0' || s[i] > '9') return false;
    }
    y = (s[0]-'0')*1000 + (s[1]-'0')*100 + (s[2]-'0')*10 + s[3]-'0';
    mo = (s[5]-'0')*10 + s[6]-'0';
    d = (s[8]-'0')*10 + s[9]-'0';
    h = (s[11]-'0')*10 + s[12]-'0';
    mi = (s[14]-'0')*10 + s[15]-'0';
    const char *suf = s + 16;
    if (s[16] == ':') {
        if (s[17] < '0' || s[17] > '9' || s[18] < '0' || s[18] > '9')
            return false;
        sec = (s[17]-'0')*10 + s[18]-'0';
        suf = s + 19;
    }
    /* Suffix: optional fractional seconds, then Z or a numeric
     * offset. The offset must be applied, not ignored: a
     * "-08:00" hilo time read as UTC is 8 hours wrong. */
    int64_t offset_s = 0;
    if (*suf == '.') {
        suf++;
        if (*suf < '0' || *suf > '9') return false;
        while (*suf >= '0' && *suf <= '9') suf++;
    }
    if (*suf == 'Z') {
        suf++;
    } else if (*suf == '+' || *suf == '-') {
        int sign = *suf++ == '-' ? -1 : 1;
        if (suf[0] < '0' || suf[0] > '9' || suf[1] < '0' || suf[1] > '9')
            return false;
        int oh = (suf[0]-'0')*10 + suf[1]-'0';
        suf += 2;
        int om = 0;
        bool colon = *suf == ':';
        if (colon) suf++;
        if (colon && !*suf) return false;
        if (*suf) {
            if (suf[0] < '0' || suf[0] > '9' || suf[1] < '0' || suf[1] > '9')
                return false;
            om = (suf[0]-'0')*10 + suf[1]-'0';
            suf += 2;
        }
        if (oh > 14 || om > 59 || (oh == 14 && om > 0)) return false;
        offset_s = sign * (oh * 3600LL + om * 60LL);
    }
    if (*suf != '\0') return false;
    static const int mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int dmax = (mo >= 1 && mo <= 12) ? mdays[mo - 1] : 0;
    if (mo == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) dmax = 29;
    if (y < 2020 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > dmax ||
        h < 0 || h > 23 || mi < 0 || mi > 59 || sec < 0 || sec > 60)
        return false;
    int64_t days = 0;
    for (int yy = 1970; yy < y; yy++)
        days += (yy % 4 == 0 && (yy % 100 != 0 || yy % 400 == 0)) ? 366 : 365;
    for (int mm = 1; mm < mo; mm++) {
        days += mdays[mm - 1];
        if (mm == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) days += 1;
    }
    days += d - 1;
    *out = days * 86400 + h * 3600 + mi * 60 + sec - offset_s;
    return true;
}

bool picco_api_parse_tides(const char *json, int64_t now_epoch,
                           char *body, size_t body_cap,
                           char *sub, size_t sub_cap)
{
    if (!json || !body || !sub || body_cap < 32 || sub_cap < 16 ||
        now_epoch < 1700000000LL)
        return false;
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    bool ok = false;
    if (cJSON_IsArray(root)) {
        /* Collect up to 8 future hilo points, in feed order. */
        int64_t when[8];
        double val[8];
        int n = 0;
        const cJSON *row;
        cJSON_ArrayForEach(row, root) {
            const char *date = str_field(row, "eventDate");
            double v = 0;
            int64_t ep = 0;
            if (!date || !num_field(row, "value", &v) ||
                v < -2 || v > 20 || !iso_utc_epoch(date, &ep))
                continue;
            if (ep < now_epoch - 1800) continue;   /* just past: skip */
            bool dup = false;
            for (int k = 0; k < n; k++) if (when[k] == ep) dup = true;
            if (dup) continue;   /* same hilo point twice is one tide */
            /* Keep the 8 earliest, sorted: feed order is not a
             * promise, and "next tide" must be the soonest one. */
            int at = n;
            while (at > 0 && when[at - 1] > ep) at--;
            if (at < 8 && (n < 8 || at < n)) {
                int top = n < 8 ? n : 7;
                for (int j = top; j > at; j--) {
                    when[j] = when[j - 1];
                    val[j] = val[j - 1];
                }
                when[at] = ep;
                val[at] = v;
                if (n < 8) n++;
            }
        }
        if (n >= 2) {
            /* High vs low by neighbour comparison (hilo alternates). */
            bool first_high = val[0] > val[1];
            int64_t in1 = when[0] - now_epoch;
            int64_t in2 = when[1] - now_epoch;
            snprintf(body, body_cap,
                     "Vancouver: %s tide %.1fm %s, then %s %.1fm %s.",
                     first_high ? "high" : "low",
                     val[0] > -0.05 && val[0] < 0 ? 0.0 : val[0],
                     in1 <= 1800 ? "about now" : "coming up",
                     first_high ? "low" : "high",
                     val[1] > -0.05 && val[1] < 0 ? 0.0 : val[1],
                     in2 <= 1800 ? "about now" : "after that");
            /* Relative hours in sub: no timezone conversion to get wrong. */
            snprintf(sub, sub_cap, "CHS station 07735 - next in ~%dh, then ~%dh",
                     (int)((in1 + 1800) / 3600 < 0 ? 0 : (in1 + 1800) / 3600),
                     (int)((in2 + 1800) / 3600 < 0 ? 0 : (in2 + 1800) / 3600));
            ok = true;
        }
    }
    cJSON_Delete(root);
    return ok;
}

bool picco_api_parse_cache(const char *text, int64_t *epoch,
                           char *body, size_t body_cap,
                           char *sub, size_t sub_cap)
{
    if (!text || !epoch || !body || !sub || body_cap < 8 || sub_cap < 8) return false;
    if (text[0] < '0' || text[0] > '9') return false;
    char *end = NULL;
    long long ep = strtoll(text, &end, 10);
    if (end && *end == '\r') end++;   /* CRLF cache file */
    if (end == text || !end || *end != '\n' || ep < 1700000000LL ||
        ep > 4102444800LL) return false;
    const char *b = end + 1;
    const char *nl = strchr(b, '\n');
    if (!nl || nl == b) return false;
    size_t blen = (size_t)(nl - b);
    if (blen && b[blen - 1] == '\r') blen--;   /* CRLF cache file */
    if (!blen) return false;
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
    if (now < 1700000000LL || epoch < 1700000000LL ||
        epoch > now + 300) {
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

bool picco_api_parse_stocks(const char *text, int64_t now_epoch)
{
    if (!text) return false;
    int good = 0;
    bool seen[PICCO_STOCK_COUNT] = {0};
    const char *p = text;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB &&
        (unsigned char)p[2] == 0xBF)
        p += 3;   /* BOM: reader skips it, validator must too */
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
                /* Plain decimal only: strtod also eats hex floats
                 * ("0x10") and exponents GOOGLEFINANCE never sends. */
                bool price_ok = end == c2 && c1[1] >= '0' && c1[1] <= '9';
                int dots = 0;
                for (char *q = c1 + 1; q < c2; q++) {
                    if (*q == '.') dots++;
                    else if (!(*q >= '0' && *q <= '9')) price_ok = false;
                }
                /* "300." / "1.2.3": the game reader drops these,
                 * so they must not count as good lines here. */
                if (dots > 1 || c2[-1] == '.') price_ok = false;
                long long epoch = strtoll(c2 + 1, &end, 10);
                /* Optional day-change 4th field; junk tail
                 * still rejects the line. Recency: a week-old
                 * sheet must not pass as live quotes. */
                bool tail_ok = *end == '\0' ||
                    (*end == '\r' && end[1] == '\0');
                if (*end == ',') {
                    char *e2 = NULL;
                    double chg = strtod(end + 1, &e2);
                    tail_ok = e2 > end + 1 && chg > -100000.0 &&
                        chg < 100000.0 &&
                        (*e2 == '\0' ||
                         (*e2 == '\r' && e2[1] == '\0'));
                }
                bool epoch_ok = c2[1] >= '0' && c2[1] <= '9' &&
                    end > c2 + 1 && epoch <= 4102444800LL &&
                    epoch >= 1700000000LL &&
                    !(now_epoch >= 1700000000LL &&
                      (epoch > now_epoch + 300 ||
                       epoch < now_epoch - 7 * 86400)) &&
                    tail_ok;
                /* Only symbols the game holds count: four sane
                 * lines for tickers it ignores used to pass here,
                 * replace a good cache, and leave starter prices
                 * labelled fresh for an hour. */
                char symbuf[9];
                size_t symlen = (size_t)(c1 - line);
                memcpy(symbuf, line, symlen);
                symbuf[symlen] = '\0';
                int sym_idx = picco_stocks_index(symbuf);
                if (sym_idx >= 0 && price_ok && epoch_ok &&
                    price >= 0.01 && price < 100000.0 &&
                    !seen[sym_idx]) {
                    /* Unique symbols only, by index: 4 copies of
                     * AAPL (or aapl+AAPL, which the reader folds
                     * to one) must not replace a full cache with
                     * a fewer-symbol one. */
                    seen[sym_idx] = true;
                    good++;
                }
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
        /* No daily=time: time is not a daily variable (the daily
         * object always carries its time array); asking for it
         * made Open-Meteo answer HTTP 400, so the lock weather
         * card never refreshed. */
        "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max"
        "&timezone=America%2FVancouver&forecast_days=2",
        3600, picco_api_parse_weather,
    },
    [PICCO_API_AIR] = {
        "/sdcard/.picco_state/card-air.txt",
        "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=49.28&longitude=-123.12"
        "&current=us_aqi,pm2_5,uv_index&timezone=America%2FVancouver",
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
    [PICCO_API_ALERTS] = {
        "/sdcard/.picco_state/card-alerts.txt",
        /* Metro Vancouver bbox; limit 10 (ended alerts eat slots;
         * polygons are fat,
         * an oversize reply just keeps the old cache). */
        "https://api.weather.gc.ca/collections/weather-alerts/items"
        "?bbox=-123.4,49.0,-122.8,49.4&limit=10&f=json",
        3600, picco_api_parse_alerts,
    },
    [PICCO_API_LEMMY] = {
        "/sdcard/.picco_state/card-lemmy.txt",
        /* limit=3, not 1: the parser skips an unusable (CJK-only)
         * top post for the next clean one, which a limit=1 reply
         * never carried. */
        "https://lemmy.world/api/v3/post/list"
        "?community_name=asklemmy&sort=Hot&limit=3",
        6 * 3600, picco_api_parse_lemmy,
    },
    [PICCO_API_WIKI] = {
        "/sdcard/.picco_state/card-wiki.txt",
        "https://en.wikipedia.org/api/rest_v1/page/random/summary",
        24 * 3600, picco_api_parse_wiki,
    },
    [PICCO_API_NASA] = {
        "/sdcard/.picco_state/card-nasa.txt",
        "https://apod.nasa.gov/apod.rss",
        24 * 3600, picco_api_parse_nasa,
    },
    [PICCO_API_TIDES] = {
        "/sdcard/.picco_state/card-tides.txt",
        NULL,   /* two-step IWLS fetch in fetch_task */
        6 * 3600, NULL,
    },
};

#define API_JSON_MAX 32768   /* Lemmy/APOD/alerts are fat; PSRAM */

static _Atomic bool s_busy;
/* Hung-worker abandonment (store pattern): gen + start stamp;
 * late worker writes/backoff/finish are gen-guarded. */
static _Atomic uint32_t s_gen;
static _Atomic int64_t s_started_us;
static bool gen_current(uint32_t gen)
{
    return atomic_load(&s_gen) == gen;
}
static const char *const CARD_NAMES[PICCO_API_COUNT] = {
    "weather", "air", "markets", "stocks", "alerts",
    "lemmy", "wiki", "nasa", "tides",
};
/* Per-source failure backoff (f601ee1: wiki/nasa failed every run
 * with no name/reason and retried at the next 10-min tick forever,
 * each retry a TLS stack against DMA). 5m -> 15m -> 1h cap. */
static int s_fail_streak[PICCO_API_COUNT];
static int64_t s_next_try_us[PICCO_API_COUNT];
static int s_last_http_code;
static size_t s_last_bytes;
static void card_result(uint32_t gen, int i, bool ok, const char *why)
{
    if (!gen_current(gen)) return;  /* successor owns backoff state */
    if (ok) {
        s_fail_streak[i] = 0;
        s_next_try_us[i] = 0;
        ESP_LOGI(TAG, "card %s: cached", CARD_NAMES[i]);
        return;
    }
    int streak = ++s_fail_streak[i];
    int backoff_s = streak <= 1 ? 300 : streak == 2 ? 900 : 3600;
    s_next_try_us[i] = esp_timer_get_time() + (int64_t)backoff_s * 1000000LL;
    ESP_LOGW(TAG, "card %s failed (%s http=%d bytes=%u streak=%d): "
             "keeping cache, retry in %ds",
             CARD_NAMES[i], why, s_last_http_code,
             (unsigned)s_last_bytes, streak, backoff_s);
}

/* Crash mid-swap parks the only cache copy in .bak: read it
 * instead of losing the card / treating it as missing-stale.
 * A corrupt canonical falls through to the .bak too. */
static bool cache_epoch_one(const char *path, int64_t *epoch)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char head[32];
    size_t got = fread(head, 1, sizeof(head) - 1, f);
    fclose(f);
    head[got] = '\0';
    char *end = NULL;
    long long ep = strtoll(head, &end, 10);
    /* Same shape parse_cache requires: "1700000000junk" is corrupt,
     * not fresh — else the card never refreshes. */
    if (end && *end == '\r') end++;
    if (end == head || !end || *end != '\n' || ep < 1700000000LL ||
        ep > 4102444800LL)
        return false;
    *epoch = (int64_t)ep;
    return true;
}

static bool cache_epoch(const char *path, int64_t *epoch)
{
    if (cache_epoch_one(path, epoch)) return true;
    char bak[128];
    if (snprintf(bak, sizeof(bak), "%s.bak", path) >= (int)sizeof(bak))
        return false;
    return cache_epoch_one(bak, epoch);
}

static bool src_stale_idx(int idx, const api_src_t *src)
{
    if (esp_timer_get_time() < s_next_try_us[idx]) return false;  /* backoff */
    time_t now = time(NULL);
    if (now < 1700000000) return false;   /* clock unset: don't churn */
    if (!src->url && !src->parse && src->path &&
        strstr(src->path, "stocks")) {   /* stocks.txt: by mtime */
        struct stat st;
        if (stat(src->path, &st) != 0) return true;
        if ((int64_t)st.st_mtime > (int64_t)now + 300) return true;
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
        if (src_stale_idx(i, &SOURCES[i])) return true;
    return false;
}

bool picco_apicards_busy(void) { return atomic_load(&s_busy); }

void picco_apicards_abandon_if_hung(void)
{
    if (!picco_worker_hung(atomic_load(&s_busy), atomic_load(&s_started_us),
                           esp_timer_get_time()))
        return;
    ESP_LOGW(TAG, "cards worker hung >175s: abandoning");
    atomic_fetch_add(&s_gen, 1);
    picco_heavy_release(PICCO_HEAVY_CARDS);
    atomic_store(&s_busy, false);
}

bool picco_apicards_read(picco_api_kind_t kind, char *body, size_t body_cap,
                         char *sub, size_t sub_cap, int64_t *epoch_out)
{
    if (kind < 0 || kind >= PICCO_API_COUNT || kind == PICCO_API_STOCKS)
        return false;
    for (int attempt = 0; attempt < 2; attempt++) {
        char path[128];
        if (attempt == 0)
            snprintf(path, sizeof(path), "%s", SOURCES[kind].path);
        else if (snprintf(path, sizeof(path), "%s.bak",
                          SOURCES[kind].path) >= (int)sizeof(path))
            return false;
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        char text[384];
        size_t got = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
        text[got] = '\0';
        int64_t epoch = 0;
        if (!picco_api_parse_cache(text, &epoch, body, body_cap,
                                   sub, sub_cap))
            continue;   /* corrupt canonical: try the .bak */
        if (epoch_out) *epoch_out = epoch;
        return true;
    }
    return false;
}

/* One bounded GET into a PSRAM buffer. NULL on any failure.
 * The slice is the earlier of 30 s and the whole-task budget;
 * *budget_cut reports a failure caused by the task budget
 * truncating that slice (not the source's fault, so the caller
 * must not put the card into failure backoff for it). */
static char *fetch_json(const char *url, int64_t task_deadline_us,
                        bool *budget_cut)
{
    *budget_cut = false;
    int64_t slice_us = picco_http_deadline_in_ms(30000);
    bool truncated_slice = task_deadline_us < slice_us;
    int64_t deadline_us = truncated_slice ? task_deadline_us : slice_us;
    if (picco_http_deadline_expired(deadline_us)) {
        *budget_cut = truncated_slice;
        return NULL;
    }
    char *buf = (char *)heap_caps_calloc(1, API_JSON_MAX + 1,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return NULL;
    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .max_redirection_count = 5,
        .buffer_size = 8192,   /* header buffer, like briefing/store */
        .buffer_size_tx = 2048,  /* was default: HTTP_HEADER 20<47 on stocks */
        .user_agent = "Picco e-reader (personal device)",
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    size_t total = 0;
    bool ok = false;
    int code = c ? picco_http_open_follow_deadline(c, deadline_us) : -1;
    s_last_http_code = code;
    s_last_bytes = 0;
    if (code != 200)
        /* No URL in the log: the stocks URL carries the sync
         * token, and logs are auto-sent as diagnostics. The
         * card_result line names the source instead. */
        ESP_LOGW(TAG, "card fetch failed HTTP %d", code);
    if (c && code == 200) {
        int n = 0;
        ok = true;
        while (ok) {
            /* Check before the read too: open_follow may already
             * have spent the slice on redirect hops, and one more
             * read would add a full per-op timeout past it. */
            if (picco_http_deadline_expired(deadline_us)) {
                ok = false;
                break;
            }
            n = esp_http_client_read(c, buf + total,
                                     API_JSON_MAX - total);
            if (n <= 0) break;
            if (picco_http_deadline_expired(deadline_us)) {
                ok = false;
                break;
            }
            total += (size_t)n;
            if (total >= API_JSON_MAX) { ok = false; break; }   /* oversize: refuse whole */
        }
        if (n < 0 || total == 0) ok = false;
        /* Server closed mid-body: a truncated body that still
         * parses would cache a partial card as fresh. Chunked
         * responses report -1; is_complete tells a dropped
         * chunked stream from a finished one (briefing/store
         * already refuse the former). */
        int64_t clen = esp_http_client_get_content_length(c);
        if (ok && clen >= 0 && (int64_t)total != clen) ok = false;
        if (ok && clen < 0 && !esp_http_client_is_complete_data_received(c))
            ok = false;
    }
    if (c) esp_http_client_cleanup(c);
    s_last_bytes = total;
    if (!ok) {
        if (truncated_slice &&
            picco_http_deadline_expired(deadline_us))
            *budget_cut = true;
        free(buf);
        return NULL;
    }
    buf[total] = '\0';
    return buf;
}

/* Swap tmp over path via the shared helper: parks the old cache
 * at path.bak, restores it on failure, and never deletes a .bak
 * that is the only copy left (crash mid-swap) before the new
 * cache lands. */
static bool rename_over(const char *tmp, const char *path)
{
    char bak[140];
    snprintf(bak, sizeof(bak), "%.120s.bak", path);
    return picco_store_swap_in(tmp, path, bak);
}

static bool write_cache(uint32_t gen, const char *path, const char *body,
                        const char *sub)
{
    char tmp[128];
    snprintf(tmp, sizeof(tmp), "%.96s.part%u", path, (unsigned)gen);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    /* One line each, whatever a parser let through: a stray
     * newline would shift the cache format's lines. */
    char clean_body[192], clean_sub[80];
    snprintf(clean_body, sizeof(clean_body), "%.180s", body);
    snprintf(clean_sub, sizeof(clean_sub), "%.70s", sub);
    for (char *p = clean_body; *p; p++)
        if (*p == '\n' || *p == '\r') *p = ' ';
    for (char *p = clean_sub; *p; p++)
        if (*p == '\n' || *p == '\r') *p = ' ';
    /* The %.180s/%.70s cuts can split a UTF-8 sequence (degree
     * signs, CJK lemmy titles): drop a partial tail instead of
     * caching invalid bytes the renderer shows as tofu. */
    for (int k = 0; k < 2; k++) {
        char *s = k ? clean_sub : clean_body;
        size_t len = strlen(s), i = len;
        int cont = 0;
        while (i > 0 && cont < 3 &&
               ((unsigned char)s[i - 1] & 0xC0) == 0x80) { i--; cont++; }
        if (i > 0) {
            unsigned char lead = (unsigned char)s[i - 1];
            size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                          : lead >= 0xC0 ? 2 : 1;
            if (want > 1 && (i - 1) + want > len) s[i - 1] = '\0';
        }
    }
    long long now = (long long)time(NULL);
    /* Never stamp a cache the reader would reject: a clock that
     * fell back mid-refresh wrote an epoch parse_cache refuses,
     * so the card read as missing and refetched every wake. */
    if (now < 1700000000LL || now > 4102444800LL) {
        fclose(f);
        remove(tmp);
        return false;
    }
    int expect = snprintf(NULL, 0, "%lld\n%s\n%s\n", now,
                          clean_body, clean_sub);
    int wrote = fprintf(f, "%lld\n%s\n%s\n", now,
                        clean_body, clean_sub);
    /* Short write (SD full mid-line) must not cache as fresh. */
    bool ok = expect > 0 && wrote == expect && !ferror(f);
    if (fclose(f) != 0) ok = false;
    if (!ok) {
        remove(tmp);
        return false;
    }
    if (ok && !gen_current(gen)) ok = false;  /* never swap over successor */
    if (ok) ok = rename_over(tmp, path);
    if (!ok) remove(tmp);
    return ok;
}

static void url_encode_tok(const char *in, char *out, size_t cap)
{
    static const char HEX[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && o + 4 < cap; p++) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
            (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' ||
            *p == '.' || *p == '~') out[o++] = (char)*p;
        else { out[o++] = '%'; out[o++] = HEX[*p >> 4]; out[o++] = HEX[*p & 15]; }
    }
    out[o] = '\0';
}

static void fetch_task(void *arg)
{
    uint32_t gen = (uint32_t)(uintptr_t)arg;
    if (!gen_current(gen)) picco_task_exit();
    /* Wake Wi-Fi before card fetches (weather especially): a
     * napping radio made every fetch fail and only stale cache
     * showed. Wait for association, bounded. */
    /* Whole-task budget starts before the Wi-Fi wait: the wait
     * used to sit outside the 150 s, so 20 s wait + 150 s cards
     * + one unchecked redirect hop crossed the heavy claim's
     * 180 s expiry with TLS open (census 2026-12-29). */
    int64_t task_deadline_us = picco_http_deadline_in_ms(150000);
    muse_wifi_nap(false);
    muse_wifi_apply();
    for (int w = 0; w < 40 && !muse_wifi_connected() &&
                    !picco_http_deadline_expired(task_deadline_us); w++)
        vTaskDelay(pdMS_TO_TICKS(500));
    mkdir("/sdcard/.picco_state", 0775);
    /* Date-bound cards first: a wake cut short (battery cap,
     * writer wait) must not spend its minutes on wiki/nasa
     * (kept, age-labelled) while alerts/tides/weather - the
     * cards that drop when stale - never got fetched. */
    static const int ORDER[PICCO_API_COUNT] = {
        PICCO_API_WEATHER, PICCO_API_ALERTS, PICCO_API_TIDES,
        PICCO_API_AIR, PICCO_API_MARKETS, PICCO_API_STOCKS,
        PICCO_API_LEMMY, PICCO_API_WIKI, PICCO_API_NASA,
    };
    /* Whole-task budget: 9 cards (10 fetches with tides) at up to
     * 30 s each plus redirect hops held the heavy slot — and a
     * sleep wake — for 5+ minutes when several sources trickled.
     * 150 s covers a slow-but-real refresh of every card; past
     * it the remaining cards stay stale for the next wake (the
     * date-bound ones already went first) and are NOT put into
     * failure backoff for a budget they did not spend. The
     * deadline is set above, before the Wi-Fi wait. */
    for (int oi = 0; oi < PICCO_API_COUNT; oi++) {
        if (!gen_current(gen)) break;
        int i = ORDER[oi];
        const api_src_t *src = &SOURCES[i];
        if (!src_stale_idx(i, src)) continue;
        /* Don't start a card on a slice too small to finish:
         * the fetch would fail on budget, not on the source. */
        if (task_deadline_us - esp_timer_get_time() < 15000000LL) {
            ESP_LOGW(TAG, "card refresh budget spent: %s and later "
                          "stay stale for the next wake",
                     CARD_NAMES[i]);
            break;
        }
        bool budget_cut = false;
        if (i == PICCO_API_STOCKS) {
            /* Live quotes via Harry's Apps Script GOOGLEFINANCE.
             * Pre-deploy the action is unknown: validation fails
             * and the starter snapshot / old cache stays. */
            char gas[256] = {0}, token[128] = {0};
            picco_sync_get_credentials(gas, sizeof(gas),
                                       token, sizeof(token));
            bool ok = false;
            if (gas[0] && token[0]) {
                char url[512], etok[128 * 3 + 1];
                url_encode_tok(token, etok, sizeof(etok));
                /* Reject (don't truncate) an over-long GAS URL. */
                if (snprintf(url, sizeof(url), "%s%saction=stocks&token=%s",
                             gas, strchr(gas, '?') ? "&" : "?", etok) >=
                    (int)sizeof(url))
                    url[0] = '\0';
                char *text = url[0]
                    ? fetch_json(url, task_deadline_us, &budget_cut)
                    : NULL;
                if (text && picco_api_parse_stocks(text, (int64_t)time(NULL))) {
                    /* Per-symbol merge over the old cache: a
                     * partial reply (4/50) updates those names
                     * and keeps the rest, never downgrading
                     * them to starter prices labelled live. */
                    char *old = NULL;
                    FILE *of = fopen(src->path, "rb");
                    if (of) {
                        old = malloc(8192);
                        if (old) {
                            size_t got = fread(old, 1, 8191, of);
                            old[got] = '\0';
                            if (ferror(of)) { free(old); old = NULL; }
                        }
                        fclose(of);
                    }
                    char *merged = malloc(8192);
                    const char *body = text;
                    if (merged &&
                        picco_stocks_merge_cache(
                            old, text, merged, 8192,
                            (int64_t)time(NULL)) > 0)
                        body = merged;
                    char tmp[128];
                    snprintf(tmp, sizeof(tmp), "%.96s.part%u", src->path,
                             (unsigned)gen);
                    FILE *f = fopen(tmp, "wb");
                    if (f) {
                        size_t len = strlen(body);
                        ok = fwrite(body, 1, len, f) == len && !ferror(f);
                        if (fclose(f) != 0) ok = false;
                        if (ok && !gen_current(gen)) ok = false;
                        if (ok) ok = rename_over(tmp, src->path);
                        if (!ok) remove(tmp);
                    }
                    free(old);
                    free(merged);
                }
                free(text);
            }
            if (budget_cut && !ok) {
                ESP_LOGW(TAG, "card %s cut by refresh budget: "
                              "no backoff, retry next wake",
                         CARD_NAMES[i]);
                break;
            }
            card_result(gen, i, ok, gas[0] && token[0] ? "fetch/validate"
                                                  : "not linked");
            continue;
        }
        if (i == PICCO_API_TIDES) {
            /* CHS IWLS: code 07735 (Vancouver) -> id -> hilo window.
             * Keyless; any failure keeps the old cache. */
            bool ok = false;
            char *st = fetch_json(
                "https://api-iwls.dfo-mpo.gc.ca/api/v1/stations?code=07735",
                task_deadline_us, &budget_cut);
            char id[64] = {0};
            if (st && picco_api_parse_tide_station(st, id, sizeof(id))) {
                time_t now = time(NULL);
                struct tm a, b;
                time_t from = now - 3600, to = now + 36 * 3600;
                gmtime_r(&from, &a);
                gmtime_r(&to, &b);
                char url[320];
                snprintf(url, sizeof(url),
                         "https://api-iwls.dfo-mpo.gc.ca/api/v1/stations/%.60s"
                         "/data?time-series-code=wlp-hilo"
                         "&from=%04d-%02d-%02dT%02d:%02d:00Z"
                         "&to=%04d-%02d-%02dT%02d:%02d:00Z",
                         id, a.tm_year + 1900, a.tm_mon + 1, a.tm_mday,
                         a.tm_hour, a.tm_min, b.tm_year + 1900, b.tm_mon + 1,
                         b.tm_mday, b.tm_hour, b.tm_min);
                char *json = fetch_json(url, task_deadline_us,
                                        &budget_cut);
                char body[192], sub[80];
                ok = json && picco_api_parse_tides(json, (int64_t)now,
                                                   body, sizeof(body),
                                                   sub, sizeof(sub)) &&
                     write_cache(gen, src->path, body, sub);
                free(json);
            }
            free(st);
            if (budget_cut && !ok) {
                ESP_LOGW(TAG, "card %s cut by refresh budget: "
                              "no backoff, retry next wake",
                         CARD_NAMES[i]);
                break;
            }
            card_result(gen, i, ok, "fetch/parse");
            continue;
        }
        char *json = fetch_json(src->url, task_deadline_us, &budget_cut);
        char body[192], sub[80];
        bool ok = json && src->parse(json, body, sizeof(body), sub, sizeof(sub)) &&
                  write_cache(gen, src->path, body, sub);
        bool had_json = json != NULL;
        free(json);
        if (budget_cut && !ok) {
            ESP_LOGW(TAG, "card %s cut by refresh budget: "
                          "no backoff, retry next wake",
                     CARD_NAMES[i]);
            break;
        }
        card_result(gen, i, ok, had_json ? "parse/write" : "fetch");
    }
    if (gen_current(gen)) {
        picco_heavy_release(PICCO_HEAVY_CARDS);
        atomic_store(&s_busy, false);
    }
    picco_task_exit();
}

esp_err_t picco_apicards_refresh_start(void)
{
    if (!picco_sd_mounted()) return ESP_ERR_INVALID_STATE;
    if (!picco_apicards_stale()) return ESP_ERR_INVALID_STATE;
    /* Claim atomically: UI tick and quiet wake both call this.
     * Heavy slot too: never overlap sync/dash/briefing TLS. */
    if (atomic_exchange(&s_busy, true)) return ESP_ERR_INVALID_STATE;
    if (!picco_heavy_claim(PICCO_HEAVY_CARDS)) {
        atomic_store(&s_busy, false);
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t gen = atomic_fetch_add(&s_gen, 1) + 1;
    atomic_store(&s_started_us, esp_timer_get_time());
    if (!picco_task_spawn(fetch_task, "picco_cards", 8192,
                          (void *)(uintptr_t)gen, 3)) {
        picco_heavy_release(PICCO_HEAVY_CARDS);
        atomic_store(&s_busy, false);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

#endif /* !PICCO_APICARDS_HOST_TEST */
