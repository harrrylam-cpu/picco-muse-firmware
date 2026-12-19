/* Store text (weather/dashboard) pure helpers, host-tested
 * (tests/test_picco_store_text.c). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* The Apps Script weather action answers HTTP 200 even when it
 * could not get a forecast ("Vancouver\n\nWeather unavailable:
 * ..." / "The weather service didn't answer (503)."), and a
 * wrong sync token gets a JSON error body, also 200. Caching
 * either replaced Harry's good saved weather with the error and
 * labelled it "Updated". A real reply (weatherText_ in Code.gs)
 * always carries the "Now:" line and a "Today:" forecast row. */
static inline bool picco_store_weather_text_ok(const char *text)
{
    if (!text || !text[0]) return false;
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n')
        text++;
    if (*text == '{' || *text == '<') return false;   /* JSON/HTML error page */
    bool now_line = strncmp(text, "Now:", 4) == 0 ||
                    strstr(text, "\nNow:") != NULL;
    bool today_line = strncmp(text, "Today:", 6) == 0 ||
                      strstr(text, "\nToday:") != NULL;
    return now_line && today_line;
}

/* Dashboard text is the app author's own, so it is not
 * second-guessed - except an HTML page (sign-in wall, captive
 * portal, 200-error page) or a blank reply, either of which
 * replaced the saved dashboard and was labelled "Updated",
 * exactly the weather bug above. Plain text starting with
 * "<3" and friends still passes. */
static inline bool picco_store_dashboard_text_ok(const char *text)
{
    if (!text) return false;
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n')
        text++;
    if (!*text) return false;
    static const char *const HTML[] = {
        "<!doctype", "<html", "<head", "<body",
    };
    for (size_t i = 0; i < sizeof(HTML) / sizeof(HTML[0]); i++) {
        size_t n = strlen(HTML[i]);
        size_t k = 0;
        while (k < n && text[k] &&
               (text[k] | 0x20) == HTML[i][k]) k++;
        if (k == n) return false;
    }
    return true;
}

/* The UI copies the store status while the fetch task writes it:
 * a torn copy could carry no NUL inside the buffer (the page
 * then reads past it) or control bytes from a half-written
 * string. Force termination and blank controls, like the sync
 * status copy already does. */
static inline void picco_store_status_sane(char *status, size_t cap)
{
    if (!status || cap == 0) return;
    status[cap - 1] = '\0';
    for (size_t i = 0; status[i]; i++) {
        unsigned char c = (unsigned char)status[i];
        if (c < 0x20 || c == 0x7f) status[i] = ' ';
    }
}
