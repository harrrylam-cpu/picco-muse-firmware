/*
 * BOOX Picco — crash quarantine, pure logic (host-testable).
 *
 * Harry's decision (via Boss, 2026-12-25): "crash-quarantine
 * after one crash". Before a risky open (book / manga chapter /
 * app) the suspect is recorded on SD (opening.txt). If the next
 * boot is a crash reset, that suspect moves to the quarantine
 * list (opening_bad.txt): never auto-resumed, never deleted,
 * forgiven only by Harry's explicit tap. A clean reset (OTA /
 * sleep / power-on reboot mid-open) never quarantines — the
 * suspect record is simply dropped. A crash with a guard armed
 * but no recorded suspect quarantines the resume state only,
 * never inventing a content entry.
 *
 * Quarantine state is independent of the bad-boot counter
 * (picco_safemode_*): clean-cycle clearing of that counter, if
 * Harry ever approves it, must not unquarantine anything. Only
 * a manual tap forgives; clean boots/sleep/time never do.
 *
 * Line format in both files: "kind<TAB>reason<TAB>id" where id
 * is a path (book/manga) or app id. Legacy bare-path lines in
 * opening_bad.txt parse as kind=book, reason=open.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef enum {
    PICCO_Q_NONE = 0,     /* nothing recorded, nothing armed */
    PICCO_Q_QUARANTINE,   /* crash + known suspect: quarantine it */
    PICCO_Q_CLEAR_SUSPECT,/* clean reset: drop suspect, no quarantine */
    PICCO_Q_RESUME_ONLY,  /* crash, suspect unknown: resume state only */
} picco_q_boot_t;

static inline picco_q_boot_t picco_q_boot_decide(bool crash_reset,
                                                 bool suspect_known,
                                                 bool guard_armed)
{
    if (!crash_reset) return PICCO_Q_CLEAR_SUSPECT;
    if (suspect_known) return PICCO_Q_QUARANTINE;
    if (guard_armed) return PICCO_Q_RESUME_ONLY;
    return PICCO_Q_NONE;
}

/* Quarantined content never auto-opens; Harry's explicit tap
 * retries it (and forgives the entry). */
static inline bool picco_q_open_allowed(bool quarantined, bool manual_tap)
{
    return !quarantined || manual_tap;
}

static inline bool picco_q_copy(char *dst, size_t cap,
                                const char *src, size_t len)
{
    if (!dst) return true;   /* caller skipping this field */
    if (cap == 0 || len >= cap) return false;
    memcpy(dst, src, len);
    dst[len] = '\0';
    return true;
}

/* Parse one line (no trailing newline needed). False on blank /
 * torn lines. Any output may be NULL to skip it. */
static inline bool picco_q_parse_line(const char *line,
                                      char *kind, size_t kind_cap,
                                      char *reason, size_t reason_cap,
                                      char *id, size_t id_cap)
{
    if (!line || !line[0]) return false;
    const char *t1 = strchr(line, '\t');
    if (!t1) {   /* legacy bare path */
        return picco_q_copy(kind, kind_cap, "book", 4) &&
               picco_q_copy(reason, reason_cap, "open", 4) &&
               picco_q_copy(id, id_cap, line,
                            strcspn(line, "\r\n"));
    }
    const char *t2 = strchr(t1 + 1, '\t');
    if (!t2 || t1 == line || t2 == t1 + 1 || !t2[1] ||
        t2[1] == '\r' || t2[1] == '\n')
        return false;
    return picco_q_copy(kind, kind_cap, line, (size_t)(t1 - line)) &&
           picco_q_copy(reason, reason_cap, t1 + 1,
                        (size_t)(t2 - t1 - 1)) &&
           picco_q_copy(id, id_cap, t2 + 1, strcspn(t2 + 1, "\r\n"));
}

/* Format one line (no newline). Length written, or -1 if it
 * would truncate — a clipped id would quarantine/forgive the
 * wrong item. */
static inline int picco_q_format_line(char *out, size_t cap,
                                      const char *kind,
                                      const char *reason,
                                      const char *id)
{
    if (!out || !kind || !reason || !id || !kind[0] || !id[0])
        return -1;
    size_t need = strlen(kind) + 1 + strlen(reason) + 1 +
                  strlen(id) + 1;
    if (need > cap) return -1;
    char *p = out;
    size_t n = strlen(kind);   memcpy(p, kind, n);   p += n; *p++ = '\t';
    n = strlen(reason);        memcpy(p, reason, n); p += n; *p++ = '\t';
    n = strlen(id);            memcpy(p, id, n);     p += n; *p = '\0';
    return (int)(p - out);
}

static inline bool picco_q_line_matches(const char *line,
                                        const char *kind,
                                        const char *id)
{
    char k[16], i[224];
    if (!picco_q_parse_line(line, k, sizeof(k), NULL, 0,
                            i, sizeof(i)))
        return false;
    return strcmp(k, kind) == 0 && strcmp(i, id) == 0;
}
