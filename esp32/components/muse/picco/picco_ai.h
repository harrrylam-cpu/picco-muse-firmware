/*
 * BOOX Picco — AI through your Apps Script (Gemini by default).
 * The Picco sends a task, a question and some context; the script holds the
 * API key and calls the model. Answers are plain text sized for e-ink.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* task: ask, explain, recap, define, next, note, app */
esp_err_t picco_ai_start(const char *task, const char *question, const char *context);
bool picco_ai_configured(void);

typedef struct {
    bool busy;
    bool ok;
    uint32_t seq;          /* bumps when anything changes */
    char task[16];
    char status[64];
    uint32_t sugg_seq;     /* bumps when new suggestions arrive */
    uint32_t elapsed_s;    /* seconds thinking, while busy (not quiet) */
} picco_ai_status_t;
void picco_ai_get_status(picco_ai_status_t *out);
const char *picco_ai_text(void);   /* the last answer ("" if none) */
/* Suggested questions for now (Gemini writes them from the context), fetched
 * quietly: the last answer and status stay as they are. */
esp_err_t picco_ai_suggest_start(const char *context);
bool picco_ai_busy(void);            /* any job, quiet suggestions included */
void picco_ai_abandon_if_hung(void); /* hung worker must not wedge busy/sleep/USB */
bool picco_ai_suggest_pending(void); /* the quiet suggestions job is running */
const char *picco_ai_suggestions(void);   /* one per line ("" until they come) */

#ifdef __cplusplus
}
#endif
