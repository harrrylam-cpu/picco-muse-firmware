/* Dash Says / Daily Puzzle / drawing canvas: pure logic. */
#include "picco_play.h"

#include <string.h>

static uint32_t rng_next(uint32_t *state)
{
    uint32_t x = *state ? *state : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

/* ─── Dash Says ────────────────────────────────────────────────────── */

void picco_says_init(picco_says_t *g, uint32_t seed)
{
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x51AB3u;
    g->level = 0;
}

/* Restore the invariants the hub tick and tap path rely on: a
 * corrupt level/len/pos or a sequence entry past the pads would
 * otherwise wedge the game on "Your turn: 0 of 0" or flash a pad
 * that can never be tapped back. */
static void says_sanitize(picco_says_t *g)
{
    if (g->len < 0) g->len = 0;
    if (g->len > PICCO_SAYS_MAX) g->len = PICCO_SAYS_MAX;
    if (g->level < 0) g->level = 0;
    if (g->level > 100000) g->level = 100000;
    /* Below the cap len == level + 2 is the invariant next_level
     * maintains; a corrupt high level otherwise jumps the sequence
     * straight to the cap (and its bonus) in one call. At the cap
     * the level keeps counting past 62, so only floor it there. */
    if (g->len < PICCO_SAYS_MAX)
        g->level = g->len > 2 ? g->len - 2 : 0;
    else if (g->level < PICCO_SAYS_MAX - 2)
        g->level = PICCO_SAYS_MAX - 2;
    if (g->pos < 0) g->pos = 0;
    if (g->pos > g->len) g->pos = g->len;
    if (g->score < 0) g->score = 0;
    if (g->score > 100000000) g->score = 100000000;
    for (int i = 0; i < g->len; i++)
        if (g->seq[i] >= PICCO_SAYS_PADS)
            g->seq[i] = (uint8_t)(g->seq[i] % PICCO_SAYS_PADS);
}

int picco_says_next_level(picco_says_t *g)
{
    if (!g) return 0;
    says_sanitize(g);
    if (g->over) return g->len;
    if (g->len > 0 && g->pos < g->len) return g->len;  /* double-call guard */
    if (g->level < 100000) g->level++;
    int want = g->level + 2;
    if (want > PICCO_SAYS_MAX) want = PICCO_SAYS_MAX;
    while (g->len < want)
        g->seq[g->len++] = (uint8_t)(rng_next(&g->rng) % PICCO_SAYS_PADS);
    g->pos = 0;
    return g->len;
}

int picco_says_tap(picco_says_t *g, int pad)
{
    if (!g || pad < 0 || pad >= PICCO_SAYS_PADS) return -1;
    says_sanitize(g);
    if (g->over || g->pos >= g->len) return -1;
    if (g->seq[g->pos] != (uint8_t)pad) {
        g->over = true;
        return 0;
    }
    g->pos++;
    if (g->score < 100000000) g->score += 10;
    if (g->score > 100000000) g->score = 100000000;
    if (g->pos >= g->len) {
        int bonus = g->level * 5;
        g->score = g->score > 100000000 - bonus ? 100000000
                                                 : g->score + bonus;
        return 2;
    }
    return 1;
}

void picco_says_replay(picco_says_t *g)
{
    if (!g) return;
    says_sanitize(g);
    if (g->over) return;
    /* Hand back this level's tap points — and, if the level was
     * already completed, its completion bonus too. Deducting only
     * the taps let complete -> replay -> re-complete farm the
     * bonus (and a banked best) forever. */
    int tapped = g->pos < g->len ? g->pos : g->len;
    int back = tapped * 10;
    if (g->len > 0 && g->pos >= g->len) back += g->level * 5;
    g->score -= back;
    if (g->score < 0) g->score = 0;
    g->pos = 0;
}

/* ─── Daily Puzzle ─────────────────────────────────────────────────── */

static const char *const WORDS[] = {
    "MANGA", "PICCO", "DASH", "READER", "CHAPTER", "LIBRARY",
    "VANCOUVER", "RICHMOND", "HARBOUR", "MOUNTAIN", "RAINCOAT",
    "COMIC", "STORY", "PUZZLE", "GARDEN", "AQUARIUM", "STARS",
    "TREEHOUSE", "CANTONESE", "TETRIS", "WORDS", "STOCKS",
    "WEATHER", "BRIEFING", "NEWS", "BOOKMARK", "PAGE", "INK",
    "PAPER", "SCREEN", "BATTERY", "CHARGER", "BUTTON", "SWIPE",
    "DRAWING", "PHOTO", "FRAME", "MEMORY", "SEQUENCE",
    "HERO", "QUEST", "DRAGON", "CASTLE", "FOREST",
    "OCEAN", "ISLAND", "BRIDGE", "MARKET", "FESTIVAL", "LANTERN",
};

int picco_puzzle_word_count(void)
{
    return (int)(sizeof(WORDS) / sizeof(WORDS[0]));
}

void picco_puzzle_make(picco_puzzle_t *p, uint32_t seed)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->seed = seed;
    uint32_t rng = seed * 2654435761u + 97u;
    int n = picco_puzzle_word_count();
    int idx = (int)(rng_next(&rng) % (uint32_t)n);
    const char *word = WORDS[idx];
    size_t len = strlen(word);
    memcpy(p->answer, word, len + 1);

    /* Scramble until it differs from the answer (bounded tries; a
     * rotation is the guaranteed-different fallback). */
    memcpy(p->scrambled, word, len + 1);
    for (int tries = 0; tries < 24; tries++) {
        for (size_t i = len; i > 1; i--) {
            size_t j = rng_next(&rng) % i;
            char tmp = p->scrambled[i - 1];
            p->scrambled[i - 1] = p->scrambled[j];
            p->scrambled[j] = tmp;
        }
        if (strcmp(p->scrambled, p->answer) != 0) break;
        if (tries == 23 && len > 1) {
            char first = p->scrambled[0];
            memmove(p->scrambled, p->scrambled + 1, len - 1);
            p->scrambled[len - 1] = first;
        }
    }

    /* Choices: answer + 3 distinct other words, shuffled. Decoys
     * prefer the answer's length (then nearest): the scramble's
     * length alone used to give the answer away whenever the
     * random decoys were all shorter. An anagram decoy is skipped
     * too — its spelling could be exactly what the scramble shows. */
    int order[64];
    int m = 0;
    for (int i = 0; i < n && m < (int)(sizeof(order) / sizeof(order[0])); i++)
        if (i != idx) order[m++] = i;
    for (int i = m; i > 1; i--) {
        int j = (int)(rng_next(&rng) % (uint32_t)i);
        int tmp = order[i - 1];
        order[i - 1] = order[j];
        order[j] = tmp;
    }
    /* Stable insertion sort by length distance from the answer. */
    for (int i = 1; i < m; i++) {
        int v = order[i];
        int dv = (int)strlen(WORDS[v]) - (int)len;
        if (dv < 0) dv = -dv;
        int j = i - 1;
        while (j >= 0) {
            int dj = (int)strlen(WORDS[order[j]]) - (int)len;
            if (dj < 0) dj = -dj;
            if (dj <= dv) break;
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = v;
    }
    int picks[PICCO_PUZZLE_CHOICES];
    picks[0] = idx;
    int got = 1;
    for (int i = 0; i < m && got < PICCO_PUZZLE_CHOICES; i++) {
        int c = order[i];
        bool dup = false;
        for (int k = 0; k < got; k++)
            if (strcmp(WORDS[picks[k]], WORDS[c]) == 0) dup = true;
        if (!dup && strlen(WORDS[c]) == len) {
            /* Same letters as the answer? Then it is an anagram. */
            int counts[26] = {0};
            for (size_t k = 0; k < len; k++) {
                counts[word[k] - 'A']++;
                counts[WORDS[c][k] - 'A']--;
            }
            dup = true;
            for (int k = 0; k < 26; k++)
                if (counts[k]) dup = false;
        }
        if (!dup) picks[got++] = c;
    }
    /* Word list is far larger than the choice count, so got is
     * full here; pad defensively rather than read uninitialised. */
    while (got < PICCO_PUZZLE_CHOICES) picks[got++] = idx;
    for (int i = PICCO_PUZZLE_CHOICES; i > 1; i--) {
        int j = (int)(rng_next(&rng) % (uint32_t)i);
        int tmp = picks[i - 1];
        picks[i - 1] = picks[j];
        picks[j] = tmp;
    }
    for (int i = 0; i < PICCO_PUZZLE_CHOICES; i++) {
        size_t wl = strlen(WORDS[picks[i]]);
        memcpy(p->choices[i], WORDS[picks[i]], wl + 1);
        if (picks[i] == idx) p->answer_pos = i;
    }
}

bool picco_puzzle_check(const picco_puzzle_t *p, int choice)
{
    if (!p || choice < 0 || choice >= PICCO_PUZZLE_CHOICES ||
        choice != p->answer_pos)
        return false;
    /* A corrupt answer_pos/choices pair must not mark a wrong word
     * correct: the tapped choice has to actually be the answer.
     * Bounded compare — a torn struct may hold no NUL at all. */
    for (int i = 0; i <= PICCO_PUZZLE_WORD_MAX; i++) {
        if (p->choices[choice][i] != p->answer[i]) return false;
        if (p->answer[i] == '\0') return i > 0;
    }
    return false;   /* no terminator inside the slot: not a word */
}

bool picco_puzzle_streak_credit(bool daily, uint32_t today,
                                uint32_t done_day, uint32_t try_day)
{
    /* Stamps from the future mean the clock stepped back after a
     * solve/try: no credit today (the hub then re-stamps done_day
     * to today and the streak survives) instead of crediting a
     * second solve and resetting the streak to 1. */
    return daily && today != 0 &&
           (done_day == 0 || done_day < today) &&
           (try_day == 0 || try_day < today);
}

/* ─── Drawing canvas ───────────────────────────────────────────────── */

void picco_draw_clear(uint8_t *bits)
{
    if (bits) memset(bits, 0, PICCO_DRAW_BYTES);
}

bool picco_draw_get(const uint8_t *bits, int x, int y)
{
    if (!bits || x < 0 || y < 0 || x >= PICCO_DRAW_W || y >= PICCO_DRAW_H)
        return false;
    return (bits[y * PICCO_DRAW_STRIDE + x / 8] >> (7 - (x % 8))) & 1;
}

static void set_px(uint8_t *bits, int x, int y, bool ink)
{
    if (x < 0 || y < 0 || x >= PICCO_DRAW_W || y >= PICCO_DRAW_H) return;
    uint8_t *b = &bits[y * PICCO_DRAW_STRIDE + x / 8];
    uint8_t mask = (uint8_t)(1u << (7 - (x % 8)));
    if (ink) *b |= mask;
    else *b &= (uint8_t)~mask;
}

void picco_draw_stamp(uint8_t *bits, int x, int y, int radius, bool ink)
{
    if (!bits) return;
    /* Clamp the centre near the canvas: x+dx must not overflow. */
    if (x < -32) x = -32;
    if (x > PICCO_DRAW_W + 32) x = PICCO_DRAW_W + 32;
    if (y < -32) y = -32;
    if (y > PICCO_DRAW_H + 32) y = PICCO_DRAW_H + 32;
    if (radius < 0) radius = 0;
    if (radius > 12) radius = 12;
    for (int dy = -radius; dy <= radius; dy++)
        for (int dx = -radius; dx <= radius; dx++)
            if (dx * dx + dy * dy <= radius * radius + radius)
                set_px(bits, x + dx, y + dy, ink);
}

void picco_draw_line(uint8_t *bits, int x0, int y0, int x1, int y1,
                     int radius, bool ink)
{
    if (!bits) return;
    /* Clamp endpoints first: dx/dy/steps maths must not overflow
     * on wild coordinates, and a huge line must not loop forever
     * stamping off-canvas. */
    int lim_x = PICCO_DRAW_W + 32, lim_y = PICCO_DRAW_H + 32;
    x0 = x0 < -32 ? -32 : x0 > lim_x ? lim_x : x0;
    x1 = x1 < -32 ? -32 : x1 > lim_x ? lim_x : x1;
    y0 = y0 < -32 ? -32 : y0 > lim_y ? lim_y : y0;
    y1 = y1 < -32 ? -32 : y1 > lim_y ? lim_y : y1;
    int dx = x1 - x0, dy = y1 - y0;
    int steps = dx < 0 ? -dx : dx;
    int ay = dy < 0 ? -dy : dy;
    if (ay > steps) steps = ay;
    if (steps == 0) {
        picco_draw_stamp(bits, x0, y0, radius, ink);
        return;
    }
    for (int i = 0; i <= steps; i++)
        picco_draw_stamp(bits, x0 + dx * i / steps, y0 + dy * i / steps,
                         radius, ink);
}

int picco_draw_ink_count(const uint8_t *bits)
{
    if (!bits) return 0;
    int n = 0;
    for (int i = 0; i < PICCO_DRAW_BYTES; i++) {
        uint8_t b = bits[i];
        while (b) { n += b & 1; b >>= 1; }
    }
    return n;
}

size_t picco_draw_serialize(const uint8_t *bits, uint8_t *out, size_t cap)
{
    if (!bits || !out) return 0;
    size_t need = PICCO_DRAW_HEADER + PICCO_DRAW_BYTES;
    if (cap < need) return 0;
    memcpy(out, "PDR1", 4);
    out[4] = (uint8_t)(PICCO_DRAW_W & 0xFF);
    out[5] = (uint8_t)(PICCO_DRAW_W >> 8);
    out[6] = (uint8_t)(PICCO_DRAW_H & 0xFF);
    out[7] = (uint8_t)(PICCO_DRAW_H >> 8);
    memcpy(out + PICCO_DRAW_HEADER, bits, PICCO_DRAW_BYTES);
    return need;
}

bool picco_draw_parse(const uint8_t *data, size_t len, uint8_t *bits)
{
    if (!data || !bits) return false;
    if (len != PICCO_DRAW_HEADER + PICCO_DRAW_BYTES) return false;
    if (memcmp(data, "PDR1", 4) != 0) return false;
    int w = data[4] | (data[5] << 8);
    int h = data[6] | (data[7] << 8);
    if (w != PICCO_DRAW_W || h != PICCO_DRAW_H) return false;
    memcpy(bits, data + PICCO_DRAW_HEADER, PICCO_DRAW_BYTES);
    return true;
}

bool picco_draw_name_valid(const char *name)
{
    if (!name || name[0] == '.' || name[0] == ' ') return false;
    size_t len = strlen(name);
    if (len < 5 || len >= 64) return false;
    /* A space/dot just before ".pdr" is stripped by FAT, so the
     * listed name would open a different file than it shows. */
    if (name[len - 5] == ' ' || name[len - 5] == '.') return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        /* FAT-illegal set included: such a name can never be
         * opened/created on the card, only fail confusingly. */
        if (c < 0x20 || c == 0x7F || c == '/' || c == '\\' ||
            c == ':' || c == '*' || c == '?' || c == '"' ||
            c == '<' || c == '>' || c == '|')
            return false;
    }
    const char *ext = name + len - 4;
    return ext[0] == '.' &&
           (ext[1] == 'p' || ext[1] == 'P') &&
           (ext[2] == 'd' || ext[2] == 'D') &&
           (ext[3] == 'r' || ext[3] == 'R');
}

/* Exact save name draw-YYYYMMDD-HHMMSS[-N].pdr: on success *suffix
 * is N (1 for the bare name) and the 15 stamp chars start at name+5. */
static bool draw_stamp_parse(const char *name, int *suffix)
{
    if (strncmp(name, "draw-", 5) != 0) return false;
    const char *s = name + 5;
    for (int i = 0; i < 15; i++) {
        if (i == 8) {
            if (s[i] != '-') return false;
        } else if (s[i] < '0' || s[i] > '9') return false;
    }
    const char *tail = s + 15;
    if (strcmp(tail, ".pdr") == 0) {
        *suffix = 1;
        return true;
    }
    if (tail[0] != '-' || tail[1] < '0' || tail[1] > '9') return false;
    int n = 0;
    const char *p = tail + 1;
    while (*p >= '0' && *p <= '9') {
        n = n * 10 + (*p - '0');
        if (n > 9999) return false;   /* draw_save stops at -1000 */
        p++;
    }
    if (strcmp(p, ".pdr") != 0) return false;
    *suffix = n;
    return true;
}

/* Sort key for a gallery name: a stamped save keys as
 * "draw-<stamp>-<suffix zero-padded to 4>.pdr" (bare = -0001), any
 * other name keys as itself. Comparing keys (then the raw names,
 * for -1 vs bare) is a total order; comparing stamped pairs
 * numerically but mixed pairs by raw strcmp was not: bare < -1x
 * (hand-named) < -10 < bare, so gallery order depended on readdir
 * order and a newest save could insert behind older ones. */
static const char *draw_name_key(const char *name, char buf[32])
{
    int suffix = 0;
    if (!draw_stamp_parse(name, &suffix)) return name;
    memcpy(buf, name, 20);            /* "draw-" + 15 stamp chars */
    buf[20] = '-';
    buf[21] = (char)('0' + (suffix / 1000) % 10);
    buf[22] = (char)('0' + (suffix / 100) % 10);
    buf[23] = (char)('0' + (suffix / 10) % 10);
    buf[24] = (char)('0' + suffix % 10);
    memcpy(buf + 25, ".pdr", 5);
    return buf;
}

int picco_draw_name_cmp(const char *a, const char *b)
{
    if (!a) return b ? 1 : 0;
    if (!b) return -1;
    char ka[32], kb[32];
    int c = strcmp(draw_name_key(b, kb), draw_name_key(a, ka));
    if (c != 0) return c;             /* newest / largest first */
    return strcmp(b, a);
}

enum picco_draw_draft_action picco_draw_draft_action(bool draft_dirty,
                                                     int ink_count)
{
    if (!draft_dirty) return PICCO_DRAW_DRAFT_NONE;
    return ink_count > 0 ? PICCO_DRAW_DRAFT_SAVE : PICCO_DRAW_DRAFT_REMOVE;
}

bool picco_draw_draft_dirty_after(bool draft_dirty, bool action_ok)
{
    return action_ok ? false : draft_dirty;
}

enum picco_draw_draft_pick picco_draw_draft_pick(
    enum picco_draw_draft_file_state canonical,
    enum picco_draw_draft_file_state bak)
{
    if (canonical == PICCO_DRAW_DRAFT_FILE_INK)
        return PICCO_DRAW_DRAFT_PICK_CANONICAL;
    if (bak == PICCO_DRAW_DRAFT_FILE_INK)
        return PICCO_DRAW_DRAFT_PICK_BAK;
    if (canonical == PICCO_DRAW_DRAFT_FILE_UNREADABLE ||
        bak == PICCO_DRAW_DRAFT_FILE_UNREADABLE)
        return PICCO_DRAW_DRAFT_PICK_UNKNOWN;
    return PICCO_DRAW_DRAFT_PICK_NONE;
}

bool picco_draw_draft_unknown_on_pick(
    enum picco_draw_draft_file_state canonical,
    enum picco_draw_draft_file_state bak)
{
    if (canonical == PICCO_DRAW_DRAFT_FILE_UNREADABLE) return true;
    return bak == PICCO_DRAW_DRAFT_FILE_UNREADABLE &&
           canonical != PICCO_DRAW_DRAFT_FILE_INK;
}

bool picco_draw_draft_unseen(bool draft_checked, bool draft_exists)
{
    return !draft_checked && draft_exists;
}

bool picco_draw_draft_unknown_after(
    bool draft_unknown, enum picco_draw_draft_resolution how)
{
    return draft_unknown && how == PICCO_DRAW_DRAFT_RESOLVE_STROKE;
}
