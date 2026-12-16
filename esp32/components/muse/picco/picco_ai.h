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
    char task[12];
    char status[64];
} picco_ai_status_t;
void picco_ai_get_status(picco_ai_status_t *out);
const char *picco_ai_text(void);   /* the last answer ("" if none) */

#ifdef __cplusplus
}
#endif
