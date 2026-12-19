/* Host tests for picco_store_text.h. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_store_text.c -o /tmp/t && /tmp/t
 */
#include "picco_store_text.h"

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

    if (failures) printf("%d failures\n", failures);
    else printf("all store-text tests passed\n");
    return failures ? 1 : 0;
}
