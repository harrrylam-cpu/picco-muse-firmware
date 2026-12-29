/*
 * BOOX Picco — small esp_http_client helpers.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

#include "esp_http_client.h"
#include "esp_timer.h"

/* Wall-clock deadline for a transfer: timeout_ms is per socket op,
 * so a server trickling a byte just inside every op holds the
 * caller (and the heavy slot / a sleep wake) indefinitely. The
 * size caps bound bytes, not time; these bound time. Checks land
 * between chunks/events, so expiry overshoots by at most one
 * in-flight op's timeout. */
static inline int64_t picco_http_deadline_in_ms(int64_t ms)
{
    return esp_timer_get_time() + ms * 1000;
}

static inline bool picco_http_deadline_expired(int64_t deadline_us)
{
    return deadline_us && esp_timer_get_time() > deadline_us;
}

/* Deadline state for transfers with no body handler (bare POSTs):
 * wire picco_http_deadline_ev as the event_handler with this as
 * user_data and perform() aborts at the deadline instead of
 * draining a trickling reply forever. timed_out lets the caller
 * tell expiry from a transport failure (expiry is not retryable:
 * retrying just spends the same budget again). */
typedef struct {
    int64_t deadline_us;
    bool timed_out;
} picco_http_deadline_t;

static inline esp_err_t picco_http_deadline_ev(esp_http_client_event_t *evt)
{
    picco_http_deadline_t *d = (picco_http_deadline_t *)evt->user_data;
    if (d && picco_http_deadline_expired(d->deadline_us)) {
        d->timed_out = true;
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

/* Drain a redirect body, bounded in time and bytes.
 * esp_http_client_flush_response() reads to end-of-body with a
 * fresh per-op timeout on every read: a huge or trickling 302
 * body stalls the follow (and the heavy slot) without limit.
 * The body is discarded either way and close() follows, so
 * stopping the drain early loses nothing. */
static inline void picco_http_flush_bounded(esp_http_client_handle_t c,
                                            int64_t deadline_us)
{
    char buf[512];
    size_t total = 0;
    while (total < 128 * 1024) {
        if (picco_http_deadline_expired(deadline_us)) break;
        int n = esp_http_client_read(c, buf, sizeof(buf));
        if (n <= 0) break;
        total += (size_t)n;
    }
}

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
#ifdef __cplusplus
extern "C" {
#endif
int picco_http_open_follow(esp_http_client_handle_t c);  /* out-of-line: one copy, see .c (step 2b) */
/* Deadline-aware follow: no hop starts after deadline_us (0 =
 * none), so a caller's whole-task budget bounds the redirect
 * phase too, not just the body reads after it. Overshoot is at
 * most one in-flight op's timeout_ms. */
int picco_http_open_follow_deadline(esp_http_client_handle_t c,
                                    int64_t deadline_us);
#ifdef __cplusplus
}
#endif
