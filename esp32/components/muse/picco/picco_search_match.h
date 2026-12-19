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

/* Relevance for ranking matches: 3 = name starts with the query,
 * 2 = every token starts a word in the name, 1 = tokens in the
 * name, 0 = path-only (or no match). Index order alone put the
 * exact title Harry typed below chapter 200 of the same series in
 * the keyboard top-4 and past the 384-row results cap. */
static inline bool picco_search_word_start(const char *hay,
                                           const char *tok, size_t tlen)
{
    if (!hay || !tok || tlen == 0) return false;
    for (const char *h = hay; *h; h++) {
        if (h != hay && !picco_search_is_sep(h[-1]) && h[-1] != '/')
            continue;
        size_t i = 0;
        while (i < tlen && h[i] &&
               picco_search_fold(h[i]) == picco_search_fold(tok[i]))
            i++;
        if (i == tlen) return true;
    }
    return false;
}

static inline int picco_search_score(const char *name, const char *path,
                                     const char *query)
{
    if (!picco_search_match(name, path, query)) return -1;
    if (!name) return 0;
    /* Whole-query name prefix (separators folded, query trimmed). */
    const char *q = query;
    while (*q == ' ' || *q == '\t') q++;
    size_t i = 0;
    while (q[i] && name[i] &&
           picco_search_fold(name[i]) == picco_search_fold(q[i]))
        i++;
    if (q[i] == '\0' || ((q[i] == ' ' || q[i] == '\t') && i > 0)) {
        /* Trailing query spaces don't demote an exact prefix. */
        size_t j = i;
        while (q[j] == ' ' || q[j] == '\t') j++;
        if (q[j] == '\0') return 3;
    }
    bool all_word = true, all_name = true;
    const char *p = query;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        size_t tlen = (size_t)(p - start);
        if (!picco_search_word_start(name, start, tlen)) all_word = false;
        if (!picco_search_token_in(name, start, tlen)) all_name = false;
    }
    return all_word ? 2 : all_name ? 1 : 0;
}
