/* Dash News span/date helpers: the one out-of-line copy each
 * (reduction step 2b; header inlines were compiled into both
 * picco_briefing and picco_ui, blank_len into muse_text too).
 * Bodies unchanged; the small helpers they call stay inline in
 * the header. Host test includes this file. */
#include "picco_newsresume.h"

size_t picco_news__blank_len(const char *p, size_t i,
                                           size_t len, bool *space_like)
{
    if (space_like) *space_like = false;
    if (!p || i >= len) return 0;
    unsigned char c = (unsigned char)p[i];
    if (c == ' ' || c == '\t' || c == '\v' || c == '\f') {
        if (space_like) *space_like = true;
        return 1;
    }
    if (c == 0x7F) return 1;                 /* DEL */
    if (c < 0xC2) return 0;                  /* ASCII / invalid */
    size_t want = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
    if (i + want > len) return 0;
    uint32_t cp = c & (want == 4 ? 0x07 : want == 3 ? 0x0F : 0x1F);
    for (size_t k = 1; k < want; k++) {
        unsigned char t = (unsigned char)p[i + k];
        if ((t & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (t & 0x3F);
    }
    bool space = cp == 0x85 || cp == 0xA0 || cp == 0x1680 ||
                 (cp >= 0x2000 && cp <= 0x200A) ||
                 cp == 0x2028 || cp == 0x2029 || cp == 0x202F ||
                 cp == 0x205F || cp == 0x3000;
    bool drop = (cp >= 0x80 && cp <= 0x9F) || cp == 0xAD ||
                cp == 0x061C || cp == 0x180E ||
                (cp >= 0x200B && cp <= 0x200F) ||
                (cp >= 0x202A && cp <= 0x202E) ||
                (cp >= 0x2060 && cp <= 0x2064) ||
                (cp >= 0x2066 && cp <= 0x206F) ||
                (cp >= 0xFFF9 && cp <= 0xFFFB) || cp == 0xFEFF;
    if (!space && !drop) return 0;
    if (space_like) *space_like = space;
    return want;
}

bool picco_news_date_value(const char *line, size_t len,
                                         char *out, size_t cap)
{
    if (!line || !out || cap < 8) return false;
    out[0] = '\0';
    size_t a = 0, b = len;
    a = picco_news_skip_sp(line, a, b);
    b = picco_news__trim_blank_end(line, a, b);
    if (b - a >= 2 && line[a] == '*' && line[a + 1] == '*') a += 2;
    static const char word[4] = {'D', 'A', 'T', 'E'};
    if (b - a < 6) return false;
    for (int i = 0; i < 4; i++) {
        char c = line[a + i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c != word[i]) return false;
    }
    a += 4;
    if (b - a >= 2 && line[a] == '*' && line[a + 1] == '*') a += 2;
    if (a >= b || line[a] != ':') return false;
    a++;
    if (b - a >= 2 && line[a] == '*' && line[a + 1] == '*') a += 2;
    a = picco_news_skip_sp(line, a, b);
    if (b - a >= 2 && line[b - 2] == '*' && line[b - 1] == '*') b -= 2;
    b = picco_news__trim_blank_end(line, a, b);
    size_t n = b - a;
    if (n < 4) return false;
    /* A long value (weekday + year + source) is still a date
     * line: recognition must not depend on the caller's buffer,
     * or stamp_dates inserts a second wrong date above it and
     * the original renders as body text. Validate the whole
     * value, copy truncated to cap-1 at a UTF-8 boundary (the
     * render ellipsizes). */
    bool digit = false;
    for (size_t i = 0; i < n;) {
        size_t bl = picco_news__blank_len(line, a + i, b, NULL);
        if (bl) { i += bl; continue; }
        unsigned char c = (unsigned char)line[a + i];
        if (c >= '0' && c <= '9') digit = true;
        if (c < ' ' || c == '|') return false;
        i++;
    }
    if (!digit) return false;
    /* A digit alone is not enough: the value must be an
     * anchored date shape, or a headline that merely starts
     * "Date:" is eaten as the date line (see date_shape). */
    if (!picco_news_date_shape(line, a, b)) return false;
    size_t m = n < cap - 1 ? n : cap - 1;
    while (m > 0 && m < n &&
           ((unsigned char)line[a + m] & 0xC0) == 0x80)
        m--;   /* cut before a split UTF-8 sequence */
    size_t w = 0;
    for (size_t i = 0; i < m;) {
        bool space = false;
        size_t bl = picco_news__blank_len(line, a + i, a + m, &space);
        if (bl) {
            if (space) out[w++] = ' ';  /* Unicode blank: gap/tofu */
            i += bl;
        } else {
            out[w++] = line[a + i++];
        }
    }
    while (w && out[w - 1] == ' ') w--;
    out[w] = '\0';
    return true;
}

bool picco_news__next_span(const char **cursor,
                                         picco_news_span_t *span)
{
    const char *p = *cursor;
    if (!p) return false;
    for (;;) {
        size_t plen = strlen(p);
        for (;;) {
            if (*p == '\n' || *p == '\r') { p++; plen--; continue; }
            size_t bl = picco_news__blank_len(p, 0, plen, NULL);
            if (!bl) break;
            p += bl;
            plen -= bl;
        }
        if (!*p) { *cursor = p; return false; }
        const char *start = p;
        const char *head = p;
        size_t head_len = 0;
        bool has_bullet = false;
        bool head_set = false;
        const char *end = p;
        bool stop_all = false;
        while (*p) {
            const char *nl = p;
            while (*nl && *nl != '\n') nl++;
            size_t len = (size_t)(nl - p);
            while (len && p[len - 1] == '\r') len--;
            if (picco_news_blank_line(p, len)) {
                /* Loose list: a blank before a bullet/Date:/
                 * SUGGESTIONS continuation stays in the article. */
                const char *q = *nl ? nl + 1 : nl;
                for (;;) {
                    const char *qn = q;
                    while (*qn && *qn != '\n') qn++;
                    size_t qlen = (size_t)(qn - q);
                    while (qlen && q[qlen - 1] == '\r') qlen--;
                    if (*q && picco_news_blank_line(q, qlen)) {
                        q = *qn ? qn + 1 : qn;
                        continue;
                    }
                    break;
                }
                if (*q && picco_news_loose_continues(start, q)) {
                    p = q;
                    continue;
                }
                p = *nl ? nl + 1 : nl; break;
            }
            if (picco_news__divider_line(p, len)) {
                p = *nl ? nl + 1 : nl;
                if (has_bullet) break;  /* article separator */
                /* Leading divider, or a setext underline under
                 * the headline ("Headline\n---\n- bullet"):
                 * not a headline, and it must not split the
                 * headline from its bullets. */
                if (!head_set) start = p;
                continue;
            }
            if (picco_news__marker_line(p, len, "OPTIONS", 7, false)) {
                stop_all = true;
                break;
            }
            if (!head_set) {
                /* A leading Date: line is not the headline: using
                 * it as identity hashed every same-date article
                 * alike, so merge dedupe kept only the first. */
                char dv[32];
                if (!picco_news_date_value(p, len, dv, sizeof(dv))) {
                    head = p; head_len = len; head_set = true;
                }
            }
            if (picco_news_bullet_line(p, len))
                has_bullet = true;
            end = p + len;
            p = *nl ? nl + 1 : nl;
            if (picco_news__marker_line(end - len, len, "SUGGESTIONS", 11, true))
                break;   /* article ends here, blank line or not */
        }
        *cursor = stop_all ? p + strlen(p) : p;
        if (stop_all && end == start) return false;
        if (!has_bullet) {
            if (stop_all) return false;
            continue;    /* intro / title-only block: not an article */
        }
        span->start = start;
        span->len = (size_t)(end - start);
        span->head_hash = picco_news__head_hash(head, head_len);
        return true;
    }
}
