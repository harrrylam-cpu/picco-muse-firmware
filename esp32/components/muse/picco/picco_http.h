/*
 * BOOX Picco — small esp_http_client helpers.
 */
#pragma once

#include <stdbool.h>

#include "esp_http_client.h"

/* Apps Script, GitHub releases and many feeds answer 302 first. With
 * esp_http_client_perform() the 302's own HTML body still arrives as
 * HTTP_EVENT_ON_DATA, ahead of the real reply, and breaks JSON parsing.
 * Body handlers call this and skip data while it returns true. */
static inline bool picco_http_is_redirect(esp_http_client_handle_t c)
{
    int st = esp_http_client_get_status_code(c);
    return st >= 300 && st < 400 && st != 304;
}

/* esp_http_client_open() never follows redirects by itself (only perform()
 * does). Open, follow up to 5 of them, and return the final status (or -1). */
static inline int picco_http_open_follow(esp_http_client_handle_t c)
{
    for (int i = 0; i < 6; ++i) {
        if (esp_http_client_open(c, 0) != ESP_OK) return -1;
        esp_http_client_fetch_headers(c);
        if (!picco_http_is_redirect(c)) return esp_http_client_get_status_code(c);
        esp_http_client_set_redirection(c);
        esp_http_client_flush_response(c, NULL);
        esp_http_client_close(c);
    }
    return -1;
}
