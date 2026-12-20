/* AI Story + AI Manga: pure logic. See picco_story.h. */
#include "picco_story.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static const char *HEROES[PICCO_STORY_HEROES] = {
    "dash the ink drop", "a retired pirate cat", "a robot gardener",
    "a shy dragon", "a night-bus driver", "a kid inventor",
};
static const char *SETTINGS[PICCO_STORY_SETTINGS] = {
    "rainy Vancouver", "a floating night market", "the last lighthouse",
    "a sky train to the moon", "a tiny island library", "old Richmond",
};
static const char *TONES[PICCO_STORY_TONES] = {
    "cozy", "funny", "mysterious", "epic", "spooky-lite",
};

static int clampi(int v, int n) { return v < 0 ? 0 : v >= n ? n - 1 : v; }
const char *picco_story_hero(int i) { return HEROES[clampi(i, PICCO_STORY_HEROES)]; }
const char *picco_story_setting(int i) { return SETTINGS[clampi(i, PICCO_STORY_SETTINGS)]; }
const char *picco_story_tone(int i) { return TONES[clampi(i, PICCO_STORY_TONES)]; }
const char *picco_story_mode_name(int mode)
{
    return mode == PICCO_STORY_MODE_MANGA ? "AI Manga" : "Story";
}

void picco_story_init(picco_story_state_t *st, int mode)
{
    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->mode = mode == PICCO_STORY_MODE_MANGA ? PICCO_STORY_MODE_MANGA
                                              : PICCO_STORY_MODE_STORY;
    st->chapter = 1;
}

/* Length of s[0..n) with any incomplete trailing UTF-8 sequence dropped. */
static size_t utf8_trim_len(const char *s, size_t n)
{
    if (!n) return 0;
    size_t i = n;
    while (i && ((unsigned char)s[i - 1] & 0xC0) == 0x80) i--;
    if (i == n)  /* ends on ASCII or a lone lead byte */
        return (unsigned char)s[n - 1] >= 0xC0 ? n - 1 : n;
    if (!i) return 0;  /* nothing but continuation bytes */
    unsigned char lead = (unsigned char)s[i - 1];
    if (lead < 0xC0) return i;  /* orphan continuations after ASCII */
    size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
    return n - (i - 1) < need ? i - 1 : n;
}

/* One printable line: controls/newlines become spaces (a saved title
 * with a newline would break the state file + prompt format),
 * and a split UTF-8 tail from a byte cut is dropped. */
static void sanitize_line(char *s)
{
    for (char *p = s; *p; p++)
        if ((unsigned char)*p < 0x20 || (unsigned char)*p == 0x7F)
            *p = ' ';
    s[utf8_trim_len(s, strlen(s))] = '\0';
}

void picco_story_clamp(picco_story_state_t *st)
{
    if (!st) return;
    if (st->mode > PICCO_STORY_MODE_MANGA) st->mode = PICCO_STORY_MODE_STORY;
    st->hero = (uint8_t)clampi(st->hero, PICCO_STORY_HEROES);
    st->setting = (uint8_t)clampi(st->setting, PICCO_STORY_SETTINGS);
    st->tone = (uint8_t)clampi(st->tone, PICCO_STORY_TONES);
    if (st->chapter < 1) st->chapter = 1;
    if (st->chapter > PICCO_STORY_CHAPTER_MAX) st->chapter = PICCO_STORY_CHAPTER_MAX;
    st->title[PICCO_STORY_TITLE_MAX - 1] = '\0';
    st->last_choice[PICCO_STORY_CHOICE_MAX - 1] = '\0';
    sanitize_line(st->title);
    sanitize_line(st->last_choice);
}


void picco_story_advance(picco_story_state_t *st, const char *choice)
{
    if (!st) return;
    picco_story_clamp(st);
    if (st->chapter < PICCO_STORY_CHAPTER_MAX) st->chapter++;
    if (choice) {
        size_t n = strlen(choice);
        if (n >= sizeof(st->last_choice)) n = sizeof(st->last_choice) - 1;
        n = utf8_trim_len(choice, n);
        memcpy(st->last_choice, choice, n);
        st->last_choice[n] = '\0';
    }
}

bool picco_story_cache_name(const picco_story_state_t *st, char *out, size_t cap)
{
    if (!st || !out || cap < 32) return false;
    picco_story_state_t s = *st;
    picco_story_clamp(&s);
    int n = snprintf(out, cap, "%s-h%u-s%u-t%u-ch%03u.txt",
                     s.mode == PICCO_STORY_MODE_MANGA ? "manga" : "story",
                     s.hero, s.setting, s.tone, s.chapter);
    return n > 0 && (size_t)n < cap;
}

int picco_story_prompt(const picco_story_state_t *st, const char *choice,
                       char *out, size_t cap)
{
    if (!st || !out || cap < 256) return 0;
    picco_story_state_t s = *st;
    picco_story_clamp(&s);
    bool manga = s.mode == PICCO_STORY_MODE_MANGA;
    char clean_choice[PICCO_STORY_CHOICE_MAX];
    clean_choice[0] = '\0';
    if (choice) {
        size_t cn = strlen(choice);
        if (cn >= sizeof(clean_choice)) cn = sizeof(clean_choice) - 1;
        cn = utf8_trim_len(choice, cn);
        memcpy(clean_choice, choice, cn);
        clean_choice[cn] = '\0';
        sanitize_line(clean_choice);
    }
    choice = clean_choice;
    int n = snprintf(out, cap,
        "[Tapped on my Picco] %s generator. I will not type; choices only.\n"
        "Hero: %s. Setting: %s. Tone: %s. Title so far: %s.\n"
        "Write %s %u now%s%s%s. Keep continuity, end on a hook.\n"
        "Reply in EXACTLY this plain-text format, under 2200 characters, "
        "no markdown/links:\n"
        "TITLE: <short title>\n"
        "%s"
        "OPTIONS:\n"
        "1. <what happens next, under 55 chars>\n"
        "2. <a different, related option>\n"
        "3. <a surprising but related option>\n"
        "4. <a cozy/safe option>",
        manga ? "AI manga" : "AI story",
        picco_story_hero(s.hero), picco_story_setting(s.setting),
        picco_story_tone(s.tone), s.title[0] ? s.title : "(new)",
        manga ? "scene" : "chapter", s.chapter,
        choice && choice[0] ? ", because I chose: " : "",
        choice && choice[0] ? choice : "",
        choice && choice[0] ? "" : " (the opening)",
        manga ? "PANEL 1: <scene + dialogue in quotes, under 160 chars>\n"
                "PANEL 2: <next beat + dialogue>\n"
                "PANEL 3: <turn + dialogue>\n"
                "PANEL 4: <cliffhanger + dialogue>\n"
              : "<the chapter: 130-180 words, 2-3 short paragraphs>\n");
    if (n < 0 || (size_t)n >= cap) return 0;
    return n;
}

/* Copy [begin,end) trimmed into out[cap], UTF-8 safe at the cut. */
static void copy_trim(char *out, size_t cap, const char *begin, const char *end)
{
    if (!cap) return;
    while (begin < end && (*begin == ' ' || *begin == '\t' || *begin == '\r' ||
                           *begin == '\n'))
        begin++;
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t' ||
                           end[-1] == '\r' || end[-1] == '\n'))
        end--;
    /* **bold** title/panel/choice, incl. a lone trailing close from
     * "**1. Foo**" where the marker scan ate the opening. */
    if (end - begin >= 2 && begin[0] == '*' && begin[1] == '*') begin += 2;
    if (end - begin >= 2 && end[-1] == '*' && end[-2] == '*') end -= 2;
    while (begin < end && (*begin == ' ' || *begin == '\t')) begin++;
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t' ||
                           end[-1] == '\r')) end--;
    size_t n = (size_t)(end - begin);
    if (n >= cap) n = utf8_trim_len(begin, cap - 1);
    memcpy(out, begin, n);
    out[n] = '\0';
    sanitize_line(out);   /* controls -> spaces, split tail dropped */
}

static bool line_is(const char *p, const char *word)
{
    size_t n = strlen(word);
    return strncasecmp(p, word, n) == 0;
}

/* Skip indent + markdown decoration ("**TITLE:**", "## OPTIONS:") so a
 * bolded marker is still a marker, not prose. */
static const char *marker_at(const char *t, const char *eol)
{
    while (t < eol && (*t == ' ' || *t == '\t')) t++;
    while (t < eol && (*t == '*' || *t == '#')) t++;
    while (t < eol && (*t == ' ' || *t == '\t')) t++;
    return t;
}

/* OPTIONS/CHOICES header: colon, end-of-line, or markdown close after
 * the word — "OPTIONS trading surges" is a headline, not a header. */
static bool options_header(const char *t, const char *eol)
{
    const char *w = NULL;
    if (line_is(t, "OPTIONS")) w = t + 7;
    else if (line_is(t, "CHOICES")) w = t + 7;
    if (!w || w > eol) return false;
    while (w < eol && (*w == ' ' || *w == '\t' || *w == '*')) w++;
    return w >= eol || *w == ':' || *w == '\r';
}

static void default_choices(const picco_story_state_t *st,
                            picco_story_chapter_t *out)
{
    static const char *DEF[PICCO_STORY_MAX_CHOICES] = {
        "Follow the strange clue", "Ask a friend for help",
        "Take the risky shortcut", "Rest, then decide at dawn",
    };
    (void)st;
    for (int i = 0; i < PICCO_STORY_MAX_CHOICES &&
                    out->choice_count < PICCO_STORY_MAX_CHOICES; i++) {
        bool dup = false;
        for (int j = 0; j < out->choice_count; j++)
            if (strcmp(out->choices[j], DEF[i]) == 0) dup = true;
        if (!dup) {
            copy_trim(out->choices[out->choice_count],
                      sizeof(out->choices[0]), DEF[i], DEF[i] + strlen(DEF[i]));
            out->choice_count++;
        }
    }
}

bool picco_story_parse(const picco_story_state_t *st, const char *reply,
                       picco_story_chapter_t *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!reply || !reply[0]) return false;
    picco_story_state_t s;
    picco_story_init(&s, PICCO_STORY_MODE_STORY);
    if (st) { s = *st; picco_story_clamp(&s); }
    copy_trim(out->title, sizeof(out->title), s.title, s.title + strlen(s.title));

    /* Find the OPTIONS:/CHOICES: block; body is everything before it. */
    const char *opt = NULL;
    for (const char *p = reply; *p; p++) {
        if (p == reply || p[-1] == '\n') {
            const char *eol = p;
            while (*eol && *eol != '\n') eol++;
            if (options_header(marker_at(p, eol), eol)) {
                opt = p;
                break;
            }
        }
    }
    const char *body_end = opt ? opt : reply + strlen(reply);

    /* Walk body lines: TITLE: and PANEL n: are lifted out; the rest
     * is prose. Panels also join into body for the cache/fallback. */
    size_t body_used = 0;
    bool title_seen = false;
    bool blank_pending = false;   /* paragraph break to preserve */
    const char *p = reply;
    while (p < body_end) {
        const char *eol = p;
        while (eol < body_end && *eol != '\n') eol++;
        const char *next = eol < body_end ? eol + 1 : eol;
        const char *t = marker_at(p, eol);
        if (line_is(t, "TITLE:") && !title_seen) {
            title_seen = true;
            copy_trim(out->title, sizeof(out->title), t + 6, eol);
            if (!out->title[0])   /* "TITLE:" alone: keep state's */
                copy_trim(out->title, sizeof(out->title), s.title,
                          s.title + strlen(s.title));
        } else if (line_is(t, "PANEL") && t + 5 <= eol &&
                   (t[5] == ':' || isdigit((unsigned char)t[5]) ||
                    (t[5] == ' ' && t + 6 <= eol &&
                     isdigit((unsigned char)t[6])))) {
            bool accepted = false;
            const char *colon = t;
            while (colon < eol && *colon != ':') colon++;
            if (colon < eol) {
                /* Place by panel number when given (1-4): out-of-order
                 * or duplicated panels land in their own frame. */
                int slot = out->panel_count;
                const char *d = t + 5;
                while (d < colon && (*d == ' ' || *d == '*')) d++;
                bool numbered = false;
                if (d < colon && isdigit((unsigned char)*d)) {
                    /* "PANEL 12:" / "PANEL 0:" are not frames 1-4 */
                    numbered = d + 1 >= colon || d[1] == ' ' || d[1] == '*';
                    slot = numbered ? *d - '1' : -1;
                }
                if (slot >= 0 && slot < PICCO_STORY_MAX_PANELS &&
                    !out->panels[slot][0]) {
                    copy_trim(out->panels[slot],
                              sizeof(out->panels[0]), colon + 1, eol);
                    if (out->panels[slot][0]) {
                        accepted = true;
                        if (slot + 1 > out->panel_count)
                            out->panel_count = (uint8_t)(slot + 1);
                    }
                }
            }
            /* Only an accepted panel lands in body: a duplicate or
             * out-of-range panel line used to append anyway, so the
             * cached body disagreed with the frames shown. */
            blank_pending = false;
            const char *src = colon < eol ? colon + 1 : t;
            if (accepted && body_used + 2 < sizeof(out->body)) {
                if (body_used) out->body[body_used++] = '\n';
                char tmp[PICCO_STORY_PANEL_MAX];
                copy_trim(tmp, sizeof(tmp), src, eol);
                size_t n = strlen(tmp);
                if (n > sizeof(out->body) - body_used - 1)
                    n = utf8_trim_len(tmp, sizeof(out->body) - body_used - 1);
                memcpy(out->body + body_used, tmp, n);
                body_used += n;
                out->body[body_used] = '\0';
            }
        } else if (t >= eol) {
            /* Decoration-only line ("**", "##"): not prose. */
        } else if (eol == p || (eol == p + 1 && *p == '\r')) {
            if (body_used) blank_pending = true;   /* paragraph break */
        } else if (eol > p) {
            const char *lend = eol;
            if (lend > p && lend[-1] == '\r') lend--;   /* CRLF reply */
            size_t n = (size_t)(lend - p);
            if (body_used && body_used + 1 < sizeof(out->body))
                out->body[body_used++] = '\n';
            if (blank_pending && body_used &&
                body_used + 1 < sizeof(out->body))
                out->body[body_used++] = '\n';
            blank_pending = false;
            if (n > sizeof(out->body) - body_used - 1)
                n = utf8_trim_len(p, sizeof(out->body) - body_used - 1);
            if (n) {
                memcpy(out->body + body_used, p, n);
                body_used += n;
                out->body[body_used] = '\0';
            }
        }
        p = next;
    }
    /* Trim blank edges of body. */
    {
        char *b = out->body;
        while (*b == '\n' || *b == ' ' || *b == '\r') b++;
        if (b != out->body) memmove(out->body, b, strlen(b) + 1);
        size_t n = strlen(out->body);
        while (n && (out->body[n - 1] == '\n' || out->body[n - 1] == ' ' ||
                     out->body[n - 1] == '\r'))
            out->body[--n] = '\0';
    }
    for (char *b = out->body; *b; b++)
        if ((unsigned char)*b < 0x20 && *b != '\n') *b = ' ';
        else if ((unsigned char)*b == 0x7F) *b = ' ';
    if (!out->body[0] && !out->panel_count)
        return false;   /* title/panel-marker/options only is not a
                         * chapter: resurrecting the raw marker lines as
                         * body cached garbage and ate the turn */
    if (!out->title[0])
        copy_trim(out->title, sizeof(out->title),
                  s.mode == PICCO_STORY_MODE_MANGA ? "Untitled scene"
                                                   : "Untitled chapter",
                  s.mode == PICCO_STORY_MODE_MANGA ? "Untitled scene" + 14
                                                   : "Untitled chapter" + 16);

    if (opt) {
        const char *q = strchr(opt, '\n');
        while (q && out->choice_count < PICCO_STORY_MAX_CHOICES) {
            q++;
            const char *eol = strchr(q, '\n');
            if (!eol) eol = q + strlen(q);
            const char *t = marker_at(q, eol);
            bool marked = false;
            /* marker_at eats a leading '*', so a "* choice" bullet
             * must be spotted on the raw line. */
            const char *raw = q;
            while (raw < eol && (*raw == ' ' || *raw == '\t')) raw++;
            if (raw + 1 < eol && *raw == '*' &&
                (raw[1] == ' ' || raw[1] == '\t')) {
                t = raw + 1;
                marked = true;
            }
            if (!marked && isdigit((unsigned char)*t)) {
                while (t < eol && isdigit((unsigned char)*t)) t++;
                /* "1.5 hours" is a decimal, not choice 1 */
                if (t + 1 < eol && (*t == '.' || *t == ')') &&
                    (t[1] == ' ' || t[1] == '\t' || t[1] == '*')) {
                    t++;
                    marked = true;
                }
            } else if (!marked && t + 1 < eol && (*t == '-' || *t == '*') &&
                       (t[1] == ' ' || t[1] == '\t')) {
                /* "-foo" / "---" are not choices */
                t++;
                marked = true;
            }
            char buf[PICCO_STORY_CHOICE_MAX];
            copy_trim(buf, sizeof(buf), t, eol);
            if (!marked && out->choice_count && q < eol &&
                (*q == ' ' || *q == '\t') && strlen(buf) >= 2) {
                /* Indented wrap of the previous choice: join it
                 * instead of dropping the tail. Unindented lines
                 * (sign-offs) stay ignored. */
                char *last = out->choices[out->choice_count - 1];
                size_t ln = strlen(last);
                if (ln + 1 < sizeof(out->choices[0])) {
                    last[ln] = ' ';
                    size_t room = sizeof(out->choices[0]) - ln - 2;
                    size_t bn = strlen(buf);
                    if (bn > room) bn = utf8_trim_len(buf, room);
                    memcpy(last + ln + 1, buf, bn);
                    last[ln + 1 + bn] = '\0';
                }
            } else if (marked && strlen(buf) >= 2) {
                bool dup = false;
                for (int i = 0; i < out->choice_count; i++)
                    if (strcmp(out->choices[i], buf) == 0) dup = true;
                if (!dup) {
                    copy_trim(out->choices[out->choice_count],
                              sizeof(out->choices[0]), buf, buf + strlen(buf));
                    out->choice_count++;
                }
            }
            q = *eol ? eol : NULL;
        }
    }
    if (out->choice_count < 3) default_choices(&s, out);
    return true;
}

void picco_story_offline(const picco_story_state_t *st,
                         picco_story_chapter_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    picco_story_state_t s;
    picco_story_init(&s, PICCO_STORY_MODE_STORY);
    if (st) { s = *st; picco_story_clamp(&s); }
    const char *hero = picco_story_hero(s.hero);
    const char *where = picco_story_setting(s.setting);
    const char *tone = picco_story_tone(s.tone);
    bool manga = s.mode == PICCO_STORY_MODE_MANGA;

    snprintf(out->title, sizeof(out->title), "%s",
             s.title[0] ? s.title
                        : manga ? "The First Panel" : "The First Page");
    if (s.chapter <= 1) {
        if (manga) {
            snprintf(out->panels[0], sizeof(out->panels[0]),
                     "%s wakes in %s. \"Today feels %s.\"",
                     hero, where, tone);
            snprintf(out->panels[1], sizeof(out->panels[1]),
                     "A paper star drifts down, humming a tiny tune.");
            snprintf(out->panels[2], sizeof(out->panels[2]),
                     "\"That star knows my name,\" %s whispers.", hero);
            snprintf(out->panels[3], sizeof(out->panels[3]),
                     "The star points down a street that was not there yesterday.");
            out->panel_count = 4;
        } else {
            snprintf(out->body, sizeof(out->body),
                     "In %s, %s found a paper star humming on the "
                     "doorstep. It was warm, %s, and folded from a page "
                     "that had never been written.\n\n"
                     "\"You are early,\" said the star. \"The story was "
                     "supposed to start tomorrow.\" Behind it, a street "
                     "that had not existed yesterday waited, lit by "
                     "windows full of tiny moons.",
                     where, hero, tone);
        }
    } else {
        const char *did = s.last_choice[0] ? s.last_choice
                                           : "kept walking";
        if (manga) {
            snprintf(out->panels[0], sizeof(out->panels[0]),
                     "Because of the choice - %s - the street changes.", did);
            snprintf(out->panels[1], sizeof(out->panels[1]),
                     "%s follows the paper star through %s.", hero, where);
            snprintf(out->panels[2], sizeof(out->panels[2]),
                     "\"Almost there,\" the star hums, %s as ever.", tone);
            snprintf(out->panels[3], sizeof(out->panels[3]),
                     "A door opens by itself. Something inside says hello.");
            out->panel_count = 4;
        } else {
            snprintf(out->body, sizeof(out->body),
                     "Chapter %u. The choice - %s - changed the street "
                     "itself. %s followed the paper star through %s, "
                     "past windows where the tiny moons were having "
                     "breakfast.\n\n"
                     "\"Almost there,\" the star hummed, %s as ever. "
                     "Then a door opened by itself, and something "
                     "inside said hello in a voice like turning pages.",
                     s.chapter, did, hero, where, tone);
        }
    }
    if (manga && !out->body[0]) {
        size_t used = 0;
        for (int i = 0; i < out->panel_count; i++) {
            int n = snprintf(out->body + used, sizeof(out->body) - used,
                             "%sPANEL %d: %s", used ? "\n" : "", i + 1,
                             out->panels[i]);
            if (n < 0) break;
            used += (size_t)n < sizeof(out->body) - used
                        ? (size_t)n : sizeof(out->body) - used - 1;
            if (used + 1 >= sizeof(out->body)) break;
        }
    }
    /* snprintf cuts are byte-wise: drop any split UTF-8 tail (a long
     * last_choice in the continuation could end mid-character). */
    out->title[utf8_trim_len(out->title, strlen(out->title))] = '\0';
    out->body[utf8_trim_len(out->body, strlen(out->body))] = '\0';
    for (int i = 0; i < out->panel_count; i++)
        out->panels[i][utf8_trim_len(out->panels[i],
                                     strlen(out->panels[i]))] = '\0';
    static const char *NEXT[PICCO_STORY_MAX_CHOICES] = {
        "Follow the paper star", "Knock on the moonlit door",
        "Ask the star its secret", "Pocket the star and explore",
    };
    out->choice_count = PICCO_STORY_MAX_CHOICES;
    for (int i = 0; i < PICCO_STORY_MAX_CHOICES; i++)
        copy_trim(out->choices[i], sizeof(out->choices[i]),
                  NEXT[i], NEXT[i] + strlen(NEXT[i]));
}
