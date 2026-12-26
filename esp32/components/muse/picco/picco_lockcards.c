/* Lock / sleep screen cards: pure logic (see picco_lockcards.h). */
#include "picco_lockcards.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

bool picco_lock_rebuild_due(int64_t built_us, int64_t now_us,
                            int minute, int shown_minute)
{
    if (minute >= 0 && minute != shown_minute) return true;
    if (built_us <= 0) return true;
    return now_us - built_us >= 60000000LL;
}

int64_t picco_lock_idle_deadline_us(int64_t now_us)
{
    return now_us + 60000000LL;
}

bool picco_lock_idle_due(int64_t deadline_us, int64_t now_us, bool blocked)
{
    return deadline_us > 0 && !blocked && now_us >= deadline_us;
}

bool picco_lock_power_sleep_due(int64_t arm_us, int64_t now_us)
{
    return arm_us > 0 && now_us > arm_us && now_us - arm_us > 900000LL;
}

bool picco_lock_card_fresh(int64_t epoch, int64_t now, int64_t max_age_s)
{
    if (max_age_s <= 0) return true;
    if (now <= 1700000000LL || epoch <= 1700000000LL) return false;
    if (epoch > now + 300) return false;
    return now - epoch <= max_age_s;
}

int picco_lock_slot_index(int64_t unix_time, int64_t slot_s, int count)
{
    if (count <= 0 || slot_s <= 0 || unix_time <= 0) return 0;
    return (int)((unix_time / slot_s) % count);
}

uint32_t picco_lock_local_day(int64_t unix_time, int hour, int min, int sec)
{
    if (unix_time <= 0) return 0;
    if (hour < 0) hour = 0;
    if (hour > 23) hour = 23;
    if (min < 0) min = 0;
    if (min > 59) min = 59;
    if (sec < 0) sec = 0;
    if (sec > 59) sec = 59;
    int64_t midnight = unix_time - (hour * 3600LL + min * 60LL + sec);
    return midnight > 0 ? (uint32_t)(midnight / 86400) : 0;
}

void picco_lock_utf8_trim(char *s)
{
    if (!s) return;
    size_t i = 0;
    while (s[i]) {
        unsigned char lead = (unsigned char)s[i];
        if (lead < 0x80) { i++; continue; }
        size_t need = lead >= 0xF0 && lead <= 0xF4 ? 4 :
                      lead >= 0xE0 && lead <= 0xEF ? 3 :
                      lead >= 0xC2 && lead <= 0xDF ? 2 : 0;
        if (!need) break;                 /* stray continuation */
        bool ok = true;
        for (size_t k = 1; k < need; k++)
            if (((unsigned char)s[i + k] & 0xC0) != 0x80) { ok = false; break; }
        /* Lead-specific second-byte ranges: overlong forms,
         * surrogates and > U+10FFFF are not text, however complete
         * they look - they draw tofu on the card. */
        if (ok && need >= 3) {
            unsigned char b2 = (unsigned char)s[i + 1];
            if ((lead == 0xE0 && b2 < 0xA0) || (lead == 0xED && b2 > 0x9F) ||
                (lead == 0xF0 && b2 < 0x90) || (lead == 0xF4 && b2 > 0x8F))
                ok = false;
        }
        if (!ok) break;                   /* split at the cut */
        i += need;
    }
    s[i] = '\0';
}

static void utf8_sanitize(char *s);   /* defined with clean_line */
static void invisible_sanitize(char *s);

bool picco_lock_clean_note(const char *src, char *out, size_t cap)
{
    if (!src || !out || cap < 8) return false;
    size_t n = 0;
    bool last_space = true;               /* trims leading blanks */
    for (const unsigned char *p = (const unsigned char *)src; *p && n < cap - 1; p++) {
        unsigned char ch = *p;
        if (ch < 0x20 || ch == 0x7f) ch = ' ';
        if (ch == ' ' && last_space) continue;
        out[n++] = (char)ch;
        last_space = ch == ' ';
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = '\0';
    /* Invalid UTF-8 blanks byte-wise (a split sequence at the cap
     * cut included) instead of truncating the note there; then
     * re-collapse the spaces that blanking may have doubled. */
    utf8_sanitize(out);
    invisible_sanitize(out);
    n = 0;
    last_space = true;
    for (size_t i = 0; out[i]; i++) {
        if (out[i] == ' ' && last_space) continue;
        out[n++] = out[i];
        last_space = out[i] == ' ';
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = '\0';
    return n > 0;
}

int picco_lock_next(int cur, int count, int dir)
{
    if (count <= 0) return 0;
    if (cur < 0) cur = 0;
    if (cur >= count) cur = count - 1;
    int step = dir < 0 ? -1 : 1;
    int next = (cur + step) % count;
    return next < 0 ? next + count : next;
}

/* Short, public-domain quotes that fit a card in large type. */
static const struct { const char *text; const char *author; } QUOTES[] = {
    {"A reader lives a thousand lives before he dies.", "George R.R. Martin"},
    {"Until I feared I would lose it, I never loved to read.", "Harper Lee"},
    {"Reading is essential for those who seek to rise above the ordinary.", "Jim Rohn"},
    {"A book is a dream that you hold in your hand.", "Neil Gaiman"},
    {"Today a reader, tomorrow a leader.", "Margaret Fuller"},
    {"Books are a uniquely portable magic.", "Stephen King"},
    {"I have always imagined that Paradise will be a kind of library.", "Jorge Luis Borges"},
    {"Reading brings us unknown friends.", "Honore de Balzac"},
    {"A room without books is like a body without a soul.", "Cicero"},
    {"The more that you read, the more things you will know.", "Dr. Seuss"},
    {"Once you learn to read, you will be forever free.", "Frederick Douglass"},
    {"Books break the shackles of time.", "Carl Sagan"},
    {"Reading is to the mind what exercise is to the body.", "Joseph Addison"},
    {"A house without books is like a room without windows.", "Horace Mann"},
    {"We read to know we are not alone.", "William Nicholson"},
    {"Stories are a communal currency of humanity.", "Tahir Shah"},
    {"Reading one book is like eating one potato chip.", "Diane Duane"},
    {"The world belongs to those who read.", "Rick Holland"},
    {"Books are mirrors: you only see in them what you already have inside you.", "Carlos Ruiz Zafon"},
    {"Reading is escape, and the opposite of escape.", "Nora Ephron"},
    {"A classic is a book that has never finished saying what it has to say.", "Italo Calvino"},
    {"Think before you speak. Read before you think.", "Fran Lebowitz"},
    {"Reading is an adventure that never ends.", "Lailah Gifty Akita"},
    {"Books let you travel without moving your feet.", "Jhumpa Lahiri"},
};

static const char *const FORTUNES[] = {
    "Dash says: one more chapter is a whole win.",
    "Dash fortune: a great page is closer than you think.",
    "Dash says: your next favorite story is already on the card.",
    "Dash fortune: today reads better than yesterday.",
    "Dash says: small reading, every day, big library.",
    "Dash fortune: the plot twist is kind to you today.",
    "Dash says: hydrate, then one more page.",
    "Dash fortune: a quiet corner and a loud story await.",
    "Dash says: you are exactly where the story needs you.",
    "Dash fortune: luck favors the reader who bookmarks.",
    "Dash says: today's chapter counts double. Probably.",
    "Dash fortune: a new series will find you soon.",
    "Dash says: the cliffhanger resolves in your favor.",
    "Dash fortune: your streak grows stronger today.",
    "Dash says: rereading a favorite is never wasted time.",
    "Dash fortune: the next page holds a small delight.",
    "Dash says: read a little, dream a lot.",
    "Dash fortune: a borrowed book returns with good news.",
    "Dash says: your place is saved. Dash checked twice.",
    "Dash fortune: today is a two-chapter kind of day.",
    "Dash says: the library believes in you.",
    "Dash fortune: an old favorite still has surprises.",
    "Dash says: slow pages, fast heart.",
    "Dash fortune: the ending you want is on its way.",
};

int picco_lock_quote_count(void) { return (int)(sizeof(QUOTES) / sizeof(QUOTES[0])); }
int picco_lock_fortune_count(void) { return (int)(sizeof(FORTUNES) / sizeof(FORTUNES[0])); }

const char *picco_lock_quote(uint32_t day)
{
    return QUOTES[day % (uint32_t)picco_lock_quote_count()].text;
}

const char *picco_lock_quote_author(uint32_t day)
{
    return QUOTES[day % (uint32_t)picco_lock_quote_count()].author;
}

const char *picco_lock_fortune(uint32_t day)
{
    /* Offset from the quote cycle so the pair does not repeat in lockstep. */
    return FORTUNES[(day * 7u + 3u) % (uint32_t)picco_lock_fortune_count()];
}

void picco_lock_moon(int64_t unix_time, int *illum_pct, const char **name)
{
    /* Known new moon: 2000-01-06 18:14 UTC = 947182440. Synodic
     * month 29.53058867 days = 2551443 seconds (rounded). */
    const int64_t known_new = 947182440LL;
    const int64_t synodic_s = 2551443LL;
    if (unix_time < 0) unix_time = 0;            /* unset clock */
    if (unix_time > 4102444800LL) unix_time = 4102444800LL; /* 2100 */
    int64_t age_s = (unix_time - known_new) % synodic_s;
    if (age_s < 0) age_s += synodic_s;
    /* Phase fraction in thousandths, then illumination via a cosine
     * table (no libm): illum = (1 - cos(2*pi*f)) / 2. */
    static const int16_t COS16[17] = {
        1000, 924, 707, 383, 0, -383, -707, -924,
        -1000, -924, -707, -383, 0, 383, 707, 924, 1000,
    };
    int f1000 = (int)(age_s * 1000 / synodic_s);       /* 0..999 */
    int idx = f1000 * 16 / 1000;                       /* 0..15 */
    int frac = f1000 * 16 - idx * 1000;                /* 0..999 */
    int cos1000 = COS16[idx] + (COS16[idx + 1] - COS16[idx]) * frac / 1000;
    if (illum_pct) {
        int v = (1000 - cos1000) * 100 / 2000;
        *illum_pct = v < 0 ? 0 : v > 100 ? 100 : v;
    }
    if (name) {
        static const char *const NAMES[8] = {
            "New moon", "Waxing crescent", "First quarter", "Waxing gibbous",
            "Full moon", "Waning gibbous", "Last quarter", "Waning crescent",
        };
        /* Center each name on its phase: shift by half a segment. */
        *name = NAMES[((f1000 + 62) / 125) % 8];
    }
}

/* Length of s[0..n) with a trailing *incomplete* UTF-8 sequence
 * removed. A complete multi-byte char ending exactly at the cut
 * is kept (the old trim dropped it too). */
static size_t utf8_fit_len(const char *s, size_t n)
{
    size_t i = n;
    while (i && ((unsigned char)s[i - 1] & 0xC0) == 0x80) i--;
    if (!i) return 0;
    unsigned char lead = (unsigned char)s[i - 1];
    if (lead < 0xC0) return n;                    /* ASCII tail */
    size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
    return n - (i - 1) < need ? i - 1 : n;
}

/* Replace each invalid UTF-8 byte with a space in place, keeping
 * the rest of the text (utf8_trim would truncate a headline at a
 * single OEM-codepage byte: "Caf\xe9 society..." -> "Caf"). */
static void utf8_sanitize(char *s)
{
    size_t i = 0;
    while (s[i]) {
        unsigned char lead = (unsigned char)s[i];
        if (lead < 0x80) { i++; continue; }
        size_t need = lead >= 0xF0 && lead <= 0xF4 ? 4 :
                      lead >= 0xE0 && lead <= 0xEF ? 3 :
                      lead >= 0xC2 && lead <= 0xDF ? 2 : 0;
        bool ok = need != 0;
        for (size_t k = 1; ok && k < need; k++)
            if (((unsigned char)s[i + k] & 0xC0) != 0x80) ok = false;
        if (ok && need >= 3) {
            unsigned char b2 = (unsigned char)s[i + 1];
            if ((lead == 0xE0 && b2 < 0xA0) || (lead == 0xED && b2 > 0x9F) ||
                (lead == 0xF0 && b2 < 0x90) || (lead == 0xF4 && b2 > 0x8F))
                ok = false;
        }
        if (ok) { i += need; continue; }
        s[i++] = ' ';
    }
}

/* Invisible blanks synced/generated text carries (web headlines
 * love NBSP, editors insert ZWSP/BOM): the card font has no glyph
 * for them, so they drew tofu, and a ZWSP-only note counted as
 * readable. Unicode blanks (NBSP, U+1680, U+2000-U+200A, narrow
 * NBSP, U+205F, U+3000), NEL and line/paragraph separators become
 * a space; ZWSP, BOM, word joiner, soft hyphen, bidi marks/
 * embeddings/isolates (U+200E/F, U+202A-E, U+2066-9), U+180E,
 * invisible operators (U+2061-2064), deprecated format controls
 * (U+206A-206F), the Arabic letter mark (U+061C), variation
 * selectors (U+FE00-FE0F), interlinear anchors (U+FFF9-FFFB)
 * and the other C1 controls drop. ZWNJ/ZWJ stay (script joining).
 * Run after utf8_sanitize, so sequences here are valid UTF-8. */
static void invisible_sanitize(char *s)
{
    size_t r = 0, w = 0;
    while (s[r]) {
        unsigned char a = (unsigned char)s[r];
        unsigned char b = (unsigned char)s[r + 1];
        if (a == 0xC2 && b >= 0x80 && b <= 0x9F) {   /* C1 controls */
            if (b == 0x85) s[w++] = ' ';             /* NEL */
            r += 2; continue;
        }
        if (a == 0xC2 && b == 0xA0) { s[w++] = ' '; r += 2; continue; }
        if (a == 0xC2 && b == 0xAD) { r += 2; continue; }
        if (a == 0xE1 && b == 0x9A &&
            (unsigned char)s[r + 2] == 0x80) {       /* U+1680 */
            s[w++] = ' '; r += 3; continue;
        }
        if (a == 0xE1 && b == 0xA0 &&
            (unsigned char)s[r + 2] == 0x8E) {       /* U+180E */
            r += 3; continue;
        }
        if (a == 0xE2 && b == 0x80) {
            unsigned char c = (unsigned char)s[r + 2];
            if (c >= 0x80 && c <= 0x8A) {            /* U+2000-200A */
                s[w++] = ' '; r += 3; continue;
            }
            if (c == 0x8B || c == 0x8E || c == 0x8F ||
                (c >= 0xAA && c <= 0xAE)) {          /* ZWSP/bidi */
                r += 3; continue;
            }
            if (c == 0xA8 || c == 0xA9 || c == 0xAF) {
                s[w++] = ' '; r += 3; continue;      /* LS/PS/NNBSP */
            }
        }
        if (a == 0xD8 && b == 0x9C) { r += 2; continue; }  /* U+061C */
        if (a == 0xE2 && b == 0x81) {
            unsigned char c = (unsigned char)s[r + 2];
            if (c == 0x9F) { s[w++] = ' '; r += 3; continue; }
            if (c == 0xA0 || (c >= 0xA1 && c <= 0xA4) ||
                (c >= 0xA6 && c <= 0xAF)) {
                /* WJ, invisible operators, isolates, deprecated
                 * format controls (U+2060-2064, U+2066-206F) */
                r += 3; continue;
            }
        }
        if (a == 0xE3 && b == 0x80 &&
            (unsigned char)s[r + 2] == 0x80) {       /* U+3000 */
            s[w++] = ' '; r += 3; continue;
        }
        if (a == 0xEF && b == 0xB8) {
            unsigned char c = (unsigned char)s[r + 2];
            if (c >= 0x80 && c <= 0x8F) {   /* U+FE00-FE0F selectors */
                r += 3; continue;
            }
        }
        if (a == 0xEF && b == 0xBB && (unsigned char)s[r + 2] == 0xBF) {
            r += 3; continue;               /* BOM U+FEFF */
        }
        if (a == 0xEF && b == 0xBF) {
            unsigned char c = (unsigned char)s[r + 2];
            if (c >= 0xB9 && c <= 0xBB) {   /* U+FFF9-FFFB anchors */
                r += 3; continue;
            }
        }
        s[w++] = s[r++];
    }
    s[w] = '\0';
}

/* Copy one line of src (up to cap-1), trimming spaces, markdown
 * heading marks and wrapping asterisks. Returns the line length. */
static size_t clean_line(const char *src, size_t len, char *out, size_t cap)
{
    while (len && (src[0] == ' ' || src[0] == '\t' || src[0] == '#')) { src++; len--; }
    while (len && (src[len - 1] == ' ' || src[len - 1] == '\t' ||
                   src[len - 1] == '\r' || src[len - 1] == '*'))
        len--;
    while (len && src[0] == '*') { src++; len--; }
    if (cap == 0) return 0;
    size_t n = len < cap - 1 ? len : cap - 1;
    /* Truncation is the copy not fitting, not the final length:
     * the sanitizer below also shortens (a control/invalid byte
     * at either end trims away), and that must not trigger the
     * mid-word cut and eat the headline's last word. */
    bool truncated = n < len;
    memcpy(out, src, n);
    out[n] = '\0';
    if (truncated) {   /* don't end on a split UTF-8 sequence */
        n = utf8_fit_len(out, n);
        out[n] = '\0';
    }
    /* Briefing text is synced/generated, not trusted clean: tabs,
     * control bytes and invalid UTF-8 drew tofu on the lock card
     * (the note card already sanitizes via clean_note). Controls
     * and invalid UTF-8 bytes become spaces. */
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)out[i] < 0x20 || out[i] == 0x7f) out[i] = ' ';
    utf8_sanitize(out);
    invisible_sanitize(out);
    /* Collapse the spaces blanking/NBSP may have doubled or led
     * with, so the headline never starts or gaps with blanks. */
    n = 0;
    bool last_space = true;
    for (size_t i = 0; out[i]; i++) {
        if (out[i] == ' ' && last_space) continue;
        out[n++] = out[i];
        last_space = out[i] == ' ';
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = '\0';
    /* A truncated headline should not end mid-word if it can help it. */
    if (truncated) {
        char *sp = strrchr(out, ' ');
        if (sp && sp > out + 20) *sp = '\0';
    }
    return strlen(out);
}

bool picco_lock_headline(const char *briefing, char *out, size_t cap)
{
    if (!briefing || !out || cap < 16) return false;
    out[0] = '\0';
    char fallback[192] = "";
    const char *p = briefing;
    /* The paragraph above the first bullet, wrapped lines joined:
     * the briefing wraps its intro at ~40 cols, so the single line
     * above the bullet is a sentence fragment ("na Naruto..."). */
    char para[192] = "";
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        bool continuation = len && (p[0] == ' ' || p[0] == '\t');
        char line[192];
        clean_line(p, len, line, sizeof(line));
        /* Only the marker itself ends the scan: a headline like
         * "OPTIONS trading surges..." is content, not the block. */
        if (strncasecmp(line, "OPTIONS", 7) == 0 &&
            (line[7] == '\0' || line[7] == ':' ||
             (line[7] == ' ' && line[8] >= '0' && line[8] <= '9')))
            break;
        /* The store briefing's own header is not a headline. */
        bool header = strncasecmp(line, "dash briefing", 13) == 0 &&
                      (line[13] == '\0' || line[13] == ' ' || line[13] == '-');
        bool bullet = line[0] == '-' && line[1] == ' ';
        if (bullet && para[0]) {
            clean_line(para, strlen(para), out, cap);
            return out[0] != '\0';
        }
        if (!line[0]) {
            /* Blank line ends the paragraph; remember the first
             * substantial one whole (wrapped lines joined) as the
             * no-bullets fallback, not its first wrapped fragment. */
            if (!fallback[0] && strlen(para) >= 24)
                clean_line(para, strlen(para), fallback, sizeof(fallback));
            para[0] = '\0';
        } else if (!bullet && !continuation && !header) {
            size_t used = strlen(para), add = strlen(line);
            if (used && used + 1 < sizeof(para)) {
                para[used++] = ' ';
                para[used] = '\0';
            }
            if (add > sizeof(para) - 1 - used) add = sizeof(para) - 1 - used;
            memcpy(para + used, line, add);
            para[used + add] = '\0';
            if (used + add == sizeof(para) - 1) {
                size_t n = utf8_fit_len(para, used + add);
                para[n] = '\0';
            }
        }
        /* Bullet continuations (indented) and bullets themselves
         * never become the paragraph: a briefing that starts with
         * bullets has no headline above them. */
        if (!nl) break;
        p = nl + 1;
    }
    if (!fallback[0] && strlen(para) >= 24)
        clean_line(para, strlen(para), fallback, sizeof(fallback));
    if (fallback[0]) {
        clean_line(fallback, strlen(fallback), out, cap);
        return out[0] != '\0';
    }
    return false;
}

bool picco_lock_news_name(const char *filename, char *out, size_t cap)
{
    if (!filename || !out || cap < 16) return false;
    out[0] = '\0';
    const char *base = strrchr(filename, '/');
    base = base ? base + 1 : filename;
    /* Strip a leading YYYY-MM-DD_ / YYYY-MM-DD- date prefix, but
     * only a real date: 2026-99-99_ is part of the name. */
    if (strlen(base) > 11 && base[4] == '-' && base[7] == '-' &&
        (base[10] == '_' || base[10] == '-' || base[10] == ' ')) {
        bool digits = true;
        for (int i = 0; i < 10; i++)
            if (i != 4 && i != 7 && (base[i] < '0' || base[i] > '9'))
                digits = false;
        int y = digits ? (base[0]-'0')*1000 + (base[1]-'0')*100 +
                         (base[2]-'0')*10 + (base[3]-'0') : 0;
        int mo = digits ? (base[5]-'0')*10 + (base[6]-'0') : 0;
        int d = digits ? (base[8]-'0')*10 + (base[9]-'0') : 0;
        static const int mdays[12] =
            {31,28,31,30,31,30,31,31,30,31,30,31};
        int dmax = (mo >= 1 && mo <= 12) ? mdays[mo - 1] : 0;
        if (mo == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0))
            dmax = 29;
        if (y >= 2000 && y <= 2100 && d >= 1 && d <= dmax)
            base += 11;
    }
    size_t len = strlen(base);
    const char *dot = strrchr(base, '.');
    if (dot && dot > base && strlen(dot) <= 5) len = (size_t)(dot - base);
    size_t n = 0;
    bool last_space = true; /* also trims leading separators */
    for (size_t i = 0; i < len && n < cap - 1; i++) {
        char c = base[i];
        if (c == '_' || c == '-' ||
            (unsigned char)c < 0x20 || c == 0x7f) c = ' ';
        if (c == ' ' && last_space) continue;
        out[n++] = c;
        last_space = c == ' ';
    }
    while (n && out[n - 1] == ' ') n--;
    if (n == cap - 1) {   /* truncated: no split UTF-8 at the cut */
        n = utf8_fit_len(out, n);
        while (n && out[n - 1] == ' ') n--;
    }
    out[n] = '\0';
    /* A non-UTF-8 filename byte (OEM-codepage copy over USB) is
     * tofu on the card; blank it and keep the rest of the name. */
    utf8_sanitize(out);
    invisible_sanitize(out);
    /* Blanking an invalid/invisible byte can leave leading or
     * doubled spaces; collapse like the other card text. */
    n = 0;
    last_space = true;
    for (size_t i = 0; out[i]; i++) {
        if (out[i] == ' ' && last_space) continue;
        out[n++] = out[i];
        last_space = out[i] == ' ';
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = '\0';
    return n >= 8;
}

/* ── Lock/sleep styles + 4-panel picker ─────────────────────────── */
static const char *const LOCK_STYLE_NAMES[PICCO_LOCK_STYLE_COUNT] = {
    "Book / manga cover", "Clock", "Keep the page",
    "Dash + cards", "Photo frame", "Smart sleep",
    "Weather", "Stocks", "Comic of the day",
    "Quote + fortune", "Photo slideshow", "Dash mood",
    "News front page", "My 4 panels", "Rotate daily",
};
const char *picco_lock_style_name(int style)
{
    if (style < 0 || style >= PICCO_LOCK_STYLE_COUNT) style = 0;
    return LOCK_STYLE_NAMES[style];
}
int picco_lock_style_cycle(int style, int dir)
{
    if (style < 0 || style >= PICCO_LOCK_STYLE_COUNT) style = 0;
    int n = PICCO_LOCK_STYLE_COUNT;
    return ((style + (dir < 0 ? -1 : 1)) % n + n) % n;
}

int picco_lock_rotate_style(uint32_t day)
{
    static const uint8_t ROTATION[] = {
        PICCO_LOCK_STYLE_SMART, PICCO_LOCK_STYLE_WEATHER,
        PICCO_LOCK_STYLE_FRONT_PAGE, PICCO_LOCK_STYLE_PANELS,
        PICCO_LOCK_STYLE_DASH_MOOD, PICCO_LOCK_STYLE_QUOTE,
        PICCO_LOCK_STYLE_COMIC, PICCO_LOCK_STYLE_STOCKS,
    };
    return ROTATION[day % (sizeof(ROTATION) / sizeof(ROTATION[0]))];
}
/* Clean a headline/title fragment before it earns a branch:
 * an invisible-only headline (ZWSP/BOM from a synced archive)
 * or doc title (NBSP-only filename copied over USB) is non-empty
 * raw, so the line dangled at "First:" / "through" once the
 * post-clean dropped it. False when nothing readable remains. */
static bool clean_fragment(const char *src, char *out, size_t cap)
{
    if (!src || cap == 0) return false;
    size_t n = strlen(src);
    if (n > cap - 1) n = cap - 1;
    memcpy(out, src, n);
    out[n] = '\0';
    for (size_t i = 0; out[i]; i++)
        if ((unsigned char)out[i] < 0x20 || out[i] == 0x7f) out[i] = ' ';
    utf8_sanitize(out);
    invisible_sanitize(out);
    n = 0;
    bool last_space = true;
    for (size_t i = 0; out[i]; i++) {
        if (out[i] == ' ' && last_space) continue;
        out[n++] = out[i];
        last_space = out[i] == ' ';
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = '\0';
    return n > 0;
}

void picco_lock_dash_line(char *out, size_t cap, int unread,
                          const char *headline, int battery_pct,
                          bool charging, bool plugged, int doc_pct,
                          const char *doc_title, int streak)
{
    if (!out || cap == 0) return;
    if (battery_pct > 100) battery_pct = 100;
    char head[121], title[81];
    bool have_head = clean_fragment(headline, head, sizeof(head));
    bool have_title = clean_fragment(doc_title, title, sizeof(title));
    if (unread > 0 && have_head)
        snprintf(out, cap, "%d unread. First: %s", unread, head);
    else if (unread > 0)
        snprintf(out, cap, "%d unread articles waiting in Dash News",
                 unread);
    else if (battery_pct >= 0 && battery_pct <= 20 && !plugged &&
             !charging)
        snprintf(out, cap, "Battery %d%% - plug me in soon, please",
                 battery_pct);
    else if (charging && battery_pct >= 0)
        snprintf(out, cap, "Charging: %d%%. News and books sync while "
                           "I sip", battery_pct);
    else if (doc_pct >= 0 && doc_pct < 100 && have_title)
        snprintf(out, cap, "You're %d%% through %s", doc_pct, title);
    else if (streak > 1)
        snprintf(out, cap, "%d-day reading streak. Keep it alive?",
                 streak);
    else if (battery_pct >= 0)
        snprintf(out, cap, "Battery %d%%%s - all caught up",
                 battery_pct, plugged ? ", plugged in" : "");
    else
        snprintf(out, cap, "Dash is keeping watch");
    /* Fragments are pre-cleaned; this pass keeps the assembled
     * line tidy if the caller's cap cut it mid-sequence. */
    for (size_t i = 0; out[i]; i++)
        if ((unsigned char)out[i] < 0x20 || out[i] == 0x7f) out[i] = ' ';
    utf8_sanitize(out);
    invisible_sanitize(out);
    size_t n = 0;
    bool last_space = false;
    for (size_t i = 0; out[i]; i++) {
        if (out[i] == ' ' && last_space) continue;
        out[n++] = out[i];
        last_space = out[i] == ' ';
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = '\0';
}

static const char *const LOCK_PANEL_NAMES[PICCO_LOCK_PANEL_COUNT] = {
    "Weather", "News", "Stocks", "Continue", "Comic", "Quote",
    "Photo", "Dash mood", "Front page", "Clock", "Cover",
};
const char *picco_lock_panel_name(int panel)
{
    if (panel < 0 || panel >= PICCO_LOCK_PANEL_COUNT) return "?";
    return LOCK_PANEL_NAMES[panel];
}
void picco_lock_panels_default(uint8_t out[PICCO_LOCK_PANELS_MAX])
{
    out[0] = PICCO_LOCK_PANEL_WEATHER;
    out[1] = PICCO_LOCK_PANEL_NEWS;
    out[2] = PICCO_LOCK_PANEL_STOCKS;
    out[3] = PICCO_LOCK_PANEL_CONTINUE;
}
int picco_lock_panel_pos(const uint8_t panels[PICCO_LOCK_PANELS_MAX],
                         int count, int panel)
{
    if (count > PICCO_LOCK_PANELS_MAX) count = PICCO_LOCK_PANELS_MAX;
    for (int i = 0; i < count; i++)
        if (panels[i] == panel) return i;
    return -1;
}
int picco_lock_panels_sanitize(uint8_t panels[PICCO_LOCK_PANELS_MAX],
                               int count)
{
    uint8_t clean[PICCO_LOCK_PANELS_MAX];
    int n = 0;
    if (count > PICCO_LOCK_PANELS_MAX) count = PICCO_LOCK_PANELS_MAX;
    if (count < 0) count = 0;
    for (int i = 0; i < count && n < PICCO_LOCK_PANELS_MAX; i++) {
        int p = panels[i];
        if (p < 0 || p >= PICCO_LOCK_PANEL_COUNT) continue;
        if (picco_lock_panel_pos(clean, n, p) >= 0) continue;
        clean[n++] = (uint8_t)p;
    }
    uint8_t def[PICCO_LOCK_PANELS_MAX];
    picco_lock_panels_default(def);
    for (int i = 0; n < PICCO_LOCK_PANELS_MAX && i < PICCO_LOCK_PANELS_MAX; i++)
        if (picco_lock_panel_pos(clean, n, def[i]) < 0)
            clean[n++] = def[i];
    for (int i = 0; i < PICCO_LOCK_PANELS_MAX; i++) panels[i] = clean[i];
    return n;
}
int picco_lock_panel_toggle(uint8_t panels[PICCO_LOCK_PANELS_MAX],
                            int count, int panel)
{
    if (count > PICCO_LOCK_PANELS_MAX) count = PICCO_LOCK_PANELS_MAX;
    if (count < 0) count = 0;
    if (panel < 0 || panel >= PICCO_LOCK_PANEL_COUNT) return count;
    int at = picco_lock_panel_pos(panels, count, panel);
    if (at >= 0) {
        for (int i = at; i + 1 < count; i++) panels[i] = panels[i + 1];
        return count - 1;
    }
    if (count >= PICCO_LOCK_PANELS_MAX) return -1;
    panels[count] = (uint8_t)panel;
    return count + 1;
}
