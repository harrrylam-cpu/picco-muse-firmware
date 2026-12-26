/* Host tests for picco_apicards.c pure parsers. Not built into firmware.
 *   cc -Wall -Wextra -Werror -DPICCO_APICARDS_HOST_TEST -I.. \
 *      -I../../../../managed_components/espressif__cjson/cJSON \
 *      test_picco_apicards.c ../picco_apicards.c ../picco_stocks.c \
 *      ../../../../managed_components/espressif__cjson/cJSON/cJSON.c \
 *      -lm -o /tmp/t && /tmp/t
 */
#include "picco_apicards.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    char body[192], sub[80];

    /* Weather: full Open-Meteo shape. */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8.4,\"apparent_temperature\":5.6,"
        "\"weather_code\":61,\"wind_speed_10m\":12.2},"
        "\"daily\":{\"temperature_2m_max\":[10.1],\"temperature_2m_min\":[4.9],"
        "\"precipitation_probability_max\":[70]}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "Vancouver 8C, light rain") != NULL);
    CHECK(strstr(body, "Feels 6C") != NULL);
    CHECK(strstr(sub, "High 10C, low 5C, rain 70%") != NULL);
    /* Weather without daily still parses; junk/absurd rejected. */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":-2,\"weather_code\":71}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "snow") != NULL);
    CHECK(!picco_api_parse_weather("{}", body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_weather("not json", body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":999,\"weather_code\":0}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_weather(NULL, body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":999}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":-1}}",
        body, sizeof(body), sub, sizeof(sub)));

    /* Air: bands + optional UV. */
    CHECK(picco_api_parse_air(
        "{\"current\":{\"us_aqi\":32,\"pm2_5\":6.4,\"uv_index\":1.2}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "air 32 (good)") != NULL);
    CHECK(strstr(body, "UV 1") != NULL);
    CHECK(picco_api_parse_air("{\"current\":{\"us_aqi\":160,\"pm2_5\":80}}",
                              body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "unhealthy") != NULL);
    CHECK(!picco_api_parse_air("{\"current\":{\"us_aqi\":900,\"pm2_5\":1}}",
                               body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_air("{\"current\":{\"pm2_5\":1}}",
                               body, sizeof(body), sub, sizeof(sub)));

    /* FX: Frankfurter v2 array shape; wrong quote rejected. */
    CHECK(picco_api_parse_fx(
        "[{\"date\":\"2026-12-18\",\"base\":\"CAD\",\"quote\":\"USD\",\"rate\":0.6923}]",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "CAD/USD 0.6923") != NULL);
    CHECK(strstr(body, "69.2 US cents") != NULL);
    CHECK(strstr(sub, "2026-12-18") != NULL);
    CHECK(!picco_api_parse_fx(
        "[{\"base\":\"CAD\",\"quote\":\"EUR\",\"rate\":0.64}]",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_fx("[]", body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_fx("{\"rate\":0.69}", body, sizeof(body), sub, sizeof(sub)));

    /* Cache round-trip + rejection. */
    int64_t epoch = 0;
    CHECK(picco_api_parse_cache("1766000000\nBody line\nSub line\n",
                                &epoch, body, sizeof(body), sub, sizeof(sub)));
    CHECK(epoch == 1766000000LL);
    CHECK(strcmp(body, "Body line") == 0);
    CHECK(strcmp(sub, "Sub line") == 0);
    CHECK(!picco_api_parse_cache("junk\nBody\nSub\n", &epoch,
                                 body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_cache("1766000000\n\nSub\n", &epoch,
                                 body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_cache("123\nBody\nSub\n", &epoch,
                                 body, sizeof(body), sub, sizeof(sub)));

    /* Age labels. */
    char age[24];
    picco_api_age_label(1766000000LL, 1766000060LL, age, sizeof(age));
    CHECK(strcmp(age, "just now") == 0);
    picco_api_age_label(1766000000LL, 1766000000LL + 1500, age, sizeof(age));
    CHECK(strcmp(age, "25m ago") == 0);
    picco_api_age_label(1766000000LL, 1766000000LL + 3 * 3600, age, sizeof(age));
    CHECK(strcmp(age, "3h ago") == 0);
    picco_api_age_label(1766000000LL, 1766000000LL + 2 * 86400, age, sizeof(age));
    CHECK(strcmp(age, "2d ago") == 0);
    picco_api_age_label(1766000000LL, 100, age, sizeof(age));
    CHECK(strcmp(age, "cached") == 0);

    /* Live stocks validator (GOOGLEFINANCE plain text). */
    CHECK(picco_api_parse_stocks(
        "AAPL,271.40,1766000000\nMSFT,512.10,1766000000\n"
        "NVDA,181.22,1766000000\nTSLA,402.00,1766000000\n", 1766100000));
    CHECK(!picco_api_parse_stocks("AAPL,271.40,1766000000\n", 1766100000));
    CHECK(!picco_api_parse_stocks(
        "{\"ok\":false,\"error\":\"unknown_action\"}\n", 1766100000));
    CHECK(!picco_api_parse_stocks(
        "AAPL,-1,1766000000\nMSFT,0,1766000000\n"
        "NVDA,181.22,123\nTSLA,402.00,1766000000\n", 1766100000));
    CHECK(!picco_api_parse_stocks(NULL, 0));
    /* Junk suffixes are not prices/epochs ("1abc" must not pass). */
    CHECK(!picco_api_parse_stocks(
        "AAPL,271.40x,1766000000\nMSFT,512.10,1766000000x\n"
        "NVDA,181.22,1766000000\nTSLA,402.00,1766000000\n", 1766100000));

    /* EC alerts: none is a real card; alert names the area. */
    CHECK(picco_api_parse_alerts("{\"type\":\"FeatureCollection\",\"features\":[]}",
                                 body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "No weather alerts") != NULL);
    CHECK(picco_api_parse_alerts(
        "{\"features\":[{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"warning\",\"feature_name_en\":\"Metro Vancouver\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "wind warning") != NULL);
    CHECK(strstr(body, "Metro Vancouver") != NULL);
    CHECK(!picco_api_parse_alerts("{}", body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_alerts("{\"features\":[{\"properties\":{}}]}",
                                  body, sizeof(body), sub, sizeof(sub)));

    /* Lemmy top post, text only. */
    CHECK(picco_api_parse_lemmy(
        "{\"posts\":[{\"post\":{\"name\":\"What small thing made your day?\"},"
        "\"counts\":{\"score\":1234,\"comments\":567}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "small thing") != NULL);
    CHECK(strstr(sub, "1234 points") != NULL);
    CHECK(!picco_api_parse_lemmy("{\"posts\":[]}", body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_lemmy("junk", body, sizeof(body), sub, sizeof(sub)));
    /* Absurd counts: no overflow cast, plain sub instead. */
    CHECK(picco_api_parse_lemmy(
        "{\"posts\":[{\"post\":{\"name\":\"Hi there friend\"},"
        "\"counts\":{\"score\":1e30,\"comments\":-5}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "points") == NULL);
    /* Absurd daily values: plain sub, no lround overflow. */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":0},"
        "\"daily\":{\"temperature_2m_max\":[1e30],"
        "\"temperature_2m_min\":[0],"
        "\"precipitation_probability_max\":[500]}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "High") == NULL);

    /* Wikipedia summary. */
    CHECK(picco_api_parse_wiki(
        "{\"title\":\"Fraser River\",\"extract\":\"The longest river in BC.\"}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "Fraser River:") != NULL);
    CHECK(!picco_api_parse_wiki("{\"title\":\"X\"}", body, sizeof(body), sub, sizeof(sub)));

    /* NASA APOD RSS: first item, tags/entities stripped. */
    CHECK(picco_api_parse_nasa(
        "<rss><channel><title>APOD</title><item>"
        "<title>Orion &amp; the Horsehead</title>"
        "<description>&lt;p&gt;A nebula &amp; stars.&lt;/p&gt;</description>"
        "</item></channel></rss>",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "Orion & the Horsehead") != NULL);
    CHECK(!picco_api_parse_nasa("<rss></rss>", body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_nasa(NULL, body, sizeof(body), sub, sizeof(sub)));

    /* Tides: station id + hilo relative to now.
     * 2026-12-18T18:00:00Z epoch = 1797616800 (checked vs date -u). */
    char tid[64];
    CHECK(picco_api_parse_tide_station(
        "[{\"id\":\"5cebf1e43d0f4a073c4bc44d\",\"code\":\"07735\"}]",
        tid, sizeof(tid)));
    CHECK(strcmp(tid, "5cebf1e43d0f4a073c4bc44d") == 0);
    CHECK(!picco_api_parse_tide_station("[{\"id\":\"../etc\"}]", tid, sizeof(tid)));
    CHECK(!picco_api_parse_tide_station("[]", tid, sizeof(tid)));
    CHECK(picco_api_parse_tides(
        "[{\"eventDate\":\"2026-12-18T21:33:00Z\",\"value\":4.57},"
        "{\"eventDate\":\"2026-12-19T03:49:00Z\",\"value\":2.12}]",
        1797616800LL, body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "high tide 4.6m") != NULL);
    CHECK(strstr(body, "low 2.1m") != NULL);
    CHECK(strstr(sub, "07735") != NULL);
    /* Past-only / absurd / unset clock rejected. */
    CHECK(!picco_api_parse_tides(
        "[{\"eventDate\":\"2026-12-18T01:00:00Z\",\"value\":4.0},"
        "{\"eventDate\":\"2026-12-18T07:00:00Z\",\"value\":1.0}]",
        1797616800LL, body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_tides("[]", 1797616800LL,
                                 body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_tides("[]", 0, body, sizeof(body), sub, sizeof(sub)));


    /* Feels-like absurdity falls back to temp (no lround UB). */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"apparent_temperature\":1e30,"
        "\"weather_code\":0}}", body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "Feels 8C") != NULL);
    /* Missing/null/absurd wind is unknown, not a calm 0 km/h. */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":0,"
        "\"wind_speed_10m\":null}}", body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "wind") == NULL);
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":0,"
        "\"wind_speed_10m\":9999}}", body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "wind") == NULL);
    CHECK(!picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":61.5}}",
        body, sizeof(body), sub, sizeof(sub)));
    /* Daily rows present but current.time missing: the fetch
     * just happened, so daily[0] is today -- dropping high/low
     * only in this shape (keeping it when daily.time is absent)
     * was inconsistent. A stamped date that matches no row still
     * drops them (midnight guard). */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":61},"
        "\"daily\":{\"time\":[\"2026-12-25\"],"
        "\"temperature_2m_max\":[10],\"temperature_2m_min\":[4],"
        "\"precipitation_probability_max\":[70]}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "High 10C, low 4C, rain 70%") != NULL);
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":61,"
        "\"time\":\"2026-12-26T00:05\"},"
        "\"daily\":{\"time\":[\"2026-12-25\"],"
        "\"temperature_2m_max\":[10],\"temperature_2m_min\":[4],"
        "\"precipitation_probability_max\":[70]}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "High") == NULL);
    /* FX: wrong base / junk date not labelled CAD/USD reference. */
    CHECK(!picco_api_parse_fx(
        "[{\"date\":\"2026-12-18\",\"base\":\"EUR\",\"quote\":\"USD\",\"rate\":0.69}]",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(picco_api_parse_fx(
        "[{\"date\":\"2026-13-99\",\"base\":\"CAD\",\"quote\":\"USD\",\"rate\":0.69}]",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "2026-13") == NULL);
    /* Alerts: malformed first feature doesn't hide the warning;
     * type is sanitized to one line. */
    CHECK(picco_api_parse_alerts(
        "{\"features\":[{\"properties\":{}},"
        "{\"properties\":{\"alert_name_en\":\"rain warning\","
        "\"alert_type\":\"warn\\ning\","
        "\"feature_name_en\":\"Metro Vancouver\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "rain warning") != NULL);
    CHECK(strchr(sub, '\n') == NULL);
    /* Accented text transliterates instead of losing letters. */
    CHECK(picco_api_parse_wiki(
        "{\"title\":\"Montr\\u00e9al\","
        "\"extract\":\"A caf\\u00e9 city \u2014 really.\"}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "Montreal:") != NULL);
    CHECK(strstr(body, "cafe") != NULL);
    /* Cache CRLF + absurd epoch + age floor. */
    CHECK(picco_api_parse_cache("1766000000\r\nBody line\r\nSub\r\n",
                                &epoch, body, sizeof(body), sub, sizeof(sub)));
    CHECK(strcmp(body, "Body line") == 0);
    CHECK(picco_api_parse_cache("1766000000\nBody line\r\nSub line\r\n",
                                &epoch, body, sizeof(body), sub, sizeof(sub)));
    CHECK(strcmp(body, "Body line") == 0);
    CHECK(!picco_api_parse_cache("99999999999\nBody\nSub\n", &epoch,
                                 body, sizeof(body), sub, sizeof(sub)));
    picco_api_age_label(0, 1766000000LL, age, sizeof(age));
    CHECK(strcmp(age, "cached") == 0);
    /* Stocks validator: duplicates / hex price / future epoch. */
    CHECK(!picco_api_parse_stocks(
        "AAPL,271.40,1766000000\nAAPL,271.40,1766000000\n"
        "AAPL,271.40,1766000000\nAAPL,271.40,1766000000\n", 1766100000));
    CHECK(!picco_api_parse_stocks(
        "AAPL,0x10,1766000000\nMSFT,512.10,1766000000\n"
        "NVDA,181.22,1766000000\nTSLA,402.00,1766000000\n", 1766100000));
    CHECK(!picco_api_parse_stocks(
        "AAPL,271.40,99999999999\nMSFT,512.10,1766000000\n"
        "NVDA,181.22,1766000000\nTSLA,402.00,1766000000\n", 1766100000));
    /* Unknown tickers / trailing-dot prices / future epochs must
     * not count: the game reader would drop them, so accepting
     * here would replace a good cache with starter prices. */
    CHECK(!picco_api_parse_stocks(
        "ZZZZ,400.00,1766000000\nQQQQ,10.00,1766000000\n"
        "QQQQ,500.00,1766000000\nSPY,600.00,1766000000\n", 1766100000));
    CHECK(!picco_api_parse_stocks(
        "AAPL,271.,1766000000\nMSFT,512.10,1766000000\n"
        "NVDA,181.22,1766000000\nTSLA,402.00,1766000000\n", 1766100000));
    CHECK(!picco_api_parse_stocks(
        "AAPL,271.40,1766200000\nMSFT,512.10,1766200000\n"
        "NVDA,181.22,1766200000\nTSLA,402.00,1766200000\n", 1766100000));
    /* Penny price the reader accepts counts; unset clock skips
     * the future check. */
    CHECK(picco_api_parse_stocks(
        "AAPL,0.01,1766000000\nMSFT,512.10,1766000000\n"
        "NVDA,181.22,1766000000\nTSLA,402.00,1766000000\n", 1766100000));
    CHECK(picco_api_parse_stocks(
        "AAPL,271.40,1766200000\nMSFT,512.10,1766200000\n"
        "NVDA,181.22,1766200000\nTSLA,402.00,1766200000\n", 0));
    /* BOM first line counts (reader skips it); aapl+AAPL is one
     * symbol to the reader, so it must not pad the count to 4. */
    CHECK(picco_api_parse_stocks(
        "\xEF\xBB\xBF" "AAPL,271.40,1766000000\nMSFT,512.10,1766000000\n"
        "NVDA,181.22,1766000000\nTSLA,402.00,1766000000\n", 1766100000));
    CHECK(!picco_api_parse_stocks(
        "aapl,271.40,1766000000\nAAPL,271.40,1766000000\n"
        "MSFT,512.10,1766000000\nNVDA,181.22,1766000000\n", 1766100000));
    /* Day-change 4th field counts; week-old quotes do not
     * (a stale sheet must not label itself live). */
    CHECK(picco_api_parse_stocks(
        "AAPL,271.40,1766000000,1.25\nMSFT,512.10,1766000000,-0.50\n"
        "NVDA,181.22,1766000000,3\nTSLA,402.00,1766000000\n",
        1766100000));
    CHECK(!picco_api_parse_stocks(
        "AAPL,271.40,1765000000\nMSFT,512.10,1765000000\n"
        "NVDA,181.22,1765000000\nTSLA,402.00,1765000000\n",
        1766100000));
    /* Weather daily row follows the observation date, not row 0:
     * fetched after midnight, yesterday's high/low must not label
     * today. Null rain keeps the high/low; inverted high/low drops
     * to the rain chance alone. */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"time\":\"2026-12-19T04:15\",\"temperature_2m\":8,"
        "\"weather_code\":96,\"wind_speed_10m\":20},"
        "\"daily\":{\"time\":[\"2026-12-18\",\"2026-12-19\"],"
        "\"temperature_2m_max\":[20,11],\"temperature_2m_min\":[15,6],"
        "\"precipitation_probability_max\":[90,null]}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "thunderstorm with hail") != NULL);
    CHECK(strstr(body, "(4:15 am)") != NULL);
    CHECK(strstr(sub, "High 11C, low 6C - Open-Meteo") != NULL);
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"time\":\"2026-12-19T23:05\",\"temperature_2m\":8,"
        "\"weather_code\":52},"
        "\"daily\":{\"time\":[\"2026-12-18\"],"
        "\"temperature_2m_max\":[20],\"temperature_2m_min\":[15],"
        "\"precipitation_probability_max\":[90]}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "changeable") != NULL);   /* 52 is not a WMO code */
    CHECK(strstr(body, "(11:05 pm)") != NULL);
    /* 97 is: models without explicit hail (GEM over Vancouver)
     * report heavy thunderstorm as 97, not 96/99. */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":97}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "heavy thunderstorm") != NULL);
    CHECK(strstr(sub, "High") == NULL);          /* wrong day's row */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"temperature_2m\":8,\"weather_code\":61},"
        "\"daily\":{\"temperature_2m_max\":[5],\"temperature_2m_min\":[9],"
        "\"precipitation_probability_max\":[40]}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "Rain chance 40%") != NULL);
    /* Tides out of order: soonest first; junk ISO rejected. */
    CHECK(picco_api_parse_tides(
        "[{\"eventDate\":\"2026-12-19T03:49:00Z\",\"value\":2.12},"
        "{\"eventDate\":\"2026-12-18T21:33:00Z\",\"value\":4.57}]",
        1797616800LL, body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "high tide 4.6m") != NULL);
    CHECK(!picco_api_parse_tide_station("[{\"id\":\"--------\"}]",
                                        tid, sizeof(tid)));
    CHECK(!picco_api_parse_tide_station(
        "[{\"id\":\"5cebf1e43d0f4a073c4bc44d\",\"code\":\"99999\"}]",
        tid, sizeof(tid)));

    /* Alerts: the warning beats an earlier statement. */
    CHECK(picco_api_parse_alerts(
        "{\"features\":["
        "{\"properties\":{\"alert_name_en\":\"special weather statement\","
        "\"alert_type\":\"statement\",\"feature_name_en\":\"Metro Vancouver\"}},"
        "{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"warning\",\"feature_name_en\":\"Metro Vancouver\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "wind warning") != NULL);
    CHECK(strstr(sub, "warning") != NULL);
    /* Lemmy: unusable top post doesn't freeze the card. */
    CHECK(picco_api_parse_lemmy(
        "{\"posts\":[{\"post\":{\"name\":\"\\u4e2d\\u6587\\u6807\\u9898\"},"
        "\"counts\":{\"score\":9,\"comments\":9}},"
        "{\"post\":{\"name\":\"Second post wins here\"},"
        "\"counts\":{\"score\":42,\"comments\":7}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "Second post") != NULL);
    CHECK(strstr(sub, "42 points") != NULL);
    /* NASA entities decode; unknown ones never print literally;
     * plain ampersand text stays literal. */
    CHECK(picco_api_parse_nasa(
        "<rss><channel><item>"
        "<title>It&#8217;s Orion &mdash; again</title>"
        "<description>A&nbsp;nebula &bogus; glows &#x201C;bright&#x201D;"
        " near R&amp;D stars</description>"
        "</item></channel></rss>",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "It's Orion - again") != NULL);
    CHECK(strstr(body, "A nebula") != NULL);
    CHECK(strstr(body, "&bogus;") == NULL);
    CHECK(strstr(body, "&#") == NULL);
    CHECK(strstr(body, "\"bright\"") != NULL);
    /* NBSP in provider text stays a space, words don't glue. */
    CHECK(picco_api_parse_wiki(
        "{\"title\":\"Test\",\"extract\":\"10\\u00a0km of caf\\u00e9\"}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "10 km") != NULL);

    /* Alerts: ended alerts are not live warnings, and an
     * all-ended reply is "no alerts", not a failure that keeps
     * the old warning cached. */
    CHECK(picco_api_parse_alerts(
        "{\"features\":[{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"warning\",\"status_en\":\"ended\","
        "\"feature_name_en\":\"Metro Vancouver\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "No weather alerts") != NULL);
    CHECK(picco_api_parse_alerts(
        "{\"features\":["
        "{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"warning\",\"status_en\":\"ended\","
        "\"feature_name_en\":\"Metro Vancouver\"}},"
        "{\"properties\":{\"alert_name_en\":\"special weather statement\","
        "\"alert_type\":\"statement\",\"status_en\":\"active\","
        "\"feature_name_en\":\"Metro Vancouver\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "statement") != NULL);
    CHECK(strstr(sub, "+more") == NULL);   /* ended one doesn't count */
    /* Truncated page of ended alerts is inconclusive, not an
     * all-clear: an active alert may sit past the limit. */
    CHECK(!picco_api_parse_alerts(
        "{\"numberMatched\":4,\"features\":[{\"properties\":{"
        "\"alert_name_en\":\"wind warning\",\"status_en\":\"ended\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    /* Same alert for two areas is one alert, not "(+more)". */
    CHECK(picco_api_parse_alerts(
        "{\"features\":["
        "{\"properties\":{\"alert_name_en\":\"rainfall warning\","
        "\"alert_type\":\"warning\",\"status_en\":\"active\","
        "\"feature_name_en\":\"Metro Vancouver - northeast\"}},"
        "{\"properties\":{\"alert_name_en\":\"rainfall warning\","
        "\"alert_type\":\"warning\",\"status_en\":\"active\","
        "\"feature_name_en\":\"Metro Vancouver - southeast\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "+more") == NULL);
    /* Equal-severity areas: Harry's own (Richmond) wins over
     * whichever area the feed lists first (live 2026-12-23: the
     * Surrey/Langley wind warning hid the Richmond one). A more
     * severe alert elsewhere still outranks a Richmond statement. */
    CHECK(picco_api_parse_alerts(
        "{\"features\":["
        "{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"warning\",\"status_en\":\"issued\","
        "\"feature_name_en\":\"Metro Vancouver - southeast including Surrey and Langley\"}},"
        "{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"warning\",\"status_en\":\"issued\","
        "\"feature_name_en\":\"Metro Vancouver - southwest including Richmond and Delta\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "Richmond") != NULL);
    CHECK(strstr(sub, "+more") == NULL);
    CHECK(picco_api_parse_alerts(
        "{\"features\":["
        "{\"properties\":{\"alert_name_en\":\"special weather statement\","
        "\"alert_type\":\"statement\",\"status_en\":\"issued\","
        "\"feature_name_en\":\"Metro Vancouver - southwest including Richmond and Delta\"}},"
        "{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"warning\",\"status_en\":\"issued\","
        "\"feature_name_en\":\"Metro Vancouver - southeast including Surrey and Langley\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "wind warning") != NULL);
    /* Unknown alert_type falls back to the name's severity. */
    CHECK(picco_api_parse_alerts(
        "{\"features\":["
        "{\"properties\":{\"alert_name_en\":\"special weather statement\","
        "\"alert_type\":\"statement\",\"feature_name_en\":\"Metro Vancouver\"}},"
        "{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"alert\",\"feature_name_en\":\"Metro Vancouver\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "wind warning") != NULL);
    /* Weather stamp: impossible date / junk suffix drops the
     * stamp (and the daily row), never labels the card. */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"time\":\"2026-02-31T04:15\",\"temperature_2m\":8,"
        "\"weather_code\":61},\"daily\":{\"time\":[\"2026-02-31\"],"
        "\"temperature_2m_max\":[20],\"temperature_2m_min\":[15],"
        "\"precipitation_probability_max\":[90]}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "4:15") == NULL);
    CHECK(strstr(sub, "High") == NULL);
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"time\":\"2026-12-19T04:15junk\",\"temperature_2m\":8,"
        "\"weather_code\":61}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "4:15") == NULL);
    /* Seconds get the same range check as hour/minute: an
     * impossible :99 suffix is a corrupt stamp, not a time. */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"time\":\"2026-12-19T04:15:99\",\"temperature_2m\":8,"
        "\"weather_code\":61},\"daily\":{\"time\":[\"2026-12-19\"],"
        "\"temperature_2m_max\":[20],\"temperature_2m_min\":[15]}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "4:15") == NULL);
    CHECK(strstr(sub, "High") == NULL);
    /* A real :SS suffix still stamps. */
    CHECK(picco_api_parse_weather(
        "{\"current\":{\"time\":\"2026-12-19T04:15:30\",\"temperature_2m\":8,"
        "\"weather_code\":61}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "4:15 am") != NULL);
    /* Air: AQI over 300 is hazardous, not merely very unhealthy. */
    CHECK(picco_api_parse_air(
        "{\"current\":{\"us_aqi\":350,\"pm2_5\":200}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "hazardous") != NULL);
    /* Air: band matches the rounded number shown (50.4 -> "50
     * (good)", not "50 (moderate)"; 100.6 -> "101 (unhealthy
     * for some)"). */
    CHECK(picco_api_parse_air(
        "{\"current\":{\"us_aqi\":50.4,\"pm2_5\":6}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "air 50 (good)") != NULL);
    CHECK(picco_api_parse_air(
        "{\"current\":{\"us_aqi\":100.6,\"pm2_5\":6}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "air 101 (unhealthy for some)") != NULL);
    /* Tides: duplicate hilo point is one tide; station scan
     * skips another station listed first. */
    CHECK(!picco_api_parse_tides(
        "[{\"eventDate\":\"2026-12-18T21:33:00Z\",\"value\":4.57},"
        "{\"eventDate\":\"2026-12-18T21:33:00Z\",\"value\":4.57}]",
        1797616800LL, body, sizeof(body), sub, sizeof(sub)));
    CHECK(picco_api_parse_tide_station(
        "[{\"id\":\"aaaaaaaaaaaaaaaaaaaaaaaa\",\"code\":\"99999\"},"
        "{\"id\":\"5cebf1e43d0f4a073c4bc44d\",\"code\":\"07735\"}]",
        tid, sizeof(tid)));
    CHECK(strcmp(tid, "5cebf1e43d0f4a073c4bc44d") == 0);

    /* Cards3/weather4: air stamp, FX real date, Lemmy plurals,
     * tide offset applied (not read as UTC), no -0.0m. */
    CHECK(picco_api_parse_air(
        "{\"current\":{\"time\":\"2026-12-19T16:15\",\"us_aqi\":32,"
        "\"pm2_5\":6.4,\"uv_index\":1.2}}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "4:15 pm") != NULL);
    CHECK(picco_api_parse_fx(
        "[{\"date\":\"2026-02-31\",\"base\":\"CAD\",\"quote\":\"USD\",\"rate\":0.69}]",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "2026-02-31") == NULL);
    CHECK(picco_api_parse_fx(
        "[{\"date\":\"2028-02-29\",\"base\":\"CAD\",\"quote\":\"USD\",\"rate\":0.69}]",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "2028-02-29") != NULL);
    CHECK(picco_api_parse_lemmy(
        "{\"posts\":[{\"post\":{\"name\":\"One point wonder\"},"
        "\"counts\":{\"score\":1,\"comments\":1}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(sub, "1 point, 1 comment") != NULL);
    /* 13:33 at -08:00 is 21:33Z: the high tide, not past. */
    CHECK(picco_api_parse_tides(
        "[{\"eventDate\":\"2026-12-18T13:33:00-08:00\",\"value\":4.57},"
        "{\"eventDate\":\"2026-12-18T19:49:00.000-08:00\",\"value\":-0.04}]",
        1797616800LL, body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "high tide 4.6m") != NULL);
    CHECK(strstr(body, "-0.0") == NULL);
    /* Absurd offset is not a tide time. */
    CHECK(!picco_api_parse_tides(
        "[{\"eventDate\":\"2026-12-18T21:33:00+99:00\",\"value\":4.57},"
        "{\"eventDate\":\"2026-12-19T03:49:00Z\",\"value\":2.12}]",
        1797616800LL, body, sizeof(body), sub, sizeof(sub)));

    /* Alerts: an unreadable active name is not an all-clear.
     * Whitespace/CJK-only names (and nameless features) must fail
     * the parse so the old cache survives, even beside an ended
     * alert; only all-ended is "no alerts". */
    CHECK(!picco_api_parse_alerts(
        "{\"features\":[{\"properties\":{\"alert_name_en\":\"   \","
        "\"alert_type\":\"warning\",\"status_en\":\"active\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_alerts(
        "{\"features\":["
        "{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"warning\",\"status_en\":\"ended\"}},"
        "{\"properties\":{\"alert_name_en\":\"\\u4e2d\\u6587\","
        "\"alert_type\":\"warning\",\"status_en\":\"active\"}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(!picco_api_parse_alerts(
        "{\"features\":["
        "{\"properties\":{\"alert_name_en\":\"wind warning\","
        "\"alert_type\":\"warning\",\"status_en\":\"ended\"}},"
        "{\"properties\":{}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    /* FX: the CAD/USD row wins wherever it is listed. */
    CHECK(picco_api_parse_fx(
        "[{\"date\":\"2026-12-18\",\"base\":\"CAD\",\"quote\":\"EUR\",\"rate\":0.64},"
        "{\"date\":\"2026-12-18\",\"base\":\"CAD\",\"quote\":\"USD\",\"rate\":0.6923}]",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "CAD/USD 0.6923") != NULL);
    /* Lemmy: a deleted/removed top post yields to the next. */
    CHECK(picco_api_parse_lemmy(
        "{\"posts\":[{\"post\":{\"name\":\"Deleted top post\",\"deleted\":true},"
        "\"counts\":{\"score\":999,\"comments\":999}},"
        "{\"post\":{\"name\":\"Removed too\",\"removed\":true},"
        "\"counts\":{\"score\":888,\"comments\":888}},"
        "{\"post\":{\"name\":\"Third post wins here\"},"
        "\"counts\":{\"score\":42,\"comments\":7}}]}",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "Third post") != NULL);
    /* NASA: CDATA after whitespace unwraps instead of vanishing. */
    CHECK(picco_api_parse_nasa(
        "<rss><channel><item>"
        "<title>\n  <![CDATA[Orion over the valley]]>\n</title>"
        "<description>\n<![CDATA[A nebula glows.]]>\n</description>"
        "</item></channel></rss>",
        body, sizeof(body), sub, sizeof(sub)));
    CHECK(strstr(body, "Orion over the valley") != NULL);
    CHECK(strstr(body, "nebula") != NULL);
    /* Tides: an exact station code beats a codeless row first. */
    CHECK(picco_api_parse_tide_station(
        "[{\"id\":\"aaaaaaaaaaaaaaaaaaaaaaaa\"},"
        "{\"id\":\"5cebf1e43d0f4a073c4bc44d\",\"code\":\"07735\"}]",
        tid, sizeof(tid)));
    CHECK(strcmp(tid, "5cebf1e43d0f4a073c4bc44d") == 0);

    if (failures) printf("%d failures\n", failures);
    else printf("all apicards tests passed\n");
    return failures ? 1 : 0;
}
