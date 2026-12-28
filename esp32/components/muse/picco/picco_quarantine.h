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

/* Lookup verdict: absent (ENOENT) is the only proof of not
 * quarantined. Any other open/read failure is UNKNOWN and must
 * fail closed for auto-open — conflating it with absent let a
 * crasher auto-resume on a transient SD error. */
typedef enum {
    PICCO_Q_LOOKUP_NO = 0,
    PICCO_Q_LOOKUP_YES,
    PICCO_Q_LOOKUP_UNKNOWN,
} picco_q_lookup_t;

static inline picco_q_lookup_t picco_q_lookup_decide(bool matched,
                                                      bool absent,
                                                      bool read_error)
{
    if (matched) return PICCO_Q_LOOKUP_YES;
    if (read_error || !absent) return PICCO_Q_LOOKUP_UNKNOWN;
    return PICCO_Q_LOOKUP_NO;
}

/* Manual-retry plan, in execution order: record the suspect
 * FIRST, forgive SECOND, open THIRD. Forgiving before the
 * suspect mark landed erased the quarantine when the mark
 * then failed (or the retry crashed before any new suspect
 * was durable), and the crasher auto-resumed next boot.
 * Forgive only on a proven YES: an UNKNOWN lookup (SD error)
 * must not rewrite the list it could not read, though Harry's
 * tap still opens; auto-open stays blocked for YES/UNKNOWN. */
typedef struct {
    bool allowed;
    bool forgive_after_mark;
} picco_q_retry_t;

static inline picco_q_retry_t picco_q_retry_plan(
    picco_q_lookup_t lookup, bool manual_tap)
{
    picco_q_retry_t p;
    p.allowed = lookup == PICCO_Q_LOOKUP_NO || manual_tap;
    p.forgive_after_mark =
        manual_tap && lookup == PICCO_Q_LOOKUP_YES;
    return p;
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
    if (!line || !line[0] || line[0] == '\r' || line[0] == '\n')
        return false;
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

/* Forgive rewrite filter: keep every entry except the forgiven
 * one (kind NULL = forgive all, the Stats button). Blank lines
 * drop; torn/unparseable lines keep — quarantine entries are
 * never deleted except by Harry's explicit forgive, so the
 * rewrite streams line by line with no entry cap (the old
 * 32-entry keep buffer silently un-quarantined entry 33+ when
 * Harry forgave any one item). */
static inline bool picco_q_forgive_keep(const char *line,
                                        const char *kind,
                                        const char *id)
{
    if (!line || !line[0] || line[0] == '\r' || line[0] == '\n')
        return false;
    if (!kind) return false;   /* forgive all */
    return !picco_q_line_matches(line, kind, id);
}

/* Diagnostics payload section (Boss A- minus, 2026-12-25): the
 * auto-sent crash diagnostics carry the quarantine list, not
 * just Stats. Streaming builder so the caller feeds opening_bad
 * lines one at a time (true total count, no whole-file buffer).
 * Byte-capped by the caller's buffer: items that do not fit are
 * counted and the finish line states "+N more, truncated" —
 * never unbounded, never silently dropped. Empty/absent list
 * finishes as exactly "quarantine: 0". */
typedef struct {
    char *out;
    size_t cap;
    size_t used;
    int total;
    int shown;
} picco_q_diag_t;

static inline bool picco_q_diag_put(picco_q_diag_t *d,
                                    const char *s, size_t len)
{
    if (d->used + len >= d->cap) return false;
    memcpy(d->out + d->used, s, len);
    d->used += len;
    d->out[d->used] = '\0';
    return true;
}
static inline bool picco_q_diag_puts(picco_q_diag_t *d, const char *s)
{
    return picco_q_diag_put(d, s, strlen(s));
}
static inline void picco_q_diag_put_int(picco_q_diag_t *d, int v)
{
    char num[12];
    int n = 0;
    if (v == 0) num[n++] = '0';
    char rev[12];
    int r = 0;
    while (v > 0) { rev[r++] = (char)('0' + v % 10); v /= 10; }
    while (r > 0) num[n++] = rev[--r];
    picco_q_diag_put(d, num, (size_t)n);
}

static inline void picco_q_diag_init(picco_q_diag_t *d,
                                     char *out, size_t cap)
{
    d->out = out; d->cap = cap; d->used = 0;
    d->total = 0; d->shown = 0;
    if (cap) out[0] = '\0';
    picco_q_diag_puts(d, "quarantine list:\n");
}

static inline void picco_q_diag_add(picco_q_diag_t *d, const char *line)
{
    char kind[16], reason[24], id[224];
    if (!picco_q_parse_line(line, kind, sizeof(kind), reason,
                            sizeof(reason), id, sizeof(id)))
        return;   /* blank/torn lines are not quarantine entries */
    d->total++;
    const char *base = strrchr(id, '/');
    base = base ? base + 1 : id;
    size_t blen = strlen(base);
    if (blen > 40) blen = 40;
    /* "- name (kind, reason)\n", reserving room for the finish
     * line so truncation is always statable. */
    size_t need = 2 + blen + 2 + strlen(kind) + 2 +
                  strlen(reason) + 2;
    if (d->used + need + 48 >= d->cap) return;
    picco_q_diag_puts(d, "- ");
    picco_q_diag_put(d, base, blen);
    picco_q_diag_puts(d, " (");
    picco_q_diag_puts(d, kind);
    picco_q_diag_puts(d, ", ");
    picco_q_diag_puts(d, reason);
    picco_q_diag_puts(d, ")\n");
    d->shown++;
}

/* Returns the total entry count. */
static inline int picco_q_diag_finish(picco_q_diag_t *d)
{
    if (d->total == 0) {
        d->used = 0;
        if (d->cap) d->out[0] = '\0';
        picco_q_diag_puts(d, "quarantine: 0");
        return 0;
    }
    picco_q_diag_puts(d, "quarantine: ");
    picco_q_diag_put_int(d, d->total);
    if (d->shown < d->total) {
        picco_q_diag_puts(d, " (+");
        picco_q_diag_put_int(d, d->total - d->shown);
        picco_q_diag_puts(d, " more, truncated)");
    }
    return d->total;
}
