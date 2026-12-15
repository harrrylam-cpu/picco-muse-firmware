/*
 * Text-first Muse Agent client for BOOX Picco (no mic/speaker).
 * Sends typed prompts over Home Link's encrypted Noise session (POST /chat/stream)
 * and buffers reply text for crisp E-Ink reading and /sdcard/muse/ archiving.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool busy;
    bool connected;
    char prompt[256];
    char reply[2048];
    char status[64];
} picco_muse_state_t;

esp_err_t picco_muse_send_text(const char *prompt);
void picco_muse_get_state(picco_muse_state_t *out);

#ifdef __cplusplus
}
#endif
