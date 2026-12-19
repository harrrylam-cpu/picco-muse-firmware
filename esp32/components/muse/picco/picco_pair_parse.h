/*
 * BOOX Picco — pairing reply validation (host-tested).
 *
 * The sign-in code goes into a poll URL unencoded and the page URL goes
 * into a QR code verbatim, so both must be whole and plain: a truncated
 * QR URL scans fine and lands nowhere, and a code carrying '&' would
 * smuggle query parameters into the poll.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* Code.gs mints 6 chars from an unambiguous alphabet; accept 4-7 plain
 * alphanumerics (the status struct holds 8 with the NUL). */
static inline bool picco_pair_code_ok(const char *code)
{
    if (!code) return false;
    size_t n = strlen(code);
    if (n < 4 || n > 7) return false;
    for (size_t i = 0; i < n; ++i) {
        char c = code[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9');
        if (!ok) return false;
    }
    return true;
}

/* The QR target: https with a host, nothing that breaks a URL. */
static inline bool picco_pair_url_ok(const char *url)
{
    if (!url || strncmp(url, "https://", 8) != 0) return false;
    const char *host = url + 8;
    if (!*host || *host == '/' || *host == '?' || *host == '#') return false;
    for (const char *p = url; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c <= ' ' || c == '"' || c == '<' || c == '>' || c == '\\' ||
            c == 0x7f)
            return false;
    }
    return true;
}

/* Device key: Code.gs hands over 64 hex chars. Accept a sane key shape
 * only — whitespace/controls would corrupt every later request. */
static inline bool picco_pair_token_ok(const char *tok)
{
    if (!tok) return false;
    size_t n = strlen(tok);
    if (n < 8 || n > 127) return false;
    for (size_t i = 0; i < n; ++i) {
        char c = tok[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        if (!ok) return false;
    }
    return true;
}

/* A stored Apps Script URL may already carry a query. */
static inline char picco_pair_sep(const char *gas)
{
    return gas && strchr(gas, '?') ? '&' : '?';
}
