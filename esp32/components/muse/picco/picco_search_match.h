/* Library search matching: every space-separated query token must
 * appear in the name or path (AND, so "one piece" finds
 * "One_Piece/Vol.01"), case-insensitive for ASCII, and space / '_'
 * / '-' are interchangeable separators (filenames use underscores,
 * people type spaces). Non-ASCII bytes compare exactly. */
#pragma once

#include <stdbool.h>
#include <stddef.h>

static inline bool picco_search_is_sep(char c)
{
    return c == ' ' || c == '_' || c == '-' || c == '\t';
}

static inline char picco_search_fold(char c)
{
    if (picco_search_is_sep(c)) return ' ';
    if (c >= 'A' && c <= 'Z') return (char)(c - 'A' + 'a');
    return c;
}

/* Is token[0..tlen) a substring of hay, separator/case-insensitively? */
static inline bool picco_search_token_in(const char *hay, const char *tok, size_t tlen)
{
    if (!hay || !tok || tlen == 0) return false;
    for (const char *h = hay; *h; h++) {
        size_t i = 0;
        while (i < tlen && h[i] &&
               picco_search_fold(h[i]) == picco_search_fold(tok[i]))
            i++;
        if (i == tlen) return true;
    }
    return false;
}

static inline bool picco_search_match(const char *name, const char *path,
                                      const char *query)
{
    if (!query) return false;
    bool any = false;
    const char *p = query;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        any = true;
        if (!picco_search_token_in(name, start, (size_t)(p - start)) &&
            !picco_search_token_in(path, start, (size_t)(p - start)))
            return false;
    }
    return any;
}
