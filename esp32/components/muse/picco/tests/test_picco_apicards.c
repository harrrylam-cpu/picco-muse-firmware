/* Host tests for picco_apicards.c pure parsers. Not built into firmware.
 *   cc -Wall -Wextra -Werror -DPICCO_APICARDS_HOST_TEST -I.. \
 *      -I../../../../managed_components/espressif__cjson/cJSON \
 *      test_picco_apicards.c ../picco_apicards.c \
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
    CHECK(strstr(body, "Vancouver 8C, rain") != NULL);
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
        "NVDA,181.22,1766000000\nTSLA,402.00,1766000000\n"));
    CHECK(!picco_api_parse_stocks("AAPL,271.40,1766000000\n"));
    CHECK(!picco_api_parse_stocks(
        "{\"ok\":false,\"error\":\"unknown_action\"}\n"));
    CHECK(!picco_api_parse_stocks(
        "AAPL,-1,1766000000\nMSFT,0,1766000000\n"
        "NVDA,181.22,123\nTSLA,402.00,1766000000\n"));
    CHECK(!picco_api_parse_stocks(NULL));

    if (failures) printf("%d failures\n", failures);
    else printf("all apicards tests passed\n");
    return failures ? 1 : 0;
}
