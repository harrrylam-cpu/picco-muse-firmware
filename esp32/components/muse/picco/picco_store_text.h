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
