/* Host tests for picco_store_text.h. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_store_text.c -o /tmp/t && /tmp/t
 */
#include "../picco_store_text.c"  /* out-of-line bak_restore (2b) */
#include "../picco_heavy.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* Real Code.gs weatherText_ shape. */
    CHECK(picco_store_weather_text_ok(
        "Vancouver\n\nNow: 8C, light rain (feels 6C)\n"
        "Wind 12 km/h, humidity 81%\nSunrise 08:05, sunset 16:20\n\n"
        "Today: 10C / 5C, light rain, rain 70%\n"
        "Tomorrow: 9C / 4C, overcast, rain 40%\n\nUpdated 2:16 PM"));
    /* GAS failure text is HTTP 200: must not replace saved weather. */
    CHECK(!picco_store_weather_text_ok(
        "Vancouver\n\nWeather unavailable: Error: Address unavailable"));
    CHECK(!picco_store_weather_text_ok(
        "Vancouver\n\nThe weather service didn't answer (503)."));
    CHECK(!picco_store_weather_text_ok("{\"ok\":false,\"error\":\"bad_token\"}"));
    CHECK(!picco_store_weather_text_ok("<html><body>Sign in</body></html>"));
    CHECK(!picco_store_weather_text_ok(""));
    CHECK(!picco_store_weather_text_ok(NULL));
    /* Half a reply (truncated before the forecast rows) is not
     * a forecast worth caching over the saved copy. */
    CHECK(!picco_store_weather_text_ok("Vancouver\n\nNow: 8C, light rain"));
    CHECK(!picco_store_weather_text_ok("Today: 10C / 5C, rain 70%"));

    /* Dashboard: author's text passes, HTML/blank does not
     * replace the saved copy. */
    CHECK(picco_store_dashboard_text_ok("Ferry: 3 sailings today"));
    CHECK(picco_store_dashboard_text_ok("<3 dash"));
    CHECK(!picco_store_dashboard_text_ok(
        "<!DOCTYPE html><html><body>Sign in</body></html>"));
    CHECK(!picco_store_dashboard_text_ok("  \n<HTML lang=en>wall"));
    /* Tag-name prefix alone is not HTML: author's own words that
     * merely start like a tag must not be dropped as a sign-in wall. */
    CHECK(picco_store_dashboard_text_ok("<headache diary: day 3"));
    CHECK(picco_store_dashboard_text_ok("<bodywork notes for the van"));
    CHECK(picco_store_dashboard_text_ok("<htmlish doodles"));
    CHECK(!picco_store_dashboard_text_ok("<head><title>Sign in</title>"));
    CHECK(!picco_store_dashboard_text_ok("<body class=wall>Sign in"));
    CHECK(!picco_store_dashboard_text_ok("<html>"));
    CHECK(!picco_store_dashboard_text_ok("<head"));
    CHECK(!picco_store_dashboard_text_ok("   \n\t "));
    CHECK(!picco_store_dashboard_text_ok(""));
    CHECK(!picco_store_dashboard_text_ok(NULL));

    /* Torn status copy: forced NUL, controls blanked. */
    char st[8];
    memset(st, 'x', sizeof(st));
    picco_store_status_sane(st, sizeof(st));
    CHECK(st[sizeof(st) - 1] == '\0');
    CHECK(strlen(st) == sizeof(st) - 1);
    char st2[16] = "Load\ning...\x7f";
    picco_store_status_sane(st2, sizeof(st2));
    CHECK(strcmp(st2, "Load ing... ") == 0);
    picco_store_status_sane(NULL, 0);   /* no crash */

    /* Weather DATE anchor + age + row labels. */
    const char *wx = "Vancouver\nNow: 8C\nToday: 1\nTomorrow: 2\nDATE 2026-12-22\nHOURLY 1,2";
    CHECK(picco_weather_date_ymd(wx) == 20261222);
    CHECK(picco_weather_age_days(wx, 20261222) == 0);
    CHECK(picco_weather_age_days(wx, 20261224) == 2);
    CHECK(picco_weather_age_days(wx, 20270101) == 10);
    CHECK(picco_weather_age_days(wx, 20261221) == -1);  /* future */
    CHECK(picco_weather_age_days(wx, 0) == -1);         /* clock unset */
    CHECK(picco_weather_age_days("Now: 1\nToday: 2", 20261222) == -1);
    CHECK(picco_weather_date_ymd("DATE 2026-02-30") == 0);
    CHECK(picco_weather_date_ymd("DATE 2024-02-29") == 0); /* <2025 */
    CHECK(picco_weather_date_ymd("xDATE 2026-12-22") == 0);
    CHECK(picco_weather_date_ymd("DATE bogus\nDATE 2026-12-22") == 0); /* first wins */
    /* Trailing junk/extra digit: corrupt line, no anchor (same
     * class as the weather_stamp junk fix in picco_apicards.c). */
    CHECK(picco_weather_date_ymd("DATE 2026-12-255") == 0);
    CHECK(picco_weather_date_ymd("DATE 2026-12-25junk") == 0);
    CHECK(picco_weather_date_ymd("DATE 2026-12-25 \nHOURLY 1") == 0);
    CHECK(picco_weather_date_ymd("DATE 2026-12-25\r\nHOURLY 1") == 20261225);
    CHECK(picco_weather_date_ymd("DATE 2026-12-25") == 20261225);
    char lb[16];
    picco_weather_row_label(lb,sizeof(lb),20261222,0,0); CHECK(strcmp(lb,"Today")==0);
    picco_weather_row_label(lb,sizeof(lb),20261222,1,0); CHECK(strcmp(lb,"Yesterday")==0);
    picco_weather_row_label(lb,sizeof(lb),20261222,1,1); CHECK(strcmp(lb,"Today")==0);
    picco_weather_row_label(lb,sizeof(lb),20261222,2,1); CHECK(strcmp(lb,"Yesterday")==0);
    picco_weather_row_label(lb,sizeof(lb),20261222,3,0); CHECK(strcmp(lb,"Tuesday")==0);
    picco_weather_row_label(lb,sizeof(lb),20261222,3,1); CHECK(strcmp(lb,"Wednesday")==0);
    /* age -1 = DATE missing/unset clock: legacy Today/Tomorrow,
     * never Tomorrow/weekday shifted a day late. */
    picco_weather_row_label(lb,sizeof(lb),20261222,-1,0); CHECK(strcmp(lb,"Today")==0);
    picco_weather_row_label(lb,sizeof(lb),20261222,-1,1); CHECK(strcmp(lb,"Tomorrow")==0);
    /* Legacy saved weather with no DATE line (date_ymd=0): the
     * selected-day label must still say Tomorrow for row 1 (the UI
     * used to default to "Today"), and rows past tomorrow must not
     * print a weekday computed from a bogus epoch date. */
    picco_weather_row_label(lb,sizeof(lb),0,-1,0); CHECK(strcmp(lb,"Today")==0);
    picco_weather_row_label(lb,sizeof(lb),0,-1,1); CHECK(strcmp(lb,"Tomorrow")==0);
    picco_weather_row_label(lb,sizeof(lb),0,-1,5); CHECK(strcmp(lb,"Later")==0);
    CHECK(strcmp(picco_ymd_weekday(20261222),"Tuesday")==0);

    /* Daily hi/lo graph range: denominator must never be <= 0,
     * even for a corrupt inverted payload (hi 0 / lo 4 made the
     * old lo-min/hi-max range widen to exactly zero). */
    int dmn, dmx;
    const int hi_n[3] = {10, 8, 12}, lo_n[3] = {5, 4, 6};
    picco_weather_daily_range(hi_n, lo_n, 3, &dmn, &dmx);
    CHECK(dmn == 4 && dmx == 12);
    const int hi_f[2] = {7, 7}, lo_f[2] = {7, 7};
    picco_weather_daily_range(hi_f, lo_f, 2, &dmn, &dmx);
    CHECK(dmx - dmn == 4);
    const int hi_i[4] = {0, 0, 0, 0}, lo_i[4] = {4, 4, 4, 4};
    picco_weather_daily_range(hi_i, lo_i, 4, &dmn, &dmx);
    CHECK(dmx - dmn >= 4 && dmn <= 0 && dmx >= 4);

    /* Daily bar geometry stays inside its row: the min-height
     * bump used to push a coldest-day bar 4px below the baseline
     * into the selected-day marker (and an inverted hi<lo day
     * drew from the wrong end). */
    int by1, by2;
    picco_weather_daily_bar(0, 0, 0, 10, 192, 30, &by1, &by2);
    CHECK(by1 == 218 && by2 == 222);
    picco_weather_daily_bar(10, 10, 0, 10, 192, 30, &by1, &by2);
    CHECK(by1 == 192 && by2 == 196);
    picco_weather_daily_bar(10, 0, 0, 10, 192, 30, &by1, &by2);
    CHECK(by1 == 192 && by2 == 222);
    picco_weather_daily_bar(0, 10, 0, 10, 192, 30, &by1, &by2);
    CHECK(by1 == 192 && by2 == 222);
    picco_weather_daily_bar(5, 5, 0, 10, 192, 30, &by1, &by2);
    CHECK(by1 == 207 && by2 == 211);
    picco_weather_daily_bar(99, -99, 0, 10, 192, 30, &by1, &by2);
    CHECK(by1 == 192 && by2 == 222);

    /* Printed range labels use actual extremes, never the widened
     * graph bounds: flat 7C labelled "5C .. 9C", 7..8C "5C .. 10C". */
    int amn, amx;
    picco_weather_daily_actual(hi_f, lo_f, 2, &amn, &amx);
    CHECK(amn == 7 && amx == 7);
    const int hi_c[3] = {8, 7, 8}, lo_c[3] = {7, 7, 7};
    picco_weather_daily_actual(hi_c, lo_c, 3, &amn, &amx);
    CHECK(amn == 7 && amx == 8);
    picco_weather_daily_actual(hi_n, lo_n, 3, &amn, &amx);
    CHECK(amn == 4 && amx == 12);
    picco_weather_daily_actual(hi_i, lo_i, 4, &amn, &amx);
    CHECK(amn == 0 && amx == 4);
    const int hr_flat[4] = {7, 7, 7, 7}, hr_norm[4] = {5, 9, 6, 12};
    picco_weather_series_actual(hr_flat, 4, &amn, &amx);
    CHECK(amn == 7 && amx == 7);
    picco_weather_series_actual(hr_norm, 4, &amn, &amx);
    CHECK(amn == 5 && amx == 12);

    /* Hourly title names the hours actually plotted: Code.gs
     * truncates at the first null temp, so a 6-point series used
     * to be titled "Next 24h" over a full-width stretched curve. */
    char ht[64];
    picco_weather_hourly_title(ht, sizeof(ht), 0, 24, 5, 12);
    CHECK(strcmp(ht, "Next 24h temp / rain %  5C .. 12C") == 0);
    picco_weather_hourly_title(ht, sizeof(ht), 0, 6, 5, 12);
    CHECK(strcmp(ht, "Next 6h temp / rain %  5C .. 12C") == 0);
    picco_weather_hourly_title(ht, sizeof(ht), -1, 6, -3, 1);
    CHECK(strcmp(ht, "Next 6h temp / rain %  -3C .. 1C") == 0);
    picco_weather_hourly_title(ht, sizeof(ht), 2, 6, 5, 12);
    CHECK(strcmp(ht, "Saved hourly temp / rain %  5C .. 12C") == 0);
    picco_weather_hourly_title(ht, sizeof(ht), 0, 99, 5, 12);
    CHECK(strcmp(ht, "Next 24h temp / rain %  5C .. 12C") == 0);
    picco_weather_hourly_title(NULL, 0, 0, 6, 5, 12);   /* no crash */

    /* Weather preload freshness: future mtime must not read as
     * fresh (fast-clock write suppressed preload for hours). */
    CHECK(picco_weather_preload_due(1800000000LL, 0, false));
    CHECK(!picco_weather_preload_due(1800000000LL, 1800000000LL - 3600, true));
    CHECK(!picco_weather_preload_due(1800000000LL, 1800000000LL - 7199, true));
    CHECK(picco_weather_preload_due(1800000000LL, 1800000000LL - 7200, true));
    CHECK(picco_weather_preload_due(1800000000LL, 1800000000LL + 86400, true));
    CHECK(!picco_weather_preload_due(1800000000LL, 1800000000LL + 300, true));
    CHECK(picco_weather_preload_due(1800000000LL, 1800000000LL + 301, true));
    CHECK(!picco_weather_preload_due(1000LL, 900LL, true)); /* clock unset */
    CHECK(picco_weather_preload_due(1000LL, 0, false));

    /* Quiet-wake weather attempt vs the heavy slot: the briefing
     * refresh starts first and claims it, so the same-tick weather
     * attempt is refused and (unlike comics) was never retried
     * after the join — a wake that refreshed the briefing never
     * preloaded weather, however stale. Only a heavy-blocked
     * refusal earns the retry; not-due/no-credentials must not
     * churn a second attempt in the same wake. */
    CHECK(picco_weather_preload_done(true, false));   /* started */
    CHECK(picco_weather_preload_done(true, true));    /* started anyway */
    CHECK(!picco_weather_preload_done(false, true));  /* blocked: retry */
    CHECK(picco_weather_preload_done(false, false));  /* refused on merits */

    /* Weather graph stack: no row may draw into the next. M14
     * line height is at least its 14px nominal size; require a
     * full line plus breathing room between text rows, and the
     * hourly graph bottom clear of the 14-day title (the range
     * label that used to sit at graph_bottom+6 garbled into it). */
    CHECK(PICCO_WX_HOURLY_TITLE_DY + 18 <= PICCO_WX_HOURLY_GRAPH_DY);
    CHECK(PICCO_WX_HOURLY_GRAPH_DY + PICCO_WX_HOURLY_GRAPH_H + 6
          <= PICCO_WX_DAILY_TITLE_DY);
    CHECK(PICCO_WX_DAILY_TITLE_DY + 18 <= PICCO_WX_DAILY_ROW1_DY);
    CHECK(PICCO_WX_DAILY_ROW1_DY + PICCO_WX_DAILY_BAR_H
          < PICCO_WX_DAILY_ROW2_DY);
    /* Row2 bars + selected-day label line clear the dashboard. */
    CHECK(PICCO_WX_DAILY_ROW2_DY + PICCO_WX_DAILY_BAR_H + 6 + 18
          <= PICCO_WX_DASHBOARD_DY);

    /* Dash snark: Now:/Today: condition only. Every day row's
     * ", rain N%" segment used to make clear/snow/fog days all
     * read "Hood up", and rain later in the week counted too. */
    CHECK(strstr(picco_weather_snark(
        "Vancouver\nNow: 8C, Clear (feels 6C)\n"
        "Today: 10C / 5C, Clear, rain 0%\n"
        "Tomorrow: 9C / 4C, Light rain, rain 90%", 0), "sun?!") != NULL);
    CHECK(strstr(picco_weather_snark(
        "Now: -2C, Snow\nToday: 0C / -4C, Snow, rain 80%", 0),
        "snow") != NULL);
    CHECK(strstr(picco_weather_snark(
        "Now: 0C, Snow showers\nToday: 1C / -2C, Snow showers, rain 60%", 0),
        "snow") != NULL);
    CHECK(strstr(picco_weather_snark(
        "Now: 4C, Fog\nToday: 7C / 3C, Fog, rain 20%", 0), "fog") != NULL);
    CHECK(strstr(picco_weather_snark(
        "Now: 8C, Light rain\nToday: 10C / 5C, Light rain, rain 70%", 0),
        "Hood up") != NULL);
    CHECK(strstr(picco_weather_snark(
        "Now: 8C, Drizzle\nToday: 10C / 5C, Drizzle, rain 40%", 0),
        "Hood up") != NULL);
    CHECK(strstr(picco_weather_snark(
        "Now: 8C, Cloudy\nToday: 10C / 5C, Cloudy, rain 10%", 0),
        "grey") != NULL);
    CHECK(strstr(picco_weather_snark(NULL, 0), "grey") != NULL);
    CHECK(strstr(picco_weather_snark("", 0), "grey") != NULL);
    /* Stale saved copy: the snark must not present a days-old
     * condition as today's (UV/hourly title already gate on
     * age; the snark still said snow/Hood up/sun offline). */
    CHECK(strstr(picco_weather_snark(
        "Now: -2C, Snow\nToday: 0C / -4C, Snow, rain 80%", 6),
        "saved forecast") != NULL);
    CHECK(strstr(picco_weather_snark(
        "Now: 8C, Light rain\nToday: 10C / 5C, Light rain, rain 70%", 1),
        "saved forecast") != NULL);
    CHECK(strstr(picco_weather_snark(
        "Now: 8C, Clear\nToday: 10C / 5C, Clear, rain 0%", 2),
        "saved forecast") != NULL);
    /* Age unknown (-1: no DATE anchor / unset clock) keeps the
     * legacy reading, like the row labels. */
    CHECK(strstr(picco_weather_snark(
        "Now: -2C, Snow\nToday: 0C / -4C, Snow, rain 80%", -1),
        "snow") != NULL);

    /* Saved-copy claim is separate from the catalog/install job
     * gate: one holder at a time (a text fetch OR a cached load),
     * released claim can be retaken, double-claim refuses without
     * disturbing the holder. */
    bool text_busy = false;
    CHECK(picco_store_text_claim(&text_busy));
    CHECK(text_busy);
    CHECK(!picco_store_text_claim(&text_busy));
    CHECK(text_busy);
    picco_store_text_release(&text_busy);
    CHECK(!text_busy);
    CHECK(picco_store_text_claim(&text_busy));
    picco_store_text_release(&text_busy);
    CHECK(!text_busy);

    /* UV max: Code.gs emits a bare "UV n" machine line (today's
     * uv_index_max) which the Weather page hid and never showed.
     * Parse it back for display; corrupt/absent stays unknown. */
    CHECK(picco_weather_uv("Now: 8C\nUV 3\nDATE 2026-12-25") == 3);
    CHECK(picco_weather_uv("UV 0") == 0);
    CHECK(picco_weather_uv("UV 11\r\nToday: 10C") == 11);
    CHECK(picco_weather_uv("Now: 8C\nToday: 10C") == -1);
    CHECK(picco_weather_uv(NULL) == -1);
    CHECK(picco_weather_uv("UV ") == -1);
    CHECK(picco_weather_uv("UV x") == -1);
    CHECK(picco_weather_uv("UV -1") == -1);
    CHECK(picco_weather_uv("UV 21") == -1);
    CHECK(picco_weather_uv("UV 3junk") == -1);
    CHECK(picco_weather_uv("UV 3.5") == -1);
    CHECK(picco_weather_uv("xUV 3") == -1);   /* line-anchored */
    CHECK(picco_weather_uv("UV 3\nUV 9") == 3);   /* first wins */

    /* Swap-in: a crash mid-swap parks the only saved copy in
     * .bak (canonical missing). The next refresh must not delete
     * that .bak before its own swap lands — the old sequence
     * removed it first, so a failed rename (SD hiccup) lost the
     * saved weather/dashboard/catalog whole. */
    {
        const char *tmp = "/tmp/picco_swap_weather.txt.part";
        const char *path = "/tmp/picco_swap_weather.txt";
        const char *bak = "/tmp/picco_swap_weather.txt.bak";
        char buf[32];
        FILE *f;
        /* Only copy in .bak + swap rename fails: .bak survives. */
        remove(tmp); remove(path);
        f = fopen(bak, "wb"); fputs("saved weather", f); fclose(f);
        CHECK(!picco_store_swap_in("/tmp/picco_swap_nope/x.part", path, bak));
        f = fopen(bak, "rb"); CHECK(f != NULL);
        if (f) { CHECK(fgets(buf, sizeof(buf), f) != NULL &&
                       strcmp(buf, "saved weather") == 0); fclose(f); }
        /* Only copy in .bak + good .part: lands, stale .bak gone. */
        f = fopen(tmp, "wb"); fputs("fresh weather", f); fclose(f);
        CHECK(picco_store_swap_in(tmp, path, bak));
        /* Bak restore decision table. */
        CHECK(picco_bak_decide(true, 5, false, false, 0, true) == PICCO_BAK_PRESENT);
        CHECK(picco_bak_decide(false, 0, true, false, 0, true) == PICCO_BAK_ABSENT_OK);
        CHECK(picco_bak_decide(false, 0, true, true, 5, false) == PICCO_BAK_RESTORE);
        CHECK(picco_bak_decide(true, 0, false, true, 5, false) == PICCO_BAK_RESTORE);
        CHECK(picco_bak_decide(true, 0, false, false, 0, true) == PICCO_BAK_PRESENT);
        CHECK(picco_bak_decide(false, 0, false, true, 5, false) == PICCO_BAK_BLOCK);
        f = fopen(path, "rb"); CHECK(f != NULL);
        if (f) { CHECK(fgets(buf, sizeof(buf), f) != NULL &&
                       strcmp(buf, "fresh weather") == 0); fclose(f); }
        f = fopen(bak, "rb"); CHECK(f == NULL); if (f) fclose(f);
        /* Canonical present + swap fails: canonical restored. */
        CHECK(!picco_store_swap_in("/tmp/picco_swap_nope/x.part", path, bak));
        f = fopen(path, "rb"); CHECK(f != NULL);
        if (f) { CHECK(fgets(buf, sizeof(buf), f) != NULL &&
                       strcmp(buf, "fresh weather") == 0); fclose(f); }
        /* Canonical present + good .part: replaced, no .bak left. */
        f = fopen(tmp, "wb"); fputs("newer weather", f); fclose(f);
        CHECK(picco_store_swap_in(tmp, path, bak));
        f = fopen(path, "rb"); CHECK(f != NULL);
        if (f) { CHECK(fgets(buf, sizeof(buf), f) != NULL &&
                       strcmp(buf, "newer weather") == 0); fclose(f); }
        f = fopen(bak, "rb"); CHECK(f == NULL); if (f) fclose(f);
        remove(tmp); remove(path); remove(bak);
    }

    /* Census bundle A: ENOENT-vs-unknown probes. A transient SD
     * error must never read as "file absent/empty", or the next
     * rewrite (fontmap A-/A+, app-state save, builtin reinstall)
     * replaces Harry's data with defaults and the swap deletes
     * the .bak that held the only copy. */
    {
        /* Probe classification: only ENOENT proves absence. */
        CHECK(picco_probe_classify(true, true, 0) == PICCO_PROBE_PRESENT);
        CHECK(picco_probe_classify(true, false, 0) == PICCO_PROBE_UNKNOWN);
        CHECK(picco_probe_classify(false, false, ENOENT) == PICCO_PROBE_ABSENT);
        CHECK(picco_probe_classify(false, false, EIO) == PICCO_PROBE_UNKNOWN);
        CHECK(picco_probe_classify(false, false, EACCES) == PICCO_PROBE_UNKNOWN);
        long sz = -1;
        remove("/tmp/picco_probe_absent.txt");
        CHECK(picco_file_probe("/tmp/picco_probe_absent.txt", &sz) ==
              PICCO_PROBE_ABSENT);
        FILE *f = fopen("/tmp/picco_probe_absent.txt", "wb");
        fputs("abc", f); fclose(f);
        CHECK(picco_file_probe("/tmp/picco_probe_absent.txt", &sz) ==
              PICCO_PROBE_PRESENT && sz == 3);
        CHECK(picco_file_probe("/tmp", &sz) == PICCO_PROBE_UNKNOWN);
        remove("/tmp/picco_probe_absent.txt");

        /* Fontmap rewrite gate: absent is a fresh store; present
         * needs a complete read; unknown never rewrites. */
        CHECK(picco_rewrite_may_proceed(PICCO_PROBE_ABSENT, false));
        CHECK(picco_rewrite_may_proceed(PICCO_PROBE_PRESENT, true));
        CHECK(!picco_rewrite_may_proceed(PICCO_PROBE_PRESENT, false));
        CHECK(!picco_rewrite_may_proceed(PICCO_PROBE_UNKNOWN, true));
        CHECK(!picco_rewrite_may_proceed(PICCO_PROBE_UNKNOWN, false));

        /* An empty .bak holds nothing: it must not block a fresh
         * store forever (canonical missing/empty + empty .bak). */
        CHECK(picco_bak_decide(false, 0, true, true, 0, false) ==
              PICCO_BAK_ABSENT_OK);
        CHECK(picco_bak_decide(true, 0, false, true, 0, false) ==
              PICCO_BAK_PRESENT);
        CHECK(picco_bak_decide(false, 0, false, true, 0, false) ==
              PICCO_BAK_BLOCK);

        /* App-state no-save latch: any existing-but-unreadable/
         * torn copy with nothing loaded latches saving off;
         * absent/empty is a fresh state and may save. */
        CHECK(!picco_appstate_no_save(PICCO_APPSTATE_ABSENT, PICCO_APPSTATE_ABSENT));
        CHECK(!picco_appstate_no_save(PICCO_APPSTATE_EMPTY, PICCO_APPSTATE_ABSENT));
        CHECK(!picco_appstate_no_save(PICCO_APPSTATE_LOADED, PICCO_APPSTATE_BAD));
        CHECK(!picco_appstate_no_save(PICCO_APPSTATE_BAD, PICCO_APPSTATE_LOADED));
        CHECK(picco_appstate_no_save(PICCO_APPSTATE_BAD, PICCO_APPSTATE_BAD));
        CHECK(picco_appstate_no_save(PICCO_APPSTATE_BAD, PICCO_APPSTATE_ABSENT));
        CHECK(picco_appstate_no_save(PICCO_APPSTATE_ABSENT, PICCO_APPSTATE_BAD));

        /* Builtin reinstall: only proven absent / 0-byte /
         * non-JSON replaces; unknown skips (no apps_v bump);
         * leading whitespace/BOM before { is user JSON, kept. */
        CHECK(picco_builtin_decide(PICCO_PROBE_ABSENT, 0, -2) ==
              PICCO_BUILTIN_REPLACE);
        CHECK(picco_builtin_decide(PICCO_PROBE_UNKNOWN, 0, -2) ==
              PICCO_BUILTIN_SKIP);
        CHECK(picco_builtin_decide(PICCO_PROBE_PRESENT, 0, -1) ==
              PICCO_BUILTIN_REPLACE);
        CHECK(picco_builtin_decide(PICCO_PROBE_PRESENT, 9, '{') ==
              PICCO_BUILTIN_KEEP);
        CHECK(picco_builtin_decide(PICCO_PROBE_PRESENT, 9, -2) ==
              PICCO_BUILTIN_SKIP);
        CHECK(picco_builtin_decide(PICCO_PROBE_PRESENT, 9, -1) ==
              PICCO_BUILTIN_REPLACE);
        CHECK(picco_builtin_decide(PICCO_PROBE_PRESENT, 9, 'x') ==
              PICCO_BUILTIN_REPLACE);

        /* First-significant-byte scan over real files. */
        const char *jp = "/tmp/picco_builtin_probe.json";
        struct { const char *body; int want; } cases[] = {
            {"{\"type\":\"timer\"}", '{'},
            {"  \n\t {\"type\":\"timer\"}", '{'},
            {"\xEF\xBB\xBF {\"type\":\"timer\"}", '{'},
            {"   \n\t ", -1},
            {"", -1},
            {"torn not json", 't'},
            {"\xEF\xBB", 0xEF},
        };
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            f = fopen(jp, "wb"); fputs(cases[i].body, f); fclose(f);
            f = fopen(jp, "rb");
            CHECK(f != NULL && picco_json_first_byte(f) == cases[i].want);
            if (f) fclose(f);
        }
        remove(jp);
    }

    /* Census bundle B: seen-headlines. Compaction swaps the
     * 2.5 KB tail over the whole history, so it may run only on
     * a complete tail read: a short fread returns the OLDER
     * bytes (the seek lands sz-want in) and compacting that
     * dropped the newest exclusions, so dash repeated the
     * batch Harry just read. */
    CHECK(picco_seen_compact_ok(70000, 2500, 2500, false));
    CHECK(!picco_seen_compact_ok(70000, 2500, 2499, false));
    CHECK(!picco_seen_compact_ok(70000, 2500, 0, false));
    CHECK(!picco_seen_compact_ok(70000, 2500, 2500, true));
    CHECK(!picco_seen_compact_ok(65536, 2500, 2500, false));
    CHECK(!picco_seen_compact_ok(-1, 2500, 2500, false));

    /* Append gate: bak-restore must have settled the store
     * (canonical missing after a compaction-swap crash parks
     * the only history in .bak; appending a fresh canonical
     * stranded it and the next compaction swap deleted it),
     * and a present file needs a complete dedupe-tail read —
     * appending blind duplicated the batch and glued the first
     * headline onto a torn last line, losing both exclusions.
     * Proven absent is a fresh store and may append. */
    CHECK(picco_seen_append_ok(true, PICCO_PROBE_ABSENT, false));
    CHECK(picco_seen_append_ok(true, PICCO_PROBE_PRESENT, true));
    CHECK(!picco_seen_append_ok(true, PICCO_PROBE_PRESENT, false));
    CHECK(!picco_seen_append_ok(true, PICCO_PROBE_UNKNOWN, true));
    CHECK(!picco_seen_append_ok(false, PICCO_PROBE_ABSENT, true));
    CHECK(!picco_seen_append_ok(false, PICCO_PROBE_PRESENT, true));

    /* Bak-only seen history restores whole before append/read. */
    {
        const char *path = "/tmp/picco_seen_headlines.txt";
        const char *bak = "/tmp/picco_seen_headlines.txt.bak";
        char buf[64];
        remove(path); remove(bak);
        FILE *f = fopen(bak, "wb");
        fputs("Orcas return to Richmond\nCanada wins gold\n", f);
        fclose(f);
        CHECK(picco_bak_restore(path));
        f = fopen(path, "rb"); CHECK(f != NULL);
        if (f) { CHECK(fgets(buf, sizeof(buf), f) != NULL &&
                       strcmp(buf, "Orcas return to Richmond\n") == 0);
                 fclose(f); }
        f = fopen(bak, "rb"); CHECK(f == NULL); if (f) fclose(f);
        remove(path); remove(bak);
    }

    /* Hung-worker abandonment boundary (store/cards): 150 s
     * budget, abandon at 175 s, never when idle/unstamped. */
    CHECK(!picco_worker_hung(true, 1000000, 1000000 + 174999999LL));
    CHECK(picco_worker_hung(true, 1000000, 1000000 + 175000000LL));
    CHECK(!picco_worker_hung(false, 1000000, 1000000 + 999000000LL));
    CHECK(!picco_worker_hung(true, 0, 999000000LL));

    if (failures) printf("%d failures\n", failures);
    else printf("all store-text tests passed\n");
    return failures ? 1 : 0;
}
