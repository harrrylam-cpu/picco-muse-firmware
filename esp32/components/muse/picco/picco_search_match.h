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
    /* Punctuation in filenames/titles is a word break too:
     * "vol.01", "Re:Zero" and "manga/one" must match the spaced
     * forms Harry types (and vice versa). */
    return c == ' ' || c == '_' || c == '-' || c == '\t' ||
           c == '.' || c == ':' || c == ';' || c == ',' ||
           c == '(' || c == ')' || c == '[' || c == ']' ||
           c == '/' || c == '\\' || c == '\'' || c == '&' ||
           c == '!' || c == '?' || c == '"' || c == '+' ||
           c == '{' || c == '}' || c == '<' || c == '>' || c == '=';
}

/* Leading/trailing separators are not part of the word:
 * "-piece-" and "_dune" still find Piece / Dune. */
static inline void picco_search_token_trim(const char **tok, size_t *tlen)
{
    while (*tlen > 0 && picco_search_is_sep((*tok)[0])) {
        (*tok)++;
        (*tlen)--;
    }
    while (*tlen > 0 && picco_search_is_sep((*tok)[*tlen - 1]))
        (*tlen)--;
}

static inline char picco_search_fold(char c)
{
    if (picco_search_is_sep(c)) return ' ';
    if (c >= 'A' && c <= 'Z') return (char)(c - 'A' + 'a');
    return c;
}

/* Match tok at hay[0..], separator/case-insensitively, collapsing
 * separator RUNS on both sides ("piece-vol" finds "Piece - Vol").
 * With exact_numeric, digit runs compare by value ("01" == "1",
 * "1" != "10") so zero-padded volumes rank as exact; without it a
 * digit token is a plain substring (live typing still finds Vol.10
 * for "vol 1", it just scores lower). Returns hay bytes consumed,
 * or -1. */
static inline long picco_search_match_at(const char *hay, const char *tok,
                                         size_t tlen, bool exact_numeric)
{
    size_t hi = 0, ti = 0;
    while (ti < tlen) {
        /* Apostrophe between letters is skippable on either side:
         * "dont" finds Don't, "don't" finds Dont. (It stays a
         * separator at word edges, e.g. JoJo's -> jojo s.) */
        if (tok[ti] == '\'' && ti > 0 && ti + 1 < tlen &&
            ((tok[ti - 1] >= 'a' && tok[ti - 1] <= 'z') ||
             (tok[ti - 1] >= 'A' && tok[ti - 1] <= 'Z')) &&
            ((tok[ti + 1] >= 'a' && tok[ti + 1] <= 'z') ||
             (tok[ti + 1] >= 'A' && tok[ti + 1] <= 'Z'))) {
            ti++;
            continue;
        }
        if (hay[hi] == '\'' && hi > 0 &&
            ((hay[hi - 1] >= 'a' && hay[hi - 1] <= 'z') ||
             (hay[hi - 1] >= 'A' && hay[hi - 1] <= 'Z')) &&
            ((hay[hi + 1] >= 'a' && hay[hi + 1] <= 'z') ||
             (hay[hi + 1] >= 'A' && hay[hi + 1] <= 'Z'))) {
            hi++;
            continue;
        }
        if (picco_search_is_sep(tok[ti])) {
            if (!picco_search_is_sep(hay[hi])) return -1;
            while (ti < tlen && picco_search_is_sep(tok[ti])) ti++;
            while (picco_search_is_sep(hay[hi])) hi++;
            continue;
        }
        if (!hay[hi] || picco_search_is_sep(hay[hi])) return -1;
        if (exact_numeric && tok[ti] >= '0' && tok[ti] <= '9' &&
            hay[hi] >= '0' && hay[hi] <= '9') {
            size_t ts = ti, hs = hi;
            while (ti < tlen && tok[ti] >= '0' && tok[ti] <= '9') ti++;
            while (hay[hi] >= '0' && hay[hi] <= '9') hi++;
            while (ts + 1 < ti && tok[ts] == '0') ts++;
            while (hs + 1 < hi && hay[hs] == '0') hs++;
            if (ti - ts != hi - hs) return -1;
            for (size_t k = 0; k < ti - ts; k++)
                if (tok[ts + k] != hay[hs + k]) return -1;
            continue;
        }
        if (picco_search_fold(hay[hi]) != picco_search_fold(tok[ti]))
            return -1;
        hi++;
        ti++;
    }
    return (long)hi;
}

/* Is token[0..tlen) a substring of hay, separator/case-insensitively? */
static inline bool picco_search_token_in(const char *hay, const char *tok, size_t tlen)
{
    if (!hay || !tok) return false;
    picco_search_token_trim(&tok, &tlen);
    if (tlen == 0) return false;
    for (const char *h = hay; *h; h++)
        if (picco_search_match_at(h, tok, tlen, false) >= 0 ||
            picco_search_match_at(h, tok, tlen, true) >= 0)
            return true;   /* "01" also finds "1" */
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
        const char *tok = start;
        size_t tlen = (size_t)(p - start);
        picco_search_token_trim(&tok, &tlen);
        if (tlen == 0) continue;   /* "---" alone is not a search */
        any = true;
        if (!picco_search_token_in(name, tok, tlen) &&
            !picco_search_token_in(path, tok, tlen))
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
    if (!hay || !tok) return false;
    picco_search_token_trim(&tok, &tlen);
    if (tlen == 0) return false;
    for (const char *h = hay; *h; h++) {
        if (h != hay && !picco_search_is_sep(h[-1]))
            continue;
        if (picco_search_match_at(h, tok, tlen, true) >= 0) return true;
    }
    return false;
}

static inline int picco_search_score(const char *name, const char *path,
                                     const char *query)
{
    if (!query) return -1;
    /* One pass over the tokens (this runs per index row per
     * keystroke): match, word-start and in-name flags together,
     * instead of rescanning name+path three times. */
    bool any = false, all_word = true, all_name = true;
    const char *p = query;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        const char *tok = start;
        size_t tlen = (size_t)(p - start);
        picco_search_token_trim(&tok, &tlen);
        if (tlen == 0) continue;
        any = true;
        bool in_name = picco_search_token_in(name, tok, tlen);
        if (!in_name && !picco_search_token_in(path, tok, tlen))
            return -1;
        if (!in_name) all_name = false;
        if (!picco_search_word_start(name, tok, tlen)) all_word = false;
    }
    if (!any) return -1;
    if (!name) return 0;
    /* Whole-query name prefix (separator runs collapsed, edges
     * trimmed, digit runs exact: "vol 1" is Vol.01, not Vol.10). */
    const char *q = query;
    while (*q && picco_search_is_sep(*q)) q++;
    size_t qlen = 0;
    while (q[qlen]) qlen++;
    while (qlen > 0 && picco_search_is_sep(q[qlen - 1])) qlen--;
    const char *nm = name;
    while (*nm && picco_search_is_sep(*nm)) nm++;   /* "[Dune]" */
    if (qlen > 0 && picco_search_match_at(nm, q, qlen, true) >= 0)
        return 3;
    return all_word ? 2 : all_name ? 1 : 0;
}

/* A local add (MangaDex/Catalog download) is not in the sync-built
 * index, so index-only search missed the new chapter until the next
 * sync. While the index stamp is the one from add time (or was
 * unknown then, stamp 0), search card-scans instead; once the stamp
 * moves a sync has rebuilt the index and it is authoritative again.
 * No index at all already card-scans, so this stays false there. */
static inline bool picco_search_use_card_scan(bool local_dirty,
                                              long long dirty_stamp,
                                              bool index_ok,
                                              long long index_stamp)
{
    if (!local_dirty || !index_ok) return false;
    return dirty_stamp == 0 || dirty_stamp == index_stamp;
}
