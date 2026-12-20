/* Pure helpers for picco_ai.c, host-tested (tests/test_picco_ai.c). */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* Task names go into the request URL unencoded: lowercase words joined
 * by single hyphens only (translate-yue), so a stray "&"/"#" can never
 * smuggle extra query parameters. */
static inline bool picco_ai_task_valid(const char *task)
{
    if (!task || !task[0]) return false;
    size_t n = 0;
    bool hyphen = true;   /* also rejects a leading hyphen */
    for (const char *p = task; *p; p++, n++) {
        if (*p >= 'a' && *p <= 'z') hyphen = false;
        else if (*p == '-' && !hyphen) hyphen = true;
        else return false;
    }
    return !hyphen && n < 16;   /* fits picco_ai_status_t.task */
}

/* Percent-encode a query value, truncating only at a whole byte. The
 * old loop reserved four bytes for every input byte, so an exactly
 * full buffer silently dropped the last byte -- possibly half of a
 * UTF-8 character at the end of the question/context. */
static inline void picco_ai_url_encode(const char *in, char *out, size_t cap)
{
    static const char HEX[] = "0123456789ABCDEF";
    if (!out || cap == 0) return;
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)(in ? in : ""); *p; ++p) {
        bool safe = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                    (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' ||
                    *p == '.' || *p == '~';
        size_t need = safe ? 1 : 3;
        if (o + need >= cap) break;
        if (safe) {
            out[o++] = (char)*p;
        } else {
            out[o++] = '%';
            out[o++] = HEX[*p >> 4];
            out[o++] = HEX[*p & 15];
        }
    }
    out[o] = '\0';
}

/* strlcpy that never leaves a split UTF-8 sequence at the cut, but
 * keeps a complete multi-byte character ending exactly at the cut. */
static inline void picco_ai_copy_utf8(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src) return;
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        size_t i = n;
        while (i && ((unsigned char)src[i - 1] & 0xC0) == 0x80) i--;
        if (i == n) {           /* ends on ASCII or a lone lead byte */
            if (n && (unsigned char)src[n - 1] >= 0xC0) n--;
        } else if (!i) {
            n = 0;              /* nothing but continuation bytes */
        } else {
            unsigned char lead = (unsigned char)src[i - 1];
            if (lead < 0xC0) n = i;   /* orphan continuations */
            else {
                size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
                if (n - (i - 1) < need) n = i - 1;
            }
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* The request URL carries the sync token: Apps Script is https-only,
 * so a stored http:// (or schemeless) URL would send it in clear.
 * Scheme match is case-insensitive; the caller lowercases it so the
 * redirect follower's https check sees it too. Host required. */
static inline bool picco_ai_url_https(const char *url)
{
    if (!url) return false;
    const char *want = "https://";
    for (int i = 0; i < 8; i++) {
        char c = url[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != want[i]) return false;
    }
    const char *host = url + 8;
    if (!*host || *host == '/' || *host == '?' || *host == '#') return false;
    for (const char *q = url; *q; q++)
        if ((unsigned char)*q <= 0x20 || (unsigned char)*q == 0x7F ||
            *q == '"' || *q == '\\') return false;
    return true;
}

/* Answer text: UTF-8-safe cut, then drop CRs (CRLF would double-space
 * every line) and blank other controls that render as tofu. Newlines
 * and tabs stay. */
static inline void picco_ai_copy_answer(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    picco_ai_copy_utf8(dst, cap, src ? src : "");
    char *w = dst;
    for (char *r = dst; *r; r++) {
        unsigned char c = (unsigned char)*r;
        if (c == '\r') continue;
        *w++ = (c < 0x20 && c != '\n' && c != '\t') || c == 0x7F ? ' ' : *r;
    }
    *w = '\0';
}

/* Real answer content, not just bytes: a whitespace/control-only
 * "ok" reply used to settle as Done and show a blank answer page
 * with follow-up chips. UTF-8 bytes >= 0x80 are content. */
static inline bool picco_ai_has_content(const char *text)
{
    if (!text) return false;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        if (*p > ' ' && *p != 0x7F) return true;
    return false;
}

/* Status line: one line of printable text (script error strings can
 * carry newlines/controls that render as tofu). UTF-8 safe cut. */
static inline void picco_ai_copy_status(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    picco_ai_copy_utf8(dst, cap, src ? src : "");
    for (char *p = dst; *p; p++)
        if ((unsigned char)*p < 0x20 || (unsigned char)*p == 0x7F) *p = ' ';
}

/* A status copy taken while the worker writes it can be torn: force
 * NUL termination and blank controls in both strings. */
static inline void picco_ai_status_sane(char *task, size_t task_cap,
                                        char *status, size_t status_cap)
{
    if (task && task_cap) {
        task[task_cap - 1] = '\0';
        for (char *q = task; *q; q++)
            if ((unsigned char)*q < 0x20 || (unsigned char)*q == 0x7F)
                *q = ' ';
    }
    if (status && status_cap) {
        status[status_cap - 1] = '\0';
        for (char *q = status; *q; q++)
            if ((unsigned char)*q < 0x20 || (unsigned char)*q == 0x7F)
                *q = ' ';
    }
}

/* Non-200 from the script is not "Wi-Fi?": name the code so a
 * redeploy/auth problem doesn't send Harry checking his router.
 * Code 0 means no HTTP answer at all. */
static inline void picco_ai_http_message(int code, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    if (code <= 0)
        snprintf(out, cap, "Couldn't reach your Apps Script (Wi-Fi?)");
    else if (code == 401 || code == 403)
        snprintf(out, cap, "Apps Script refused (HTTP %d) - check Connect",
                 code);
    else if (code == 404)
        snprintf(out, cap, "Apps Script not found (HTTP 404) - check Connect");
    else
        snprintf(out, cap, "Apps Script error (HTTP %d) - try again", code);
}
