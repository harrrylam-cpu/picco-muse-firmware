/* On-screen keyboard input hygiene: trimming, blank checks and the
 * subreddit name rule. Pure string logic, host-tested. The keyboard
 * buffer is shared by every target (Ask, searches, feed link,
 * subreddit), and each downstream consumer used to see the raw
 * buffer: a spaces-only "question" was sent, a subreddit typed with
 * a leading space was rejected, and empty OK silently left the page
 * for most targets. Trim once at submit, validate here. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static inline bool picco_kb_is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* True when nothing but whitespace (or NULL/empty) was typed. */
static inline bool picco_kb_blank(const char *s)
{
    if (!s) return true;
    while (*s) {
        if (!picco_kb_is_space(*s)) return false;
        s++;
    }
    return true;
}

/* Trim leading/trailing whitespace in place (ASCII only, so UTF-8
 * sequences are never split). Returns the new length. */
static inline size_t picco_kb_trim(char *s)
{
    if (!s) return 0;
    size_t n = strlen(s);
    while (n > 0 && picco_kb_is_space(s[n - 1])) s[--n] = '\0';
    size_t lead = 0;
    while (s[lead] && picco_kb_is_space(s[lead])) lead++;
    if (lead) {
        memmove(s, s + lead, n - lead + 1);
        n -= lead;
    }
    return n;
}

/* Any whitespace left inside (after trimming): a feed link or a
 * subreddit name with a space in it is a typo, not a query. */
static inline bool picco_kb_has_space(const char *s)
{
    if (!s) return false;
    for (; *s; s++)
        if (picco_kb_is_space(*s)) return true;
    return false;
}

/* The one draft slot is shared by every keyboard target. Leaving a
 * different target's keyboard blank must not erase the stored draft
 * (open Search, Back, and the Ask draft was gone), and a successful
 * submit on one target must not clear another target's draft either.
 * Blank on the draft's own target does clear it: the user deleted
 * the text on purpose. Targets are the caller's enum, as ints. */
typedef enum {
    PICCO_KB_DRAFT_KEEP = 0,   /* leave the stored draft alone */
    PICCO_KB_DRAFT_SAVE,       /* store the current text */
    PICCO_KB_DRAFT_CLEAR,      /* drop the stored draft */
} picco_kb_draft_action_t;

static inline picco_kb_draft_action_t picco_kb_draft_on_leave(
    bool blank, int draft_target, int target)
{
    if (!blank) return PICCO_KB_DRAFT_SAVE;
    return draft_target == target ? PICCO_KB_DRAFT_CLEAR
                                  : PICCO_KB_DRAFT_KEEP;
}

static inline bool picco_kb_draft_clearable(int draft_target, int target)
{
    return draft_target == target;
}

/* Parse a typed subreddit: optional "r/" or "/r/" prefix and one
 * trailing slash are forgiven, then [A-Za-z0-9_]{2,21} exactly
 * (Reddit's own rule). On success the bare name lands in out. */
static inline bool picco_kb_subreddit(const char *in, char *out, size_t cap)
{
    if (!in || !out || cap < 3) return false;
    while (*in && picco_kb_is_space(*in)) in++;
    size_t n = strlen(in);
    while (n > 0 && picco_kb_is_space(in[n - 1])) n--;
    if (n >= 3 && in[0] == '/' && (in[1] == 'r' || in[1] == 'R') &&
        in[2] == '/') {
        in += 3;
        n -= 3;
    } else if (n >= 2 && (in[0] == 'r' || in[0] == 'R') && in[1] == '/') {
        in += 2;
        n -= 2;
    }
    if (n > 0 && in[n - 1] == '/') n--;
    if (n < 2 || n > 21 || n + 1 > cap) return false;
    for (size_t i = 0; i < n; i++) {
        char c = in[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_';
        if (!ok) return false;
    }
    memcpy(out, in, n);
    out[n] = '\0';
    return true;
}
