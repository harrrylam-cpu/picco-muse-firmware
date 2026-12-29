/* HTTP redirect-following open: the one out-of-line copy
 * (reduction step 2b; the header inline was compiled into both
 * picco_update and picco_comics). Body unchanged. */
#include "picco_http.h"

int picco_http_open_follow_deadline(esp_http_client_handle_t c,
                                    int64_t deadline_us)
{
    /* An https start must stay https across redirects: catalogs and other
     * unsigned bodies have no sha to catch a silent downgrade to http. */
    char scheme[16] = "";
    /* Case-insensitive: an "HTTPS://" start (accepted by the URL
     * validators) must get the same downgrade protection, and a
     * redirect back to "HTTPS://" is not a downgrade. */
    bool started_https = esp_http_client_get_url(c, scheme, sizeof(scheme)) == ESP_OK &&
                         strncasecmp(scheme, "https://", 8) == 0;
    /* One shared drain budget for every hop: redirect bodies are
     * small and arrive at once when the server is honest. */
    int64_t flush_deadline_us = picco_http_deadline_in_ms(10000);
    if (deadline_us && deadline_us < flush_deadline_us)
        flush_deadline_us = deadline_us;
    for (int i = 0; i < 6; ++i) {
        if (picco_http_deadline_expired(deadline_us)) return -1;
        if (esp_http_client_open(c, 0) != ESP_OK) return -1;
        esp_http_client_fetch_headers(c);
        if (esp_http_client_get_status_code(c) == 0) {   /* header fetch failed/timed out */
            esp_http_client_close(c);
            return -1;
        }
        if (!picco_http_is_redirect(c)) return esp_http_client_get_status_code(c);
        if (esp_http_client_set_redirection(c) != ESP_OK) {   /* 3xx without Location */
            picco_http_flush_bounded(c, flush_deadline_us);
            esp_http_client_close(c);
            return -1;
        }
        if (started_https) {
            scheme[0] = '\0';
            if (esp_http_client_get_url(c, scheme, sizeof(scheme)) != ESP_OK ||
                strncasecmp(scheme, "https://", 8) != 0) {
                picco_http_flush_bounded(c, flush_deadline_us);
                esp_http_client_close(c);
                return -1;
            }
        }
        picco_http_flush_bounded(c, flush_deadline_us);
        esp_http_client_close(c);
    }
    return -1;
}

int picco_http_open_follow(esp_http_client_handle_t c)
{
    return picco_http_open_follow_deadline(c, 0);
}
