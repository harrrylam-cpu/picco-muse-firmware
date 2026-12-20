/*
 * Text-first Muse Agent client for BOOX Picco (no mic/speaker).
 *
 * This is the LIVE dash path: a typed prompt goes to Harry's real Muse
 * agent (dash) over Home Link's encrypted Noise session, and the agent's
 * reply streams back. Protocol (same as muse_chat_link.c, which only does
 * voice notes on this board because CONFIG_MUSE_HATCH=n):
 *   1. POST /chat/subscribe {}        -> NDJSON reply events, held open
 *   2. POST /chat/stream {node_id, message, output_modality:"text"}
 *                                     -> ack {message_id, reply_to_message_id}
 *   3. delta.text_append events accumulate; message.assistant /
 *      delta.message_done finals commit. Correlated by reply_to_message_id.
 * The turn ends after a quiet settle once a final arrived, or on timeout.
 * Replies are archived to /sdcard/muse/; a fresh-news turn also refreshes
 * the briefing cache (/sdcard/.picco_state/dash-briefing.txt).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool busy;          /* a turn is in flight (research can take minutes) */
    bool pending;       /* busy, queued, or auto-retry scheduled: the turn
                         * is not finished even while busy reads false
                         * between a failure and its one auto-retry */
    uint32_t turn;      /* ownership token: bumps per accepted new turn
                         * (auto-retry keeps it); a consumer that sent a
                         * turn must only consume/cancel while it matches,
                         * a queued turn can be replaced by another sender */
    bool connected;     /* Link session ready to take a turn */
    bool ok;            /* last finished turn produced a reply */
    bool failed;        /* last turn failed/timed out (Retry tap) */
    bool news;          /* the current/last turn is a fresh-news briefing */
    char prompt[256];
    char status[80];
    uint32_t seq;       /* bumps on every change (reply growth included) */
    uint32_t elapsed_s; /* seconds since the turn started, while busy */
} picco_muse_state_t;

/* Send a typed prompt to dash. ESP_ERR_INVALID_STATE if busy or Link down. */
esp_err_t picco_muse_send_text(const char *prompt);
/* Harry's "Fresh news": dash researches and writes a briefing, live. */
esp_err_t picco_muse_fresh_news(void);
/* Tap-driven follow-up: Harry tapped one of dash's OPTIONS choices.
 * briefing=true only for Fresh news: themed Trivia/Adventure/History
 * batches must not overwrite the briefing cache / seen headlines. */
esp_err_t picco_muse_tap_option(const char *choice, bool briefing);
void picco_muse_cancel(void);
/* Re-send the last prompt verbatim (Retry tap after a failure). */
esp_err_t picco_muse_retry_last(void);
/* Harry's thumbs up/down topic preferences, appended to every
 * news/doomscroll prompt. Set by the UI from its SD prefs file. */
void picco_muse_set_prefs(const char *prefs);
/* Drive settle/timeout finalization; call from the UI tick. Cheap. */
void picco_muse_tick(void);
void picco_muse_get_state(picco_muse_state_t *out);
/* Reply so far (committed finals + streaming delta), NUL-terminated.
 * Owned by the client; copy it if you keep it across turns. */
const char *picco_muse_reply(void);

#ifdef __cplusplus
}
#endif
