/*
 * BOOX Picco: recent log lines, sent to your Drive (Picco/logs) through the
 * Apps Script, so a log never has to be copied off a serial console.
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Start keeping log lines (call once, early). Notes why the last start-up ended. */
void picco_logs_init(void);

/* POST the kept lines (and, after a crash, the lines from before it) to the
 * script, and mirror the session to the spreadsheet's Logs tab (rewritten
 * each boot, then batch-appended, throttled). Blocking HTTP; call from a
 * background task. True if the Drive log was stored. */
bool picco_logs_upload(const char *why);

/* The last start-up ended in a crash that hasn't been sent yet. */
bool picco_logs_crash_pending(void);

/* picco_logs_upload() on a background task. */
void picco_logs_upload_async(const char *why);

#ifdef __cplusplus
}
#endif
