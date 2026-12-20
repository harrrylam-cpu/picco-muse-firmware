/* BOOX Picco — favorites.txt pin paths: pure validation/matching.
 * Pins are written by the chapter-end card (absolute book/manga
 * paths) but the file is USB-editable, so every reader validates
 * before stat/open/sync-priority use. Header-only for host tests. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>

/* Clean one pin line in place: strip a UTF-8 BOM (Windows editors)
 * and surrounding blanks/CR/LF. Returns the cleaned start (may be
 * past buf); the rest of the buffer is shifted down so callers can
 * keep using buf. */
static inline char *picco_fav_line_clean(char *buf)
{
    if (!buf) return buf;
    char *p = buf;
    for (;;) {   /* BOM may sit after leading blanks too */
        while (*p == ' ' || *p == '\t') p++;
        if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB &&
            (unsigned char)p[2] == 0xBF)
            p += 3;
        else
            break;
    }
    if (p != buf) memmove(buf, p, strlen(p) + 1);
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == ' ' || buf[n - 1] == '\t' ||
                 buf[n - 1] == '\r' || buf[n - 1] == '\n'))
        buf[--n] = '\0';
    return buf;
}

/* A usable pin: an absolute path inside books/ or manga/ (the only
 * libraries the end card pins), no dot components (a ".." or
 * ".picco_state" pin must never stat/open state files), no
 * controls, fits the 192-byte item path whole. A trailing slash is
 * allowed (folder pins from hand edits). */
static inline bool picco_fav_path_valid(const char *path)
{
    if (!path) return false;
    size_t n = strlen(path);
    if (n < 15 || n >= 192) return false;
    /* FAT is case-insensitive: "/SDCARD/Books/..." opens fine. */
    bool books = strncasecmp(path, "/sdcard/books/", 14) == 0;
    bool manga = strncasecmp(path, "/sdcard/manga/", 14) == 0;
    if (!books && !manga) return false;
    if (!path[14]) return false;
    {   /* shelf itself ("/sdcard/books//") is not a pin */
        size_t i = 14;
        while (path[i] == '/') i++;
        if (!path[i]) return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)path[i];
        if (c < 0x20 || c == 0x7F) return false;
        /* Dot component: "/." at a component start (covers ".",
         * "..", ".picco_state", hidden files). */
        if (c == '/' && path[i + 1] == '.') return false;
        /* Empty component ("books//", "manga//One"): the bare-root
         * rejection above is bypassed by "//", and sync rel-match
         * would strip it to the whole shelf; a mid-path "//" pin
         * never matches the canonical path. One trailing slash
         * (folder pin) stays allowed. */
        if (c == '/' && path[i + 1] == '/') {
            /* A trailing slash RUN is spelling (matcher strips it);
             * a mid-path "//" is an empty component. */
            size_t j = i;
            while (j < n && path[j] == '/') j++;
            if (j < n) return false;
        }
    }
    return true;
}

/* Same pin? Trailing slashes are spelling, not identity: a hand
 * pin "/sdcard/manga/One Piece/Ch 1/" must match the doc path
 * without the slash (and vice versa), or the end card showed
 * "Add" for an already-pinned chapter and unpin missed it. */
static inline bool picco_fav_line_matches(const char *line,
                                          const char *path)
{
    if (!line || !path || !line[0] || !path[0]) return false;
    size_t a = strlen(line), b = strlen(path);
    while (a > 1 && line[a - 1] == '/') a--;
    while (b > 1 && path[b - 1] == '/') b--;
    return a == b && strncasecmp(line, path, a) == 0;   /* FAT case */
}

/* Sync priority match: rel pin (no /sdcard prefix, optional
 * trailing slash) covers exactly itself and paths under it — a
 * "manga/One" pin must not favorite "manga/One Piece/..." or
 * "manga/OneX/..." by raw prefix. */
static inline bool picco_fav_rel_match(const char *pin_rel,
                                       const char *path_rel)
{
    if (!pin_rel || !path_rel || !pin_rel[0] || !path_rel[0])
        return false;
    size_t n = strlen(pin_rel);
    while (n && pin_rel[n - 1] == '/') n--;
    if (!n) return false;
    if (strncasecmp(path_rel, pin_rel, n) != 0) return false;
    return path_rel[n] == '\0' || path_rel[n] == '/';
}
