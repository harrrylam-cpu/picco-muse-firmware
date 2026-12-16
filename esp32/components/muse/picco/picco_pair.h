/*
 * BOOX Picco — sign in to your Apps Script (and so Google Drive) with a code:
 * the Picco shows a QR code, you approve it on your phone while signed in to
 * Google, and the Picco receives its own device key.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool busy;
    bool linked;      /* a key is stored */
    uint32_t seq;
    char code[8];
    char url[256];    /* what the QR code opens */
    char status[96];
} picco_pair_status_t;

esp_err_t picco_pair_start(void);
void picco_pair_cancel(void);
void picco_pair_get_status(picco_pair_status_t *out);

#ifdef __cplusplus
}
#endif
