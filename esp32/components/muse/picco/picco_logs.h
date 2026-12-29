/*
 * BOOX Picco: recent log lines, sent to your Drive (Picco/logs) through the
 * Apps Script, so a log never has to be copied off a serial console.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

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
/* As picco_logs_upload, with every POST capped at
 * task_deadline_us (0 = per-POST deadlines only). */
bool picco_logs_upload_budget(const char *why, int64_t task_deadline_us);

/* The last start-up ended in a crash that hasn't been sent yet. */
bool picco_logs_crash_pending(void);

/* Diagnostics to dash (Harry, auto-send only): previous boot's log
 * tail after a crash ("" if none) and why it ended. No secrets:
 * log lines only, same content as the Drive log upload. */
const char *picco_logs_crash_tail(void);
const char *picco_logs_reset_reason(void);

/* picco_logs_upload() on a background task. */
void picco_logs_upload_async(const char *why);

#ifdef __cplusplus
}
#endif
