/*
 * BOOX Picco — small esp_http_client helpers.
 */
#pragma once

#include <stdbool.h>
#include <string.h>
#include <strings.h>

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
    /* An https start must stay https across redirects: catalogs and other
     * unsigned bodies have no sha to catch a silent downgrade to http. */
    char scheme[16] = "";
    /* Case-insensitive: an "HTTPS://" start (accepted by the URL
     * validators) must get the same downgrade protection, and a
     * redirect back to "HTTPS://" is not a downgrade. */
    bool started_https = esp_http_client_get_url(c, scheme, sizeof(scheme)) == ESP_OK &&
                         strncasecmp(scheme, "https://", 8) == 0;
    for (int i = 0; i < 6; ++i) {
        if (esp_http_client_open(c, 0) != ESP_OK) return -1;
        esp_http_client_fetch_headers(c);
        if (esp_http_client_get_status_code(c) == 0) {   /* header fetch failed/timed out */
            esp_http_client_close(c);
            return -1;
        }
        if (!picco_http_is_redirect(c)) return esp_http_client_get_status_code(c);
        if (esp_http_client_set_redirection(c) != ESP_OK) {   /* 3xx without Location */
            esp_http_client_flush_response(c, NULL);
            esp_http_client_close(c);
            return -1;
        }
        if (started_https) {
            scheme[0] = '\0';
            if (esp_http_client_get_url(c, scheme, sizeof(scheme)) != ESP_OK ||
                strncasecmp(scheme, "https://", 8) != 0) {
                esp_http_client_flush_response(c, NULL);
                esp_http_client_close(c);
                return -1;
            }
        }
        esp_http_client_flush_response(c, NULL);
        esp_http_client_close(c);
    }
    return -1;
}
