/*
 * BOOX Picco — EPUB / PDF / CBZ format support.
 *
 * Written without a compiler available: verify on first ESP-IDF build.
 * Items to confirm against the pinned IDF: "miniz.h" and "rom/tjpgd.h"
 * include paths, and that the ROM TJpgDec emits RGB888.
 */

#include "picco_formats.h"
#include "picco_archive.h"
#include "picco_heavy.h"
#include "picco_hw.h"
#include "picco_img_scale.h"
#include "picco_textnorm.h"
#include "picco_natural.h"
#include "picco_formats_parse.h"
#include "picco_store_text.h" /* picco_store_swap_in */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "miniz.h"
#include "rom/tjpgd.h"

static const char *TAG = "picco.fmt";

#ifndef CACHE_DIR
#define CACHE_DIR "/sdcard/.picco_cache"   /* host fixture test overrides */
#endif
#define PAGE_W 480
#define PAGE_H 800

#define PICCO_STRIP_MALLOC(n) heap_caps_malloc((n), MALLOC_CAP_SPIRAM)
#include "picco_manga_strip.h"

/* ─── helpers ────────────────────────────────────────────────────────────── */

static bool has_ext(const char *path, const char *ext)
{
    /* Folded compare: a fullwidth "001．ｊｐｇ" CBZ entry counted
     * as a page (picco_cbz_is_image_name) must also pass the render
     * dispatch here, or it placeholders despite being decodable. */
    char folded[16];
    return picco_ext_folded(path, folded, sizeof(folded)) &&
           strcmp(folded, ext) == 0;
}

bool picco_fmt_is_epub(const char *p) { return has_ext(p, ".epub"); }
bool picco_fmt_is_pdf(const char *p) { return has_ext(p, ".pdf"); }
bool picco_fmt_is_cbz(const char *p) { return has_ext(p, ".cbz") || has_ext(p, ".zip"); }   /* a .zip of pages too */

static void cache_path_for(const char *src, size_t size, long mtime, char *out, size_t cap)
{
    uint32_t h = 2166136261u;
    for (const char *p = src; *p; ++p) {
        h ^= (uint8_t)*p;
        h *= 16777619u;
    }
    h ^= (uint32_t)size;
    h *= 16777619u;
    h ^= (uint32_t)mtime;   /* replaced book at same path/size must not serve stale text */
    h ^= 0x76380000u;   /* cache format v8: v7 + placeholder image spine
                         * pages count missing/truncated, so v7 caches
                         * that baked them finishable reconvert */
    snprintf(out, cap, CACHE_DIR "/%08lx.txt", (unsigned long)h);
}

/* Conversions write <cache>.part and rename onto the cache only on success:
 * a crash/power loss mid-convert must never leave a truncated .txt that the
 * size>0 cache-hit check then serves as the whole book forever. */
static bool part_path_for(const char *dst, char *out, size_t cap)
{
    int n = snprintf(out, cap, "%s.part", dst);
    return n > 0 && (size_t)n < cap;
}

static bool commit_part(const char *part, const char *dst)
{
    /* Shared swap: FATFS rename won't overwrite, and a .bak holding
     * the only previous cache survives until the new copy lands. */
    char bak[176];
    if (snprintf(bak, sizeof(bak), "%s.bak", dst) >= (int)sizeof(bak)) {
        remove(part);
        return false;
    }
    if (!picco_store_swap_in(part, dst, bak)) {
        remove(part);
        return false;
    }
    return true;
}

static const char *ci_find(const char *hay, const char *needle)
{
    size_t nl = strlen(needle);
    for (; *hay; ++hay) {
        if (strncasecmp(hay, needle, nl) == 0) return hay;
    }
    return NULL;
}

static const char *tag_end(const char *p);

/* The tag "<name ...>" itself, not a longer one that starts the same
 * ("<rootfile" vs "<rootfiles>"), with an optional namespace prefix:
 * valid OPFs written as <opf:item .../> were refused wholesale. */
static const char *find_tag(const char *hay, const char *name)
{
    size_t nl = strlen(name);
    for (const char *p = hay; (p = strchr(p, '<')) != NULL; p++) {
        /* Commented-out / CDATA tags are not tags: a phantom
         * rootfile/item/itemref inside one was taken as real. */
        if (strncmp(p, "<!--", 4) == 0) {
            const char *e = strstr(p + 4, "-->");
            if (!e) return NULL;
            p = e + 2;   /* loop p++ lands past "-->" */
            continue;
        }
        if (strncmp(p, "<![CDATA[", 9) == 0) {
            const char *e = strstr(p + 9, "]]>");
            if (!e) return NULL;
            p = e + 2;
            continue;
        }
        const char *q = p + 1;
        if (*q == '/') continue;   /* closing tag */
        /* Optional prefix: "opf:item" -- local name after the colon. */
        const char *colon = NULL;
        for (const char *r = q; *r && (isalnum((unsigned char)*r) || *r == '-' ||
                                       *r == '_' || *r == '.' || *r == ':'); r++)
            if (*r == ':') { colon = r; break; }
        const char *local = colon ? colon + 1 : q;
        /* Script/style contents are not markup: a JS string holding
         * "<body>" in the head hijacked the chapter start and leaked
         * the script tail + title into the book text. */
        if (strcasecmp(name, "script") != 0 && strcasecmp(name, "style") != 0) {
            const char *raw = NULL;
            if (strncasecmp(local, "script", 6) == 0 &&
                strchr(" \t\r\n/>", local[6])) raw = "</script";
            else if (strncasecmp(local, "style", 5) == 0 &&
                     strchr(" \t\r\n/>", local[5])) raw = "</style";
            const char *te = raw ? tag_end(p) : NULL;
            if (raw && !(te && te > p && te[-1] == '/')) {   /* not <script/> */
                const char *c = ci_find(local, raw);
                if (!c) return NULL;   /* rest of file is script/style */
                const char *ce = strchr(c, '>');
                if (!ce) return NULL;
                p = ce;   /* loop p++ lands past the close tag */
                continue;
            }
        }
        if (strncasecmp(local, name, nl) != 0) continue;
        char c = local[nl];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '/' || c == '>')
            return p;
    }
    return NULL;
}

/* The '>' ending the tag at p, skipping quoted attribute values: a
 * title/alt containing '>' ("a > b") ended the tag early, leaking
 * the rest of the attribute into the book text and hiding a later
 * src= from the picture pass. Only a quote opening a value (after
 * '=') counts, as in tag_attr: an apostrophe in a sloppy unquoted
 * value (<p class=don't>) otherwise opened a quote that never
 * closed and silently dropped the rest of the chapter. NULL when
 * the tag never ends. */
static const char *tag_end(const char *p)
{
    const char *tag = p;
    char quote = 0;
    for (; *p; p++) {
        if (quote) {
            if (*p == quote) quote = 0;
        } else if (*p == '"' || *p == '\'') {
            const char *b = p;
            while (b > tag && isspace((unsigned char)b[-1])) b--;
            if (b > tag && b[-1] == '=') quote = *p;
        } else if (*p == '>') {
            return p;
        }
    }
    return NULL;
}

/* Attribute value as a range into the tag, no copy: a srcset
 * value longer than any fixed buffer still yields its candidates
 * (copying it whole into 256 bytes failed multi-candidate
 * srcsets and lost the picture to its alt text). */
static bool tag_attr_range(const char *tag, const char *end,
                           const char *name,
                           const char **out_v, size_t *out_len)
{
    size_t nl = strlen(name);
    for (const char *p = tag; p + nl < end; ++p) {
        /* Skip quoted attribute values: alt="diagram src=fake.jpg"
         * matched src= inside the alt text and dropped the real
         * picture. Only a quote opening a value (after '=') counts,
         * so an apostrophe in a sloppy unquoted value can't hide
         * the attributes behind it. */
        if (*p == '"' || *p == '\'') {
            const char *b = p;
            while (b > tag && isspace((unsigned char)b[-1])) b--;
            if (b > tag && b[-1] == '=') {
                char quote = *p++;
                while (p < end && *p != quote) p++;
                if (p >= end) break;
            }
            continue;
        }
        if (strncasecmp(p, name, nl) != 0) continue;
        if (p == tag || !isspace((unsigned char)p[-1])) continue;
        const char *q = p + nl;
        while (q < end && isspace((unsigned char)*q)) q++;
        if (q >= end || *q != '=') continue;
        q++;
        while (q < end && isspace((unsigned char)*q)) q++;
        if (q >= end) continue;
        const char *v;
        if (*q == '"' || *q == '\'') {
            char quote = *q++;
            v = q;
            while (q < end && *q != quote) q++;
        } else {
            /* Unquoted value (sloppy non-XHTML EPUBs): runs to
             * whitespace or the tag end; a trailing '/' is the
             * self-closing marker, not part of the value. */
            v = q;
            while (q < end && !isspace((unsigned char)*q) && *q != '>') q++;
            if (q > v && q[-1] == '/' && q == end) q--;
            if (q == v) continue;
        }
        *out_v = v;
        *out_len = (size_t)(q - v);
        return true;
    }
    return false;
}

/* Copy attribute `name` of the tag starting at `tag` (up to `end`) into out. */
static bool tag_attr(const char *tag, const char *end, const char *name, char *out, size_t cap)
{
    const char *v;
    size_t len;
    if (!tag_attr_range(tag, end, name, &v, &len)) return false;
    if (len >= cap) {   /* truncated value is a wrong path/id: fail, don't guess */
        if (cap) out[0] = '\0';
        return false;
    }
    memcpy(out, v, len);
    out[len] = '\0';
    picco_fmt_attr_unescape(out);   /* href="ch&amp;1.xhtml" names ch&1.xhtml */
    return true;
}

/* The package file named by container.xml. Multi-rendition EPUBs can
 * list a PDF rendition first; first-wins selection parsed the PDF as
 * the OPF and the book would not open (and showed no cover) despite a
 * readable oebps-package rendition behind it. Prefer the first
 * rootfile whose media-type is application/oebps-package+xml, else
 * the first full-path seen. */
static bool epub_rootfile_path(const char *container, char *out, size_t cap)
{
    char first[256] = {0};
    for (const char *p = container; ; ) {
        const char *rf = find_tag(p, "rootfile");
        if (!rf) break;
        const char *rfe = tag_end(rf);
        if (!rfe) rfe = rf + strlen(rf);
        char path[256], type[64];
        if (tag_attr(rf, rfe, "full-path", path, sizeof(path)) && path[0]) {
            if (!first[0]) strlcpy(first, path, sizeof(first));
            if (tag_attr(rf, rfe, "media-type", type, sizeof(type)) &&
                strcasecmp(type, "application/oebps-package+xml") == 0) {
                if (strlen(path) >= cap) return false;
                strlcpy(out, path, cap);
                return true;
            }
        }
        if (!*rfe) break;
        p = rfe + 1;
    }
    if (!first[0] || strlen(first) >= cap) return false;
    strlcpy(out, first, cap);
    return true;
}

/* ─── HTML/XHTML -> text ─────────────────────────────────────────────────── */

typedef struct {
    FILE *out;
    int newlines; /* consecutive newlines just written */
    bool space;   /* last char written was whitespace */
    size_t chars;
    /* EPUB pictures (NULL zip: none, as for PDF) */
    const picco_zip_t *zip;
    char chap_dir[256];   /* the chapter file's folder in the archive, for relative src */
    char img_base[64];    /* cache path prefix for this book's pictures */
    int images;
    bool pictures_capped;  /* PICTURES_MAX hit: later pictures dropped, say so in the text */
    bool picture_oom;      /* transient: discard chapter, never bake alt text */
    int64_t deadline_us;   /* conversion budget: a pathological book errors, never wedges */
    bool aborted;          /* deadline/stop hit mid-conversion */
    volatile bool *stop;   /* background conversion cancel (book closed/switched) */
    bool stop_hit;         /* aborted because *stop, not the deadline */
} txt_t;

#define CONVERT_BUDGET_US (45LL * 1000000LL)
static bool txt_expired(txt_t *t)
{
    if (t->stop && *t->stop) { t->aborted = true; t->stop_hit = true; }
    if (t->deadline_us && esp_timer_get_time() > t->deadline_us) t->aborted = true;
    return t->aborted;
}

#define PICTURE_MAX_W 460
#define PICTURE_MAX_H 660
static bool epub_picture(txt_t *t, const char *src);   /* true when the picture page was written */
static uint8_t *jpeg_decode_gray(const uint8_t *jpg, size_t len, int min_w, int min_h, int *ow, int *oh, bool *oom);
static uint8_t *image_decode_gray(const uint8_t *img, size_t len, int min_w, int min_h, int *ow, int *oh, bool *oom);

static void txt_newline(txt_t *t, int want)
{
    while (t->newlines < want) {
        fputc('\n', t->out);
        t->newlines++;
    }
    t->space = true;
}

static void txt_char(txt_t *t, uint32_t cp)
{
    if (cp == ' ' || cp == '\t' || cp == '\r' || cp == '\n' || cp == 0xA0) {
        if (!t->space) {
            fputc(' ', t->out);
            t->space = true;
        }
        return;
    }
    /* Normalize glyphs the font chain can't draw (curly quotes, em
     * dashes, PDF WinAnsi C1 punctuation...) so converted books
     * never show tofu boxes; renderable text passes through. */
    char rep[8];
    size_t n = picco_textnorm_cp(cp, rep, sizeof(rep));
    if (n == 1 && rep[0] == ' ') {
        if (!t->space) {
            fputc(' ', t->out);
            t->space = true;
        }
        return;
    }
    for (size_t i = 0; i < n; i++) fputc((unsigned char)rep[i], t->out);
    if (n > 0) {
        t->space = false;
        t->newlines = 0;
        t->chars += n;
    }
}

/* One text codepoint, <pre>-aware: inside <pre> line breaks and
 * indent are literal; outside, the flowing collapse in txt_char. */
static void txt_pre_char(txt_t *t, picco_fmt_pre_t *pre, uint32_t cp)
{
    int nspaces = 0;
    switch (picco_fmt_pre_feed(pre, cp, &nspaces)) {
    case PICCO_PRE_NONE:
        return;
    case PICCO_PRE_NEWLINE:
        fputc('\n', t->out);
        t->newlines++;
        t->space = true;
        return;
    case PICCO_PRE_SPACES:
        for (int i = 0; i < nspaces; i++) fputc(' ', t->out);
        if (nspaces > 0) t->space = true;
        return;
    case PICCO_PRE_CHAR:
    default:
        txt_char(t, cp);
        return;
    }
}

static uint32_t decode_entity(const char *p, size_t *consumed)
{
    /* p points at '&' */
    const char *semi = NULL;
    for (int i = 1; i <= 22 && p[i]; ++i) if (p[i] == ';') { semi = p + i; break; }
    if (!semi || !picco_fmt_entity_body_ok(p + 1, (size_t)(semi - p - 1))) {
        /* Not an entity ("Tom & Jerry; ..."): keep the '&', eat nothing. */
        *consumed = 1;
        return '&';
    }
    *consumed = (size_t)(semi - p) + 1;
    if (p[1] == '#') {
        uint32_t v = 0;
        return picco_fmt_numeric_entity(p + 1, (size_t)(semi - p - 1), &v) ? v : '?';
    }
    /* HTML4 named entities (Latin-1, Greek, symbols): EPUBs use
     * &eacute; &mdash; &rsquo; etc. Unknown names stay '?'. */
    static const struct { const char *n; uint32_t c; } tbl[] = {
        {"Aacute", 0xC1}, {"aacute", 0xE1}, {"Acirc", 0xC2}, {"acirc", 0xE2},
        {"acute", 0xB4}, {"AElig", 0xC6}, {"aelig", 0xE6}, {"Agrave", 0xC0},
        {"agrave", 0xE0}, {"alefsym", 0x2135}, {"Alpha", 0x391}, {"alpha", 0x3B1},
        {"amp", 0x26}, {"and", 0x2227}, {"ang", 0x2220}, {"Aring", 0xC5},
        {"aring", 0xE5}, {"asymp", 0x2248}, {"Atilde", 0xC3}, {"atilde", 0xE3},
        {"Auml", 0xC4}, {"auml", 0xE4}, {"bdquo", 0x201E}, {"Beta", 0x392},
        {"beta", 0x3B2}, {"brvbar", 0xA6}, {"bull", 0x2022}, {"cap", 0x2229},
        {"Ccedil", 0xC7}, {"ccedil", 0xE7}, {"cedil", 0xB8}, {"cent", 0xA2},
        {"Chi", 0x3A7}, {"chi", 0x3C7}, {"circ", 0x2C6}, {"clubs", 0x2663},
        {"cong", 0x2245}, {"copy", 0xA9}, {"crarr", 0x21B5}, {"cup", 0x222A},
        {"curren", 0xA4}, {"Dagger", 0x2021}, {"dagger", 0x2020}, {"dArr", 0x21D3},
        {"darr", 0x2193}, {"deg", 0xB0}, {"Delta", 0x394}, {"delta", 0x3B4},
        {"diams", 0x2666}, {"divide", 0xF7}, {"Eacute", 0xC9}, {"eacute", 0xE9},
        {"Ecirc", 0xCA}, {"ecirc", 0xEA}, {"Egrave", 0xC8}, {"egrave", 0xE8},
        {"empty", 0x2205}, {"emsp", 0x2003}, {"ensp", 0x2002}, {"Epsilon", 0x395},
        {"epsilon", 0x3B5}, {"equiv", 0x2261}, {"Eta", 0x397}, {"eta", 0x3B7},
        {"ETH", 0xD0}, {"eth", 0xF0}, {"Euml", 0xCB}, {"euml", 0xEB},
        {"euro", 0x20AC}, {"exist", 0x2203}, {"fnof", 0x192}, {"forall", 0x2200},
        {"frac12", 0xBD}, {"frac14", 0xBC}, {"frac34", 0xBE}, {"frasl", 0x2044},
        {"Gamma", 0x393}, {"gamma", 0x3B3}, {"ge", 0x2265}, {"gt", 0x3E},
        {"hArr", 0x21D4}, {"harr", 0x2194}, {"hearts", 0x2665}, {"hellip", 0x2026},
        {"Iacute", 0xCD}, {"iacute", 0xED}, {"Icirc", 0xCE}, {"icirc", 0xEE},
        {"iexcl", 0xA1}, {"Igrave", 0xCC}, {"igrave", 0xEC}, {"image", 0x2111},
        {"infin", 0x221E}, {"int", 0x222B}, {"Iota", 0x399}, {"iota", 0x3B9},
        {"iquest", 0xBF}, {"isin", 0x2208}, {"Iuml", 0xCF}, {"iuml", 0xEF},
        {"Kappa", 0x39A}, {"kappa", 0x3BA}, {"Lambda", 0x39B}, {"lambda", 0x3BB},
        {"lang", 0x2329}, {"laquo", 0xAB}, {"lArr", 0x21D0}, {"larr", 0x2190},
        {"lceil", 0x2308}, {"ldquo", 0x201C}, {"le", 0x2264}, {"lfloor", 0x230A},
        {"lowast", 0x2217}, {"loz", 0x25CA}, {"lrm", 0x200E}, {"lsaquo", 0x2039},
        {"lsquo", 0x2018}, {"lt", 0x3C}, {"macr", 0xAF}, {"mdash", 0x2014},
        {"micro", 0xB5}, {"middot", 0xB7}, {"minus", 0x2212}, {"Mu", 0x39C},
        {"mu", 0x3BC}, {"nabla", 0x2207}, {"nbsp", 0xA0}, {"ndash", 0x2013},
        {"ne", 0x2260}, {"ni", 0x220B}, {"not", 0xAC}, {"notin", 0x2209},
        {"nsub", 0x2284}, {"Ntilde", 0xD1}, {"ntilde", 0xF1}, {"Nu", 0x39D},
        {"nu", 0x3BD}, {"Oacute", 0xD3}, {"oacute", 0xF3}, {"Ocirc", 0xD4},
        {"ocirc", 0xF4}, {"OElig", 0x152}, {"oelig", 0x153}, {"Ograve", 0xD2},
        {"ograve", 0xF2}, {"oline", 0x203E}, {"Omega", 0x3A9}, {"omega", 0x3C9},
        {"Omicron", 0x39F}, {"omicron", 0x3BF}, {"oplus", 0x2295}, {"or", 0x2228},
        {"ordf", 0xAA}, {"ordm", 0xBA}, {"Oslash", 0xD8}, {"oslash", 0xF8},
        {"Otilde", 0xD5}, {"otilde", 0xF5}, {"otimes", 0x2297}, {"Ouml", 0xD6},
        {"ouml", 0xF6}, {"para", 0xB6}, {"part", 0x2202}, {"permil", 0x2030},
        {"perp", 0x22A5}, {"Phi", 0x3A6}, {"phi", 0x3C6}, {"Pi", 0x3A0},
        {"pi", 0x3C0}, {"piv", 0x3D6}, {"plusmn", 0xB1}, {"pound", 0xA3},
        {"Prime", 0x2033}, {"prime", 0x2032}, {"prod", 0x220F}, {"prop", 0x221D},
        {"Psi", 0x3A8}, {"psi", 0x3C8}, {"quot", 0x22}, {"radic", 0x221A},
        {"rang", 0x232A}, {"raquo", 0xBB}, {"rArr", 0x21D2}, {"rarr", 0x2192},
        {"rceil", 0x2309}, {"rdquo", 0x201D}, {"real", 0x211C}, {"reg", 0xAE},
        {"rfloor", 0x230B}, {"Rho", 0x3A1}, {"rho", 0x3C1}, {"rlm", 0x200F},
        {"rsaquo", 0x203A}, {"rsquo", 0x2019}, {"sbquo", 0x201A}, {"Scaron", 0x160},
        {"scaron", 0x161}, {"sdot", 0x22C5}, {"sect", 0xA7}, {"shy", 0xAD},
        {"Sigma", 0x3A3}, {"sigma", 0x3C3}, {"sigmaf", 0x3C2}, {"sim", 0x223C},
        {"spades", 0x2660}, {"sub", 0x2282}, {"sube", 0x2286}, {"sum", 0x2211},
        {"sup", 0x2283}, {"sup1", 0xB9}, {"sup2", 0xB2}, {"sup3", 0xB3},
        {"supe", 0x2287}, {"szlig", 0xDF}, {"Tau", 0x3A4}, {"tau", 0x3C4},
        {"there4", 0x2234}, {"Theta", 0x398}, {"theta", 0x3B8}, {"thetasym", 0x3D1},
        {"thinsp", 0x2009}, {"THORN", 0xDE}, {"thorn", 0xFE}, {"tilde", 0x2DC},
        {"times", 0xD7}, {"trade", 0x2122}, {"Uacute", 0xDA}, {"uacute", 0xFA},
        {"uArr", 0x21D1}, {"uarr", 0x2191}, {"Ucirc", 0xDB}, {"ucirc", 0xFB},
        {"Ugrave", 0xD9}, {"ugrave", 0xF9}, {"uml", 0xA8}, {"upsih", 0x3D2},
        {"Upsilon", 0x3A5}, {"upsilon", 0x3C5}, {"Uuml", 0xDC}, {"uuml", 0xFC},
        {"weierp", 0x2118}, {"Xi", 0x39E}, {"xi", 0x3BE}, {"Yacute", 0xDD},
        {"yacute", 0xFD}, {"yen", 0xA5}, {"Yuml", 0x178}, {"yuml", 0xFF},
        {"Zeta", 0x396}, {"zeta", 0x3B6}, {"zwj", 0x200D}, {"zwnj", 0x200C},
        {"apos", 0x27},
        /* Common HTML5 names EPUBs use beyond the HTML4 set. */
        {"Tab", 0x09}, {"NewLine", 0x0A}, {"excl", 0x21}, {"num", 0x23},
        {"dollar", 0x24}, {"percnt", 0x25}, {"lpar", 0x28}, {"rpar", 0x29},
        {"ast", 0x2A}, {"plus", 0x2B}, {"comma", 0x2C}, {"period", 0x2E},
        {"sol", 0x2F}, {"colon", 0x3A}, {"semi", 0x3B}, {"equals", 0x3D},
        {"quest", 0x3F}, {"commat", 0x40}, {"lsqb", 0x5B}, {"bsol", 0x5C},
        {"rsqb", 0x5D}, {"Hat", 0x5E}, {"lowbar", 0x5F}, {"grave", 0x60},
        {"lcub", 0x7B}, {"vert", 0x7C}, {"rcub", 0x7D}, {"check", 0x2713},
        {"cross", 0x2717}, {"star", 0x2605}, {"phone", 0x260E},
        {"female", 0x2640}, {"male", 0x2642}, {"sung", 0x266A},
        /* HTML5/MathML space names: past the old 10-char body cap
         * these leaked literally ("&ZeroWidthSpace;") or, when in
         * cap but unknown ("&ThickSpace;"), became '?'. */
        {"ThickSpace", 0x205F}, {"ThinSpace", 0x2009},
        {"VeryThinSpace", 0x2009}, {"MediumSpace", 0x205F},
        {"ZeroWidthSpace", 0x200B}, {"NonBreakingSpace", 0xA0},
        {"NegativeThinSpace", 0x200B}, {"NegativeMediumSpace", 0x200B},
        {"NegativeThickSpace", 0x200B}, {"NegativeVeryThinSpace", 0x200B},
        {"HairSpace", 0x200A},
        {"PunctuationSpace", 0x2008}, {"FigureSpace", 0x2007},
        {"SixPerEmSpace", 0x2006}, {"FourPerEmSpace", 0x2005},
        {"ThreePerEmSpace", 0x2004},
        /* Short HTML5 names some EPUB producers emit; textnorm
         * already maps every codepoint here (spaces, .../-). */
        {"hairsp", 0x200A}, {"puncsp", 0x2008}, {"numsp", 0x2007},
        {"mldr", 0x2026}, {"hyphen", 0x2010}, {"dash", 0x2010},
        {"horbar", 0x2015}, {"nldr", 0x2025}, {"midast", 0x2A},
        /* Invisible MathML operators / word joiner / fj ligature:
         * unknown, these became '?' mid-formula; textnorm drops
         * 2060-2063 and expands FB03 to "ffi". */
        {"NoBreak", 0x2060}, {"ApplyFunction", 0x2061}, {"af", 0x2061},
        {"InvisibleTimes", 0x2062}, {"it", 0x2062},
        {"InvisibleComma", 0x2063}, {"ic", 0x2063}, {"fjlig", 0xFB03},
        {"InvisibleSeparator", 0x2063},
        /* Long curly-quote names some producers emit instead of
         * &lsquo;/&ldquo;: past the old caps these leaked literally
         * ("&CloseCurlyDoubleQuote;") into book text. */
        {"OpenCurlyQuote", 0x2018}, {"CloseCurlyQuote", 0x2019},
        {"OpenCurlyDoubleQuote", 0x201C}, {"CloseCurlyDoubleQuote", 0x201D},
    };
    for (size_t i = 0; i < sizeof(tbl) / sizeof(tbl[0]); ++i) {
        size_t nl = strlen(tbl[i].n);
        if ((size_t)(semi - p - 1) == nl && strncmp(p + 1, tbl[i].n, nl) == 0) return tbl[i].c;
    }
    return '?';
}

/* Attribute present at all (hidden, hidden="", hidden="hidden"):
 * tag_attr only sees name=value. Quoted values skipped like there. */
static bool tag_attr_present(const char *tag, const char *end,
                             const char *name)
{
    size_t nl = strlen(name);
    for (const char *p = tag; p + nl <= end; ++p) {
        if (*p == '"' || *p == '\'') {
            const char *b = p;
            while (b > tag && isspace((unsigned char)b[-1])) b--;
            if (b > tag && b[-1] == '=') {
                char quote = *p++;
                while (p < end && *p != quote) p++;
                if (p >= end) break;
            }
            continue;
        }
        if (strncasecmp(p, name, nl) != 0) continue;
        if (p == tag || !isspace((unsigned char)p[-1])) continue;
        const char *q = p + nl;
        if (q >= end || isspace((unsigned char)*q) || *q == '=' ||
            *q == '/' || *q == '>')
            return true;
    }
    return false;
}

/* Whitespace-separated token in an attribute value (epub:type and
 * role carry token lists), case-insensitive. */
static bool attr_token(const char *value, const char *token)
{
    size_t tl = strlen(token);
    for (const char *p = value; *p;) {
        while (*p && isspace((unsigned char)*p)) p++;
        const char *s = p;
        while (*p && !isspace((unsigned char)*p)) p++;
        if ((size_t)(p - s) == tl && strncasecmp(s, token, tl) == 0)
            return true;
    }
    return false;
}

/* Inline style that removes the element from the page:
 * display:none / visibility:hidden, spacing and !important
 * tolerated. Class-based hiding is NOT read: sr-only /
 * visually-hidden text is written for text readers like this one
 * and must stay. */
static bool style_hides(const char *style)
{
    for (const char *decl = style; *decl;) {
        const char *semi = strchr(decl, ';');
        const char *de = semi ? semi : decl + strlen(decl);
        const char *colon = memchr(decl, ':', (size_t)(de - decl));
        if (colon) {
            const char *ps = decl, *pe = colon;
            while (ps < pe && isspace((unsigned char)*ps)) ps++;
            while (pe > ps && isspace((unsigned char)pe[-1])) pe--;
            const char *vs = colon + 1, *ve = de;
            while (vs < ve && isspace((unsigned char)*vs)) vs++;
            while (ve > vs && isspace((unsigned char)ve[-1])) ve--;
            if (ve - vs >= 10 &&
                strncasecmp(ve - 10, "!important", 10) == 0) {
                ve -= 10;
                while (ve > vs && isspace((unsigned char)ve[-1])) ve--;
            }
            size_t pl = (size_t)(pe - ps), vl = (size_t)(ve - vs);
            if ((pl == 7 && strncasecmp(ps, "display", 7) == 0 &&
                 vl == 4 && strncasecmp(vs, "none", 4) == 0) ||
                (pl == 10 && strncasecmp(ps, "visibility", 10) == 0 &&
                 vl == 6 && strncasecmp(vs, "hidden", 6) == 0))
                return true;
        }
        if (!semi) break;
        decl = semi + 1;
    }
    return false;
}

/* Element the producer hid from the page: hidden attribute,
 * display:none / visibility:hidden, aria-hidden="true". It used
 * to leak into the book (hidden heading duplicating the visible
 * one, display:none page number mid-sentence, aria-hidden drop
 * cap doubling the sr-only word). Print page-break markers skip
 * the same way: epub:type="pagebreak" / role="doc-pagebreak"
 * spans carry the print page number as text, and Project
 * Gutenberg's class="pagenum">[Pg 13]</span> is the same marker
 * by another name — neither is prose. (That one class token is
 * read for what it names, not as class-based hiding.) Footnote/
 * endnote asides are exempt: hidden there means popup-only, and
 * inline is the only way Harry can read them. */
static bool tag_is_hidden(const char *tag, const char *end)
{
    char v[256];
    if (tag_attr(tag, end, "epub:type", v, sizeof(v))) {
        if (attr_token(v, "footnote") || attr_token(v, "endnote"))
            return false;
        if (attr_token(v, "pagebreak")) return true;
    }
    if (tag_attr(tag, end, "role", v, sizeof(v))) {
        if (attr_token(v, "doc-footnote") ||
            attr_token(v, "doc-endnote"))
            return false;
        if (attr_token(v, "doc-pagebreak")) return true;
    }
    if (tag_attr(tag, end, "class", v, sizeof(v)) &&
        attr_token(v, "pagenum"))
        return true;
    if (tag_attr_present(tag, end, "hidden")) return true;
    if (tag_attr(tag, end, "aria-hidden", v, sizeof(v)) &&
        attr_token(v, "true"))
        return true;
    if (tag_attr(tag, end, "style", v, sizeof(v)) && style_hides(v))
        return true;
    return false;
}

static bool tag_is_void(const char *name)
{
    static const char *voids[] = {
        "area", "base", "br", "col", "embed", "hr", "img", "image",
        "input", "link", "meta", "param", "source", "track", "wbr",
    };
    for (size_t i = 0; i < sizeof(voids) / sizeof(voids[0]); i++)
        if (strcasecmp(name, voids[i]) == 0) return true;
    return false;
}

/* Ordered-list marker for <ol type>: decimal, alpha (a/A), or
 * roman (i/I) like a browser; out-of-range values (alpha/roman
 * past their range, negatives) fall back to decimal. */
static void list_marker(char *out, size_t cap, char type, long v)
{
    if ((type == 'a' || type == 'A') && v >= 1 && v <= 26 * 27) {
        /* CSS lower-alpha: a..z, aa..az, ba... (bijective base-26) */
        char tmp[8];
        int n = 0;
        long x = v;
        while (x > 0 && n < (int)sizeof(tmp)) {
            x--;
            tmp[n++] = (char)((type == 'A' ? 'A' : 'a') + (x % 26));
            x /= 26;
        }
        size_t o = 0;
        while (n > 0 && o + 1 < cap) out[o++] = tmp[--n];
        out[o] = '\0';
        return;
    }
    if ((type == 'i' || type == 'I') && v >= 1 && v <= 3999) {
        static const struct { int v; const char *s; } rn[] = {
            {1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"},
            {100, "c"}, {90, "xc"}, {50, "l"}, {40, "xl"},
            {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"},
        };
        size_t o = 0;
        long x = v;
        for (size_t i = 0; i < sizeof(rn) / sizeof(rn[0]); i++)
            while (x >= rn[i].v) {
                x -= rn[i].v;
                for (const char *s = rn[i].s; *s && o + 1 < cap; s++)
                    out[o++] = (char)(type == 'I' ? *s - 'a' + 'A' : *s);
            }
        out[o] = '\0';
        return;
    }
    snprintf(out, cap, "%ld", v);
}

/* Integer attribute (ol start / li value); false when absent or
 * not a plain integer, so a junk value keeps the running counter. */
static bool tag_attr_long(const char *tag, const char *end,
                          const char *name, long *out)
{
    char v[32];
    if (!tag_attr(tag, end, name, v, sizeof(v))) return false;
    char *e = NULL;
    long x = strtol(v, &e, 10);
    if (e == v) return false;
    while (*e == ' ' || *e == '\t') e++;
    if (*e) return false;
    *out = x;
    return true;
}

/* Direct <li> count of the list whose open tag ends at p, for
 * <ol reversed> without start: a browser counts down from the
 * number of items, which the streaming pass cannot know yet. */
static long count_list_items(const char *p)
{
    long count = 0;
    int depth = 1;
    for (unsigned iter = 0; *p && iter < 100000; iter++) {
        const char *lt = strchr(p, '<');
        if (!lt) break;
        const char *end = tag_end(lt);
        if (!end) break;
        const char *n = lt + 1;
        bool closing = (*n == '/');
        if (closing) n++;
        char name[16];
        size_t i = 0;
        while (n < end && (isalnum((unsigned char)*n) || *n == ':')) {
            if (*n == ':') { i = 0; n++; continue; }
            if (i < sizeof(name) - 1) name[i++] = *n;
            n++;
        }
        name[i] = '\0';
        bool self_closing = end > lt && end[-1] == '/';
        bool is_list = strcasecmp(name, "ol") == 0 ||
                       strcasecmp(name, "ul") == 0 ||
                       strcasecmp(name, "menu") == 0 ||
                       strcasecmp(name, "dir") == 0;
        if (is_list && !self_closing) {
            depth += closing ? -1 : 1;
            if (depth == 0) break;
        } else if (!closing && depth == 1 &&
                   strcasecmp(name, "li") == 0) {
            count++;
        }
        p = end + 1;
    }
    return count;
}

static void html_to_text(const char *html, txt_t *t)
{
    const char *p = html;
    /* Skip anything before <body> if present. */
    const char *body = find_tag(html, "body");
    if (body) p = body;
    picco_fmt_pre_t pre = {0};
    /* Hidden-element skip stack: names of open elements inside (and
     * including) a hidden element; text emits only when empty.
     * Overflow counts deeper nesting than the stack holds. */
    char skip[16][16];
    int skip_n = 0, skip_over = 0;
    int q_depth = 0;   /* <q> nesting: outer ", inner ' like a browser */
    /* List stack: markers are CSS-generated, so without them
     * ordered steps lose their numbers and bullets vanish.
     * Overflow counts lists nested deeper than the stack holds;
     * their items still get a plain bullet. */
    struct { bool ordered; char type; long next; int step; } lists[8];
    int list_n = 0, list_over = 0;
    /* Table rows: cells of one row join with " | " on one line
     * instead of each landing on its own line with the row
     * pairing lost. Stack holds the cell count per open row
     * (nested tables); overflow rows still separate cells. */
    int row_cells[4];
    int row_n = 0, row_over = 0, row_over_cells = 0;

    unsigned iter = 0;
    while (*p) {
        if ((++iter & 0xFFF) == 0 && txt_expired(t)) return;
        if (*p == '<') {
            if (strncmp(p, "<![CDATA[", 9) == 0) {
                /* CDATA text is book text, not markup: emit it raw
                 * instead of leaking "]]>" and eating to the first '>'. */
                const char *ce = strstr(p + 9, "]]>");
                const char *stop = ce ? ce : p + strlen(p);
                for (const char *a = p + 9; !skip_n && !skip_over &&
                     a < stop;) {
                    uint32_t cp;
                    size_t used = picco_textnorm_decode(a, (size_t)(stop - a) < 4 ? (size_t)(stop - a) : 4, &cp);
                    txt_pre_char(t, &pre, cp);
                    a += used ? used : 1;
                }
                p = ce ? ce + 3 : stop;
                continue;
            }
            const char *end = tag_end(p);
            if (!end) break;
            const char *n = p + 1;
            bool closing = (*n == '/');
            if (closing) n++;
            char name[16];
            size_t i = 0;
            while (n < end && (isalnum((unsigned char)*n) || *n == ':')) {
                if (*n == ':') { i = 0; n++; continue; }   /* svg:image -> image */
                if (i < sizeof(name) - 1) name[i++] = *n;
                n++;
            }
            name[i] = '\0';

            /* Self-closing <script src="x.js"/> / <style/> (valid XHTML)
             * has no close tag to find; scanning for one would eat the
             * rest of the chapter. */
            if (!closing && !(end > p && end[-1] == '/') &&
                (strcasecmp(name, "script") == 0 || strcasecmp(name, "style") == 0)) {
                char close_tag[24];   /* "</" + name[15] + NUL, no truncation warning */
                snprintf(close_tag, sizeof(close_tag), "</%s", name);
                const char *c = ci_find(end, close_tag);
                if (!c) break;
                const char *ce = strchr(c, '>');
                p = ce ? ce + 1 : c + strlen(c);
                continue;
            }
            if (p[1] == '!' || p[1] == '?') { /* comment / doctype */
                if (strncmp(p, "<!--", 4) == 0) {
                    const char *ce = strstr(p, "-->");
                    p = ce ? ce + 3 : end + 1;
                    continue;
                }
            }
            /* Hidden element (or anything nested in one): no text,
             * no alt, no block breaks. Track nesting by name so a
             * nested same-tag close cannot end the skip early. */
            {
                bool self_closing = end > p && end[-1] == '/';
                if (skip_n || skip_over) {
                    if (closing) {
                        if (skip_over) skip_over--;
                        else
                            for (int i = skip_n - 1; i >= 0; i--)
                                if (strcasecmp(skip[i], name) == 0) {
                                    skip_n = i;
                                    break;
                                }
                    } else if (!self_closing && !tag_is_void(name) &&
                               name[0]) {
                        if (skip_n < 16)
                            strlcpy(skip[skip_n++], name,
                                    sizeof(skip[0]));
                        else
                            skip_over++;
                    }
                    p = end + 1;
                    continue;
                }
                /* Annotation (ruby rt/rp/rtc, MathML annotation/
                 * annotation-xml -- the name parser stops at the
                 * hyphen, so the latter arrives as "annotation")
                 * skips like hidden: it duplicates the base/formula
                 * beside it, not book text. <template> content
                 * is inert until script clones it (this reader
                 * runs no script), so it is not book text either.
                 * <datalist> options are an input's suggestion
                 * list, never rendered as page text. */
                if (!closing && name[0] &&
                    (tag_is_hidden(p, end) ||
                     picco_fmt_is_annotation_tag(name) ||
                     strcasecmp(name, "template") == 0 ||
                     strcasecmp(name, "datalist") == 0)) {
                    if (!self_closing && !tag_is_void(name))
                        strlcpy(skip[skip_n++], name, sizeof(skip[0]));
                    p = end + 1;
                    continue;
                }
            }
            if (!closing && t->zip && (strcasecmp(name, "img") == 0 || strcasecmp(name, "image") == 0)) {
                char src[256];
                bool have_src = tag_attr(p, end, "src", src, sizeof(src)) ||
                                tag_attr(p, end, "xlink:href", src, sizeof(src)) ||
                                tag_attr(p, end, "href", src, sizeof(src));
                if (!have_src) {
                    /* EPUB3 srcset-only <img>: pick the candidate
                     * covering the picture width from the value
                     * range (no whole-value copy to overflow). */
                    const char *ss;
                    size_t ss_len;
                    if (tag_attr_range(p, end, "srcset", &ss, &ss_len) &&
                        picco_fmt_srcset_pick(ss, ss_len, PICTURE_MAX_W,
                                              src, sizeof(src))) {
                        picco_fmt_attr_unescape(src);
                        have_src = true;
                    }
                }
                {
                    if (!have_src || !epub_picture(t, src)) {
                        if (t->picture_oom) { /* chapter discarded; no alt baked */ }
                        else {
                        /* GIF/SVG/progressive/ornament: the alt text is
                         * all Harry gets of this picture, don't drop it. */
                        char alt[160];
                        if (tag_attr(p, end, "alt", alt, sizeof(alt)) && alt[0] &&
                            strcasecmp(alt, "image") != 0 && strcasecmp(alt, "img") != 0 &&
                            strcasecmp(alt, "picture") != 0 && strcasecmp(alt, "photo") != 0) {
                            txt_char(t, ' ');
                            txt_char(t, '[');
                            for (const char *a = alt; *a;) {
                                /* Named entities decode like body
                                 * text: tag_attr only unescapes the
                                 * XML five, so "caf&eacute;" printed
                                 * literally. */
                                if (*a == '&') {
                                    size_t used;
                                    txt_char(t, decode_entity(a, &used));
                                    a += used;
                                    continue;
                                }
                                uint32_t cp;
                                size_t used = picco_textnorm_decode(a, strnlen(a, 4), &cp);
                                txt_char(t, cp);
                                a += used ? used : 1;
                            }
                            txt_char(t, ']');
                            txt_char(t, ' ');
                        }
                        }
                    }
                }
            }
            /* <q> quotation marks are CSS-generated in a browser;
             * without them dialogue loses its quotes entirely. */
            if (strcasecmp(name, "q") == 0) {
                if (closing) {
                    if (q_depth > 0) {
                        q_depth--;
                        txt_char(t, q_depth ? '\'' : '"');
                    }
                } else if (!(end > p && end[-1] == '/')) {
                    txt_char(t, q_depth ? '\'' : '"');
                    q_depth++;
                }
            }
            if (strcasecmp(name, "pre") == 0) {
                if (closing) {
                    if (picco_fmt_pre_close(&pre)) txt_newline(t, 1);
                } else if (!(end > p && end[-1] == '/')) {   /* not <pre/> */
                    txt_newline(t, 1);
                    picco_fmt_pre_open(&pre);
                }
            }
            /* Lists: push/pop the counter stack and emit the
             * CSS-generated marker on <li>. <menu>/<dir> are
             * unordered lists by another name. */
            {
                bool is_ol = strcasecmp(name, "ol") == 0;
                bool is_ul = strcasecmp(name, "ul") == 0 ||
                             strcasecmp(name, "menu") == 0 ||
                             strcasecmp(name, "dir") == 0;
                bool self_closing = end > p && end[-1] == '/';
                if ((is_ol || is_ul) && !self_closing) {
                    if (closing) {
                        if (list_over > 0) list_over--;
                        else
                            for (int i = list_n - 1; i >= 0; i--)
                                if (lists[i].ordered == is_ol) {
                                    list_n = i;
                                    break;
                                }
                    } else if (list_n < 8) {
                        lists[list_n].ordered = is_ol;
                        lists[list_n].type = '1';
                        lists[list_n].next = 1;
                        lists[list_n].step = 1;
                        if (is_ol) {
                            char tv[8];
                            if (tag_attr(p, end, "type", tv, sizeof(tv)) &&
                                tv[0] && !tv[1] &&
                                strchr("1aAiI", tv[0]))
                                lists[list_n].type = tv[0];
                            long start;
                            bool have_start =
                                tag_attr_long(p, end, "start", &start);
                            if (have_start)
                                lists[list_n].next = start;
                            if (tag_attr_present(p, end, "reversed")) {
                                lists[list_n].step = -1;
                                if (!have_start) {
                                    long n = count_list_items(end + 1);
                                    if (n > 0) lists[list_n].next = n;
                                }
                            }
                        }
                        list_n++;
                    } else {
                        list_over++;
                    }
                } else if (!closing && !self_closing &&
                           strcasecmp(name, "li") == 0) {
                    txt_newline(t, 1);
                    int depth = list_n + list_over;
                    for (int i = 1; i < depth && i < 8; i++) {
                        fputc(' ', t->out);
                        fputc(' ', t->out);
                    }
                    if (depth > 1) t->space = false;
                    if (list_n > 0 && !list_over &&
                        lists[list_n - 1].ordered) {
                        long value;
                        if (tag_attr_long(p, end, "value", &value))
                            lists[list_n - 1].next = value;
                        char marker[24];
                        list_marker(marker, sizeof(marker),
                                    lists[list_n - 1].type,
                                    lists[list_n - 1].next);
                        lists[list_n - 1].next += lists[list_n - 1].step;
                        for (const char *m = marker; *m; m++)
                            txt_char(t, (unsigned char)*m);
                        txt_char(t, '.');
                    } else {
                        txt_char(t, '-');
                    }
                    txt_char(t, ' ');
                }
            }
            /* Table rows/cells: <tr> breaks the line, cells after
             * the first join with " | " (empty cells keep their
             * slot). Orphan cells outside a row keep the plain
             * block break below. */
            bool in_row = row_n > 0 || row_over > 0;
            bool is_cell = strcasecmp(name, "td") == 0 ||
                           strcasecmp(name, "th") == 0;
            if (strcasecmp(name, "tr") == 0) {
                txt_newline(t, 1);
                if (closing) {
                    if (row_over > 0) row_over--;
                    else if (row_n > 0) row_n--;
                } else if (!(end > p && end[-1] == '/')) {
                    if (row_n < 4) row_cells[row_n++] = 0;
                    else { row_over++; row_over_cells = 0; }
                }
            } else if (is_cell && in_row && !closing) {
                int cells = row_over > 0 ? row_over_cells++
                                         : row_cells[row_n - 1]++;
                if (cells > 0) {
                    txt_char(t, ' ');
                    txt_char(t, '|');
                    txt_char(t, ' ');
                }
            }
            /* Opening <li> already broke the line for its marker;
             * the block break would strand the marker alone. Row
             * and in-row cell tags already handled above. */
            if (picco_fmt_is_block_tag(name) &&
                (closing || strcasecmp(name, "li") != 0) &&
                strcasecmp(name, "tr") != 0 &&
                !(is_cell && in_row))
                txt_newline(t, picco_fmt_block_newlines(name, closing, t->newlines));
            p = end + 1;
        } else if (skip_n || skip_over) {
            p++;   /* text inside a hidden element */
        } else if (*p == '&') {
            size_t used;
            uint32_t cp = decode_entity(p, &used);
            txt_pre_char(t, &pre, cp);
            p += used;
        } else {
            /* Decode one character (UTF-8, or a lone CP1252/Latin-1
             * byte from a mislabelled chapter) through txt_char, so
             * normalization applies to raw text too, not just entities. */
            uint32_t cp;
            size_t used = picco_textnorm_decode(p, strnlen(p, 4), &cp);
            txt_pre_char(t, &pre, cp);
            p += used ? used : 1;
        }
    }
}

/* EPUB XML may be UTF-16 (the spec allows UTF-8 or UTF-16): a
 * UTF-16 container/OPF/chapter parsed as bytes found no tags at
 * all and the book was refused. Transcode to UTF-8 in place of the
 * extracted buffer (caller frees the result either way). Returns
 * buf unchanged when it is not UTF-16, NULL on OOM. */
static uint8_t *xml_to_utf8(uint8_t *buf, size_t len)
{
    if (!buf || len < 4) return buf;
    bool le;
    size_t start = 0;
    if (buf[0] == 0xFF && buf[1] == 0xFE) { le = true; start = 2; }
    else if (buf[0] == 0xFE && buf[1] == 0xFF) { le = false; start = 2; }
    else if (buf[0] == '<' && buf[1] == 0 && buf[2] != 0 && buf[3] == 0) le = true;
    else if (buf[0] == 0 && buf[1] == '<' && buf[2] == 0 && buf[3] != 0) le = false;
    else return buf;
    /* UTF-8 output is at most 3 bytes per UTF-16 unit (surrogate
     * pairs: 4 bytes per 2 units), plus NUL. */
    uint8_t *out = (uint8_t *)heap_caps_malloc(len / 2 * 3 + 4,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!out) { free(buf); return NULL; }
    size_t o = 0;
    for (size_t i = start; i + 1 < len; i += 2) {
        uint32_t cp = le ? (uint32_t)(buf[i] | (buf[i + 1] << 8))
                         : (uint32_t)((buf[i] << 8) | buf[i + 1]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 3 < len) {
            uint32_t lo = le ? (uint32_t)(buf[i + 2] | (buf[i + 3] << 8))
                             : (uint32_t)((buf[i + 2] << 8) | buf[i + 3]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            } else cp = '?';
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) cp = '?';
        if (cp == 0) cp = ' ';   /* embedded NUL would end the parse */
        if (cp < 0x80) out[o++] = (uint8_t)cp;
        else if (cp < 0x800) {
            out[o++] = (uint8_t)(0xC0 | (cp >> 6));
            out[o++] = (uint8_t)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out[o++] = (uint8_t)(0xE0 | (cp >> 12));
            out[o++] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F));
            out[o++] = (uint8_t)(0x80 | (cp & 0x3F));
        } else {
            out[o++] = (uint8_t)(0xF0 | (cp >> 18));
            out[o++] = (uint8_t)(0x80 | ((cp >> 12) & 0x3F));
            out[o++] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F));
            out[o++] = (uint8_t)(0x80 | (cp & 0x3F));
        }
    }
    out[o] = '\0';
    free(buf);
    return out;
}

/* ─── EPUB ───────────────────────────────────────────────────────────────── */

typedef struct {
    char id[128];    /* generated ids past 47 chars dropped the chapter silently */
    char href[256];
    char type[24];
} manifest_t;

#define EPUB_MAX_ITEMS 2000   /* illustrated/manga EPUBs: PSRAM, ~416 KB worst case */

static void path_dir(const char *path, char *out, size_t cap)
{
    const char *slash = strrchr(path, '/');
    size_t n = slash ? (size_t)(slash - path + 1) : 0;
    if (n >= cap) n = cap - 1;
    memcpy(out, path, n);
    out[n] = '\0';
}

static void join_path(const char *dir, const char *href, char *out, size_t cap)
{
    /* Only the href is a URL: strip its fragment/query and
     * percent-decode it. The dir is an already-decoded literal
     * archive path -- fragment-stripping or re-decoding it lost
     * every chapter of a book whose OPF folder is literally
     * "Vol #1" or "Text%20notes". A root-relative href
     * ("/OEBPS/ch1.xhtml") ignores the folder. */
    char rel[512];
    snprintf(rel, sizeof(rel), "%.511s", href);
    char *hash = strpbrk(rel, "#?");
    if (hash) *hash = '\0';
    /* Decode in place: it only shrinks, so the write index never
     * passes the read index (and the stack frame stays one buffer). */
    char *dec = rel;
    size_t o = 0;
    for (size_t i = 0; rel[i]; ++i) {
        if (rel[i] == '%' && isxdigit((unsigned char)rel[i + 1]) && isxdigit((unsigned char)rel[i + 2])) {
            char hx[3] = {rel[i + 1], rel[i + 2], 0};
            char d = (char)strtol(hx, NULL, 16);
            /* %00 must not truncate the path; %5C is a Windows
             * separator, and entry names normalize '\\' to '/'. */
            dec[o++] = !d ? '_' : d == '\\' ? '/' : d;
            i += 2;
        } else {
            /* Windows-style href ("Text\ch1.xhtml") must match the
             * normalized entry name, like picco_zip_name_normalize. */
            dec[o++] = rel[i] == '\\' ? '/' : rel[i];
        }
    }
    dec[o] = '\0';
    if (dec[0] == '/') {
        strlcpy(out, dec + 1, cap);
    } else {
        strlcpy(out, dir, cap);
        strlcat(out, dec, cap);
    }
    /* Collapse "." and ".." segments properly (OEBPS/pkg/../text -> OEBPS/text). */
    char norm[512];
    size_t no = 0;
    norm[0] = '\0';
    for (char *seg = out, *next; seg && *seg; seg = next) {
        next = strchr(seg, '/');
        size_t sl = next ? (size_t)(next - seg) : strlen(seg);
        if (next) next++;
        if (sl == 0 || (sl == 1 && seg[0] == '.')) continue;
        if (sl == 2 && seg[0] == '.' && seg[1] == '.') {
            while (no > 0 && norm[no - 1] != '/') no--;
            if (no > 0) no--;
            norm[no] = '\0';
            continue;
        }
        if (no + sl + 2 >= sizeof(norm)) break;
        if (no) norm[no++] = '/';
        memcpy(norm + no, seg, sl);
        no += sl;
        norm[no] = '\0';
    }
    strlcpy(out, norm, cap);
}

static esp_err_t pdf_to_text(const char *src, const char *dst,
                             bool *truncated);

/* ─── Progressive EPUB conversion ──────────────────────────────────────────
 * Harry 2026-12-21: a book opens on its first/current chapter and the
 * rest converts in the background; resuming halfway never reconverts
 * earlier chapters. Each spine item converts into a staging file and
 * is appended to <cache>.prog only whole, then committed by a state
 * line appended to <cache>.meta (picco_epub_prog.h). <cache>.txt is
 * renamed into place only at completion, preserving the invariant
 * that an existing .txt cache is the whole book. Switching away sets
 * *stop: the staged chapter is discarded, committed chapters stay,
 * and the next open resumes from next_spine. */

typedef struct {
    picco_zip_t z;
    uint8_t *opf;
    manifest_t *man;
    int mcount;
    bool manifest_capped;
    int spine_total;
    bool spine_all_nonlinear;   /* every itemref linear="no": producer bug, read them anyway */
    const char *spine_cursor;   /* itemref tag at cursor_idx */
    int cursor_idx;
    char opf_dir[256];
    char dst[96];       /* <cache>.txt: complete book only */
    char prog[112];     /* <cache>.txt.prog: converted prefix */
    char meta[112];     /* <cache>.txt.meta: state journal */
    char staging[112];  /* <cache>.txt.chap: one chapter being converted */
    char img_base[64];  /* picture prefix, from dst so IMG lines survive rename */
    picco_epub_prog_t st;
    const char *src;
} epub_sess_t;

static void epub_cache_paths(const char *src, char *dst, size_t dst_cap,
                             char *prog, size_t prog_cap,
                             char *meta, size_t meta_cap,
                             char *staging, size_t staging_cap)
{
    struct stat st;
    size_t size = 0;
    long mtime = 0;
    if (stat(src, &st) == 0) {
        size = (size_t)st.st_size;
        mtime = (long)st.st_mtime;
    }
    cache_path_for(src, size, mtime, dst, dst_cap);
    if (prog) { strlcpy(prog, dst, prog_cap); strlcat(prog, ".prog", prog_cap); }
    if (meta) { strlcpy(meta, dst, meta_cap); strlcat(meta, ".meta", meta_cap); }
    if (staging) { strlcpy(staging, dst, staging_cap); strlcat(staging, ".chap", staging_cap); }
}

/* dst is the complete-cache path: a cap finalize records its
 * truncation only in the <dst>.trunc sidecar, never in the meta
 * state, so every info path must consult it (picco_fmt_prog_info
 * did; open/background paths did not, and a cap-truncated book
 * paged to its end marked itself finished). */
static void epub_info_fill(const picco_epub_prog_t *st, bool complete,
                           const char *dst, picco_fmt_prog_info_t *info)
{
    if (!info) return;
    memset(info, 0, sizeof(*info));
    info->complete = complete;
    info->partial = !complete;
    info->stalled = !complete && st &&
                    st->attempts >= PICCO_EPUB_PROG_MAX_ATTEMPTS &&
                    st->next_spine < st->spine_total;
    info->converted_bytes = st ? st->bytes : 0;
    info->est_total = st ? picco_epub_prog_est_total(st) : 0;
    if (complete) info->est_total = info->converted_bytes;
    bool trunc_sidecar = false;
    if (complete && dst) {
        char tp[112];
        snprintf(tp, sizeof(tp), "%s.trunc", dst);
        struct stat ts;
        trunc_sidecar = stat(tp, &ts) == 0;
    }
    info->truncated = picco_epub_prog_truncated(st, complete,
                                                trunc_sidecar);
    info->spine_done = st ? st->next_spine : 0;
    info->spine_total = st ? st->spine_total : 0;
}

/* Read the meta journal: last valid state line wins, chapter marks
 * collected in order. False when no valid state line exists. */
static bool epub_meta_load(const char *meta, picco_epub_prog_t *st,
                           uint32_t *chaps, int chap_cap, int *chap_n)
{
    if (chap_n) *chap_n = 0;
    FILE *f = fopen(meta, "rb");
    if (!f) return false;
    bool have = false;
    int n = 0;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        picco_epub_prog_t parsed;
        uint32_t off;
        if (picco_epub_prog_parse(line, &parsed)) {
            *st = parsed;
            have = true;
        } else if (picco_epub_prog_parse_chap(line, &off)) {
            if (chaps && n < chap_cap &&
                (n == 0 || off > chaps[n - 1]))
                chaps[n++] = off;
        }
        /* Anything else (torn tail, junk) is ignored: the previous
         * valid state stands and one chapter reconverts. */
    }
    fclose(f);
    if (have && chaps) {
        /* A mark at/past the committed bytes belongs to a chapter
         * whose state line never landed: drop it and any after. */
        while (n > 0 && chaps[n - 1] >= st->bytes) n--;
    }
    if (chap_n) *chap_n = n;
    return have;
}

/* Append the chapter mark (when chap_offset >= 0) and state line in
 * one write: crash between the .prog append and here rolls back one
 * chapter, whose bytes the reconversion overwrites. */
static bool epub_meta_append(const char *meta, const picco_epub_prog_t *st,
                             long chap_offset)
{
    char buf[384];
    int n = 0;
    if (chap_offset >= 0)
        n = snprintf(buf, sizeof(buf), "C %ld\n", chap_offset);
    int m = picco_epub_prog_format(st, buf + n, sizeof(buf) - (size_t)n);
    if (m <= 0) return false;
    n += m;
    FILE *f = fopen(meta, "ab");
    if (!f) return false;
    bool ok = fwrite(buf, 1, (size_t)n, f) == (size_t)n;
    if (fclose(f) != 0) ok = false;
    if (!ok) ESP_LOGW(TAG, "EPUB meta append failed for %s", meta);
    return ok;
}

/* Existing partial state, validated against the .prog file. A meta
 * without its prog (or vice versa), or a prog shorter than the
 * committed bytes, is corrupt: discard both and start fresh rather
 * than serve a torn book. */
static bool epub_partial_load(epub_sess_t *s)
{
    picco_epub_prog_t st;
    memset(&st, 0, sizeof(st));
    bool have_meta = epub_meta_load(s->meta, &st, NULL, 0, NULL);
    struct stat pst;
    bool have_prog = stat(s->prog, &pst) == 0 && S_ISREG(pst.st_mode);
    if (have_meta && (st.bytes == 0 || (have_prog && pst.st_size >= (long)st.bytes))) {
        s->st = st;
        return st.bytes > 0 || st.next_spine > 0;
    }
    if (have_meta || have_prog) {
        ESP_LOGW(TAG, "EPUB %s: discarding corrupt partial cache", s->src);
        remove(s->prog);
        remove(s->meta);
    }
    memset(&s->st, 0, sizeof(s->st));
    return false;
}

static void epub_sess_close(epub_sess_t *s)
{
    if (!s) return;
    free(s->opf);
    free(s->man);
    picco_zip_close(&s->z);
    free(s);
}

/* Zip, DRM check, container, OPF, manifest, spine count. */
static esp_err_t epub_sess_open(epub_sess_t *s)
{
    esp_err_t err = picco_zip_open(&s->z, s->src);
    if (err != ESP_OK) return err;
    err = ESP_FAIL;
    uint8_t *container = NULL;

    int ei = picco_zip_find(&s->z, "META-INF/encryption.xml");
    if (ei >= 0) {
        /* Font obfuscation also writes encryption.xml but leaves the
         * text readable; only real content encryption is DRM. */
        size_t enc_len = 0;
        uint8_t *enc = picco_zip_extract(&s->z, ei, &enc_len);
        enc = xml_to_utf8(enc, enc_len);
        bool font_only = enc && picco_fmt_encryption_font_only((const char *)enc);
        free(enc);
        if (!font_only) {
            ESP_LOGW(TAG, "EPUB %s: DRM/encrypted, cannot open", s->src);
            goto done;
        }
    }
    int ci = picco_zip_find(&s->z, "META-INF/container.xml");
    if (ci < 0) { ESP_LOGW(TAG, "EPUB %s: no META-INF/container.xml", s->src); goto done; }
    size_t container_len = 0;
    container = picco_zip_extract(&s->z, ci, &container_len);
    container = xml_to_utf8(container, container_len);
    if (!container) { ESP_LOGW(TAG, "EPUB %s: container.xml didn't unpack", s->src); goto done; }

    char opf_path[256] = {0};
    if (!epub_rootfile_path((const char *)container, opf_path, sizeof(opf_path)))
        { ESP_LOGW(TAG, "EPUB %s: no <rootfile full-path> in container.xml", s->src); goto done; }

    {   /* full-path may be percent-encoded ("OEBPS/my%20book.opf") */
        char decoded[256];
        join_path("", opf_path, decoded, sizeof(decoded));
        strlcpy(opf_path, decoded, sizeof(opf_path));
    }
    free(container); container = NULL;   /* peak RAM: one XML at a time */
    int oi = picco_zip_find(&s->z, opf_path);
    if (oi < 0) { ESP_LOGW(TAG, "EPUB %s: the package file named in container.xml isn't in the book", s->src); goto done; }
    size_t opf_len = 0;
    s->opf = picco_zip_extract(&s->z, oi, &opf_len);
    s->opf = xml_to_utf8(s->opf, opf_len);
    if (!s->opf) { ESP_LOGW(TAG, "EPUB %s: the package file didn't unpack", s->src); goto done; }

    path_dir(opf_path, s->opf_dir, sizeof(s->opf_dir));

    /* Size the manifest to this book, not the 2000-item worst case
     * (~480 KB): that calloc was the OOM opening ordinary novels
     * when PSRAM was fragmented. Count <item tags first. */
    int man_cap = 16;
    for (const char *p = find_tag((const char *)s->opf, "item"); p && man_cap < EPUB_MAX_ITEMS;
         p = find_tag(p + 1, "item")) man_cap++;
    s->man = (manifest_t *)heap_caps_calloc((size_t)man_cap, sizeof(manifest_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s->man) { ESP_LOGW(TAG, "EPUB %s: out of memory (manifest)", s->src); err = ESP_ERR_NO_MEM; goto done; }
    for (const char *p = find_tag((const char *)s->opf, "item"); p;
         p = find_tag(p + 1, "item")) {
        if (s->mcount >= man_cap) { s->manifest_capped = man_cap >= EPUB_MAX_ITEMS; break; }
        const char *end = tag_end(p);
        if (!end) break;
        if (tag_attr(p, end, "id", s->man[s->mcount].id, sizeof(s->man[s->mcount].id)) &&
            tag_attr(p, end, "href", s->man[s->mcount].href, sizeof(s->man[s->mcount].href))) {
            tag_attr(p, end, "media-type", s->man[s->mcount].type, sizeof(s->man[s->mcount].type));
            s->mcount++;
        }
    }
    s->spine_total = 0;
    int spine_nonlinear = 0;
    for (const char *p = find_tag((const char *)s->opf, "itemref"); p;
         p = find_tag(p + 1, "itemref")) {
        s->spine_total++;
        const char *end = tag_end(p);
        char linear[8] = {0};
        if (end && tag_attr(p, end, "linear", linear, sizeof(linear)) &&
            strcasecmp(linear, "no") == 0)
            spine_nonlinear++;
    }
    /* Some producers mark every spine item linear="no"; honouring
     * that leaves an empty book that refuses to open, so when the
     * whole spine is non-linear it IS the reading order. */
    s->spine_all_nonlinear =
        s->spine_total > 0 && spine_nonlinear == s->spine_total;
    s->spine_cursor = find_tag((const char *)s->opf, "itemref");
    s->cursor_idx = 0;

    {   /* pictures go next to the final text cache: <cache name>_<n>.pim,
         * so IMG lines stay valid when .prog renames to .txt */
        const char *dot = strrchr(s->dst, '.');
        size_t n = dot ? (size_t)(dot - s->dst) : strlen(s->dst);
        if (n >= sizeof(s->img_base)) n = sizeof(s->img_base) - 1;
        memcpy(s->img_base, s->dst, n);
        s->img_base[n] = '\0';
    }
    err = ESP_OK;
done:
    free(container);
    return err;
}

/* The itemref tag for spine index idx, advancing the cursor. */
static const char *epub_spine_tag(epub_sess_t *s, int idx)
{
    if (idx < s->cursor_idx) {   /* rewound (shouldn't happen): rescan */
        s->spine_cursor = find_tag((const char *)s->opf, "itemref");
        s->cursor_idx = 0;
    }
    while (s->spine_cursor && s->cursor_idx < idx) {
        s->spine_cursor = find_tag(s->spine_cursor + 1, "itemref");
        s->cursor_idx++;
    }
    return s->cursor_idx == idx ? s->spine_cursor : NULL;
}

typedef enum {
    EPUB_ITEM_COMMITTED = 0,
    EPUB_ITEM_FINALIZE,     /* committed, but finalize truncated now */
    EPUB_ITEM_CAP,          /* size cap hit before this item */
    EPUB_ITEM_DEADLINE,
    EPUB_ITEM_STOP,
    EPUB_ITEM_IOERR,
    EPUB_ITEM_NO_MEM,      /* transient OOM: retry chapter, bake nothing */
} epub_item_result_t;

/* Append the staging file to .prog at the committed offset,
 * overwriting any torn tail from a crashed attempt. */
static bool epub_append_staging(epub_sess_t *s, size_t *appended)
{
    *appended = 0;
    struct stat sst;
    if (stat(s->staging, &sst) != 0) return false;
    if (sst.st_size == 0) return true;
    FILE *in = fopen(s->staging, "rb");
    if (!in) return false;
    FILE *out = fopen(s->prog, "r+b");
    /* Create only when nothing is committed yet: with bytes > 0 a
     * failed r+b (prog vanished, SD error) must fail the append,
     * never wb-truncate/recreate and commit this chapter over a
     * zero gap where the converted prefix was. */
    if (!out && s->st.bytes == 0) out = fopen(s->prog, "wb");
    bool ok = out && fseek(out, (long)s->st.bytes, SEEK_SET) == 0;
    char buf[2048];
    size_t total = 0;
    while (ok) {
        size_t r = fread(buf, 1, sizeof(buf), in);
        if (r == 0) {
            if (ferror(in)) ok = false;
            break;
        }
        if (fwrite(buf, 1, r, out) != r) { ok = false; break; }
        total += r;
    }
    if (out && fclose(out) != 0) ok = false;
    fclose(in);
    if (ok) {
        *appended = total;
        /* Drop a torn tail longer than this chapter: the reader
         * trusts meta bytes, but finalize renames the file whole. */
        truncate(s->prog, (off_t)(s->st.bytes + total));
    }
    return ok;
}

/* Convert spine item st.next_spine into staging and commit it.
 * allow_partial_finalize: first-chunk conversion of a book whose
 * first chapter alone busts the budget keeps the partial chapter
 * as a truncated whole book, as the old whole conversion did. */
static epub_item_result_t epub_convert_one(epub_sess_t *s, int64_t deadline_us,
                                           volatile bool *stop,
                                           bool allow_partial_finalize)
{
    if (s->st.chars > 4u * 1024u * 1024u || s->st.extracted > 48u * 1024u * 1024u)
        return EPUB_ITEM_CAP;   /* reader/book caps preserved */
    const char *p = epub_spine_tag(s, s->st.next_spine);
    if (!p) {   /* spine shrank under us: treat as exhausted */
        s->st.next_spine = s->st.spine_total;
        return EPUB_ITEM_COMMITTED;
    }
    const char *end = tag_end(p);
    if (!end) {
        s->st.next_spine = s->st.spine_total;
        return EPUB_ITEM_COMMITTED;
    }

    mkdir(CACHE_DIR, 0775);
    FILE *out = fopen(s->staging, "wb");
    if (!out) return EPUB_ITEM_IOERR;
    txt_t t = {.out = out, .newlines = 2, .space = true, .zip = &s->z,
               .images = s->st.images, .deadline_us = deadline_us,
               .stop = stop};
    strlcpy(t.img_base, s->img_base, sizeof(t.img_base));

    bool chapter = false;      /* a \f mark + content was staged */
    int missing = 0;
    size_t extracted = 0;
    char idref[128], linear[8] = {0};
    if (!tag_attr(p, end, "idref", idref, sizeof(idref))) {
        /* An idref that is present but unparseable (over-long) is a
         * missing chapter, not a silent skip. */
        if (ci_find(p, "idref") && ci_find(p, "idref") < end) missing = 1;
    } else if (!s->spine_all_nonlinear &&
               tag_attr(p, end, "linear", linear, sizeof(linear)) &&
               strcasecmp(linear, "no") == 0) {
        /* Non-linear spine item: not part of the reading order. */
    } else {
        bool matched = false;
        for (int m = 0; m < s->mcount; ++m) {
            if (strcmp(s->man[m].id, idref) != 0) continue;
            matched = true;
            /* Image spine item by media-type, or by extension when
             * the producer omitted/wronged the type: a WebP/GIF page
             * with no media-type fell into the HTML path and became
             * a junk chapter ("RIFF"/"GIF89a") instead of the named
             * placeholder. Fragment/query stripped first, as in
             * join_path. */
            char href_ext[256];
            strlcpy(href_ext, s->man[m].href, sizeof(href_ext));
            char *href_cut = strpbrk(href_ext, "#?");
            if (href_cut) *href_cut = '\0';
            if (strncasecmp(s->man[m].type, "image/", 6) == 0 ||
                picco_manga_page_ext(href_ext) ||
                has_ext(href_ext, ".svg")) {
                /* Fixed-layout (manga) EPUB: the spine item IS the page. */
                strlcpy(t.chap_dir, s->opf_dir, sizeof(t.chap_dir));
                fputc('\f', out);
                if (!epub_picture(&t, s->man[m].href) && !t.picture_oom) {
                    /* A page that can't show still holds its place, named.
                     * It is an unseen page, so count it missing: finalize
                     * then marks truncated (.trunc sidecar) and the book
                     * cannot finish-mark over it. pictures_capped already
                     * truncates on its own flag; OOM never reaches here
                     * (staged chapter discarded, retried). */
                    const char *base = strrchr(s->man[m].href, '/');
                    fprintf(out, "[Page image couldn't be shown: %s]\n",
                            base ? base + 1 : s->man[m].href);
                    t.newlines = 1;
                    t.space = true;
                    t.chars += 40;   /* placeholder is content */
                    if (!t.pictures_capped) missing = 1;
                }
                chapter = true;
                break;
            }
            char full[288];
            join_path(s->opf_dir, s->man[m].href, full, sizeof(full));
            int hi = picco_zip_find(&s->z, full);
            if (hi < 0) {
                ESP_LOGW(TAG, "EPUB chapter not in the book: %s", full);
                missing = 1;
                break;
            }
            size_t html_len = 0;
            bool html_oom = false;
            uint8_t *html = picco_zip_extract_oom(&s->z, hi, &html_len, &html_oom);
            extracted = html_len;
            if (html) html = xml_to_utf8(html, html_len);
            if (!html) {
                if (html_oom || extracted > 0) t.picture_oom = true; /* transient */
                else {
                    ESP_LOGW(TAG, "EPUB chapter didn't unpack: %s", full);
                    missing = 1;
                }
                break;
            }
            path_dir(full, t.chap_dir, sizeof(t.chap_dir));
            fputc('\f', out);   /* chapter mark: long-press jumps here */
            html_to_text((const char *)html, &t);
            free(html);
            chapter = true;
            break;
        }
        if (!matched) missing = 1;
    }
    if (chapter) txt_newline(&t, 2);   /* every chapter ends alike, so the
                                          next staged chapter starts from a
                                          known newline state */
    bool werr = ferror(out) != 0;
    if (fclose(out) != 0) werr = true;
    if (werr) { remove(s->staging); return EPUB_ITEM_IOERR; }

    if (t.picture_oom) {
        remove(s->staging);
        return EPUB_ITEM_NO_MEM;
    }
    if (t.aborted && !(allow_partial_finalize && !t.stop_hit &&
                       chapter && t.chars > 500)) {
        /* Discard the staged chapter whole: committed chapters and
         * the saved place are untouched, reconversion retries it. */
        remove(s->staging);
        return t.stop_hit ? EPUB_ITEM_STOP : EPUB_ITEM_DEADLINE;
    }

    size_t appended = 0;
    long chap_offset = chapter ? (long)s->st.bytes : -1;
    if (!epub_append_staging(s, &appended)) {
        remove(s->staging);
        return EPUB_ITEM_IOERR;
    }
    remove(s->staging);
    s->st.bytes += (uint32_t)appended;
    s->st.chars += (uint32_t)t.chars;
    s->st.extracted += (uint32_t)extracted;
    s->st.images = t.images;
    if (t.pictures_capped) s->st.pictures_capped = true;
    if (chapter) s->st.chapters++;
    s->st.spine_missing += missing;
    s->st.next_spine++;
    s->st.attempts = 0;
    epub_meta_append(s->meta, &s->st, chap_offset);
    return t.aborted ? EPUB_ITEM_FINALIZE : EPUB_ITEM_COMMITTED;
}

/* Finish conversion: truncation notes, exact-size rename to .txt,
 * final state line. The rename lands before the complete state
 * line, so a crash between them still reads as a complete book. */
static esp_err_t epub_finalize(epub_sess_t *s, bool too_large)
{
    if (s->st.chapters == 0 || (s->st.chars == 0 && s->st.images == 0)) {
        ESP_LOGW(TAG, "EPUB %s: no readable chapters (%d missing)",
                 s->src, s->st.spine_missing);
        remove(s->prog);
        remove(s->meta);
        remove(s->staging);
        return ESP_FAIL;
    }
    char notes[256];
    notes[0] = '\0';
    if (too_large) {
        strlcat(notes, "\n\n[Truncated: this book was too large to convert fully on the Picco.]\n",
                sizeof(notes));
    } else {
        if (s->st.spine_missing > 0) {
            char line[128];
            snprintf(line, sizeof(line),
                     "\n\n[Truncated: %d chapter%s couldn't be read from this book.]\n",
                     s->st.spine_missing, s->st.spine_missing == 1 ? "" : "s");
            strlcat(notes, line, sizeof(notes));
        }
        if (s->st.pictures_capped || s->st.manifest_capped) {
            char line[128];
            snprintf(line, sizeof(line),
                     "\n\n[Truncated: this book has more %s than fit on the Picco.]\n",
                     s->st.manifest_capped ? "content" : "pictures");
            strlcat(notes, line, sizeof(notes));
        }
    }
    if (notes[0]) {
        /* No wb fallback: chapters are committed, so a failed r+b
         * means the converted prefix is unreachable; recreating
         * would rename a notes-over-zero-gap file as the book.
         * Fail and let the partial stand for a retry. */
        FILE *out = fopen(s->prog, "r+b");
        bool ok = out && fseek(out, (long)s->st.bytes, SEEK_SET) == 0 &&
                  fwrite(notes, 1, strlen(notes), out) == strlen(notes);
        if (out && fclose(out) != 0) ok = false;
        if (!ok) return ESP_FAIL;   /* partial stands; retry finalizes */
        s->st.bytes += (uint32_t)strlen(notes);
    }
    bool trunc = too_large || s->st.spine_missing > 0 ||
                 s->st.pictures_capped || s->st.manifest_capped;
    {
        char tp[112];
        snprintf(tp, sizeof(tp), "%s.trunc", s->dst);
        if (trunc) {
            FILE *tf = fopen(tp, "wb");
            if (!tf || fclose(tf) != 0) return ESP_FAIL;
        } else remove(tp);
    }
    truncate(s->prog, (off_t)s->st.bytes);
    struct stat dst_st;
    if (stat(s->dst, &dst_st) == 0 && dst_st.st_size > 0) {
        remove(s->prog);   /* someone completed it already */
    } else if (rename(s->prog, s->dst) != 0) {
        /* FAT rename trouble: exact copy via .part, as before. */
        char part[160];
        if (!part_path_for(s->dst, part, sizeof(part))) return ESP_FAIL;
        FILE *in = fopen(s->prog, "rb");
        FILE *out = fopen(part, "wb");
        bool ok = in && out;
        char buf[2048];
        size_t left = s->st.bytes;
        while (ok && left > 0) {
            size_t want = left < sizeof(buf) ? left : sizeof(buf);
            size_t r = fread(buf, 1, want, in);
            if (r == 0 || fwrite(buf, 1, r, out) != r) { ok = false; break; }
            left -= r;
        }
        if (in) fclose(in);
        if (out && fclose(out) != 0) ok = false;
        if (!ok || !commit_part(part, s->dst)) {
            remove(part);
            return ESP_FAIL;
        }
        remove(s->prog);
    }
    remove(s->staging);
    s->st.complete = true;
    s->st.next_spine = s->st.spine_total;
    s->st.attempts = 0;
    epub_meta_append(s->meta, &s->st, -1);
    ESP_LOGI(TAG, "EPUB %s: converted %d chapters, %lu chars, %d pictures",
             s->src, s->st.chapters, (unsigned long)s->st.chars, s->st.images);
    return ESP_OK;
}

typedef enum { EPUB_MODE_INITIAL, EPUB_MODE_REST } epub_mode_t;

static esp_err_t epub_convert_until_locked(const char *src, epub_mode_t mode,
                                    size_t cover_offset,
                                    volatile bool *stop, bool urgent,
                                    void (*progress)(void *,
                                                     const picco_fmt_prog_info_t *),
                                    void *ctx,
                                    char *out_path, size_t out_cap,
                                    picco_fmt_prog_info_t *info)
{
    epub_sess_t *s = (epub_sess_t *)heap_caps_calloc(
        1, sizeof(epub_sess_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s) return ESP_ERR_NO_MEM;
    s->src = src;
    epub_cache_paths(src, s->dst, sizeof(s->dst), s->prog, sizeof(s->prog),
                     s->meta, sizeof(s->meta), s->staging, sizeof(s->staging));

    struct stat dst_st;
    if (stat(s->dst, &dst_st) == 0 && S_ISREG(dst_st.st_mode) &&
        dst_st.st_size > 0) {
        /* Complete cache: the whole book, as before. Meta (when the
         * progressive converter wrote it) adds spine counts. */
        picco_epub_prog_t st;
        memset(&st, 0, sizeof(st));
        epub_meta_load(s->meta, &st, NULL, 0, NULL);
        st.bytes = (uint32_t)dst_st.st_size;
        if (st.spine_total > 0) st.next_spine = st.spine_total;
        epub_info_fill(&st, true, s->dst, info);
        if (out_path) strlcpy(out_path, s->dst, out_cap);
        free(s);
        return ESP_OK;
    }

    bool had_partial = epub_partial_load(s);
    esp_err_t err = epub_sess_open(s);
    if (err != ESP_OK) {
        epub_sess_close(s);
        return err;
    }
    if (s->st.spine_total > 0 && s->st.spine_total != s->spine_total) {
        /* Same path/size/mtime, different book: the partial prefix
         * belongs to another spine. Start over. */
        ESP_LOGW(TAG, "EPUB %s: spine changed, discarding partial", src);
        remove(s->prog);
        remove(s->meta);
        memset(&s->st, 0, sizeof(s->st));
        had_partial = false;
    }
    s->st.spine_total = s->spine_total;
    if (s->manifest_capped) s->st.manifest_capped = true;
    mkdir(CACHE_DIR, 0775);
    remove(s->staging);   /* a crashed attempt's staged chapter */

    err = ESP_OK;
    bool finalized = false;
    if (s->st.next_spine >= s->st.spine_total) {
        err = epub_finalize(s, false);   /* crashed just before finalize */
        finalized = err == ESP_OK;
    } else if (mode == EPUB_MODE_INITIAL) {
        /* Cover only a pre-existing partial (torn rollback): a fresh
         * book with a stale saved place converts its first chunk,
         * not half the book synchronously. */
        size_t cover = had_partial ? cover_offset : 0;
        int64_t deadline = esp_timer_get_time() + CONVERT_BUDGET_US;
        while (!picco_epub_prog_initial_enough(&s->st, cover) &&
               s->st.next_spine < s->st.spine_total) {
            epub_item_result_t r = epub_convert_one(
                s, deadline, stop, s->st.chapters == 0);
            if (r == EPUB_ITEM_COMMITTED) {
                if (progress) {
                    picco_fmt_prog_info_t pi;
                    epub_info_fill(&s->st, false, s->dst, &pi);
                    progress(ctx, &pi);
                }
                continue;
            }
            if (r == EPUB_ITEM_CAP || r == EPUB_ITEM_FINALIZE) {
                err = epub_finalize(s, true);
                finalized = err == ESP_OK;
            } else if (r == EPUB_ITEM_IOERR) {
                err = ESP_FAIL;
            } else if (r == EPUB_ITEM_NO_MEM && s->st.chapters == 0) {
                err = ESP_ERR_NO_MEM;
            } else if (s->st.chapters == 0 && s->st.bytes == 0) {
                err = ESP_ERR_TIMEOUT;   /* nothing readable yet */
            }
            /* Deadline/stop with chapters committed: open the partial
             * prefix now; background conversion continues it. */
            break;
        }
        if (err == ESP_OK && !finalized &&
            s->st.next_spine >= s->st.spine_total) {
            err = epub_finalize(s, false);
            finalized = err == ESP_OK;
        }
    } else {   /* EPUB_MODE_REST: background / on-demand extension */
        if (s->st.attempts >= PICCO_EPUB_PROG_MAX_ATTEMPTS && !urgent) {
            epub_info_fill(&s->st, false, s->dst, info);   /* stalled */
            if (out_path) strlcpy(out_path, s->prog, out_cap);
            epub_sess_close(s);
            return ESP_OK;
        }
        if (urgent && s->st.attempts > 0) {
            s->st.attempts = 0;   /* Harry tapped Next: retry for real */
            epub_meta_append(s->meta, &s->st, -1);
        }
        while (s->st.next_spine < s->st.spine_total &&
               !(stop && *stop)) {
            /* One heavy job at a time: background conversion yields
             * to sync/dash/etc. Urgent (Harry waiting at the end)
             * converts through; reading outranks the slot. */
            while (!urgent && picco_heavy_owner() != PICCO_HEAVY_NONE &&
                   !(stop && *stop))
                vTaskDelay(pdMS_TO_TICKS(250));
            if (stop && *stop) break;
            /* Persist the attempt before converting: a chapter that
             * crashes the converter must not crash-loop every open. */
            s->st.attempts++;
            epub_meta_append(s->meta, &s->st, -1);
            int64_t deadline = esp_timer_get_time() +
                (urgent ? 3 * CONVERT_BUDGET_US : CONVERT_BUDGET_US);
            epub_item_result_t r = epub_convert_one(s, deadline, stop, false);
            if (r == EPUB_ITEM_COMMITTED) {
                if (progress) {
                    picco_fmt_prog_info_t pi;
                    epub_info_fill(&s->st, false, s->dst, &pi);
                    progress(ctx, &pi);
                }
                if (!urgent) vTaskDelay(pdMS_TO_TICKS(30));
                continue;
            }
            if (r == EPUB_ITEM_CAP) {
                err = epub_finalize(s, true);
                finalized = err == ESP_OK;
            } else if (r == EPUB_ITEM_STOP) {
                s->st.attempts = 0;   /* clean switch-away, not a failure */
                epub_meta_append(s->meta, &s->st, -1);
            } else if (r == EPUB_ITEM_IOERR) {
                s->st.attempts = 0;
                epub_meta_append(s->meta, &s->st, -1);
                err = ESP_FAIL;
            }
            /* Deadline: attempts stays incremented; the stall gate
             * stops auto-retry after PICCO_EPUB_PROG_MAX_ATTEMPTS. */
            break;
        }
        if (err == ESP_OK && !finalized &&
            s->st.next_spine >= s->st.spine_total &&
            !(stop && *stop)) {
            err = epub_finalize(s, false);
            finalized = err == ESP_OK;
        }
        if (progress && err == ESP_OK) {
            picco_fmt_prog_info_t pi;
            epub_info_fill(&s->st, finalized, s->dst, &pi);
            progress(ctx, &pi);
        }
    }

    if (err == ESP_OK) {
        epub_info_fill(&s->st, finalized, s->dst, info);
        if (out_path)
            strlcpy(out_path, finalized ? s->dst : s->prog, out_cap);
    }
    epub_sess_close(s);
    return err;
}

/* One conversion session at a time: reopening a book whose
 * background task is still exiting must not race it on the staging
 * file / prog / meta. The exiting task sees its stop flag inside
 * the chapter, so the wait is short; manga switching never calls
 * this and is never blocked. */
static StaticSemaphore_t s_convert_mu_buf;
static SemaphoreHandle_t s_convert_mu;
static portMUX_TYPE s_convert_mu_mux = portMUX_INITIALIZER_UNLOCKED;
static esp_err_t epub_convert_until(const char *src, epub_mode_t mode,
                                    size_t cover_offset,
                                    volatile bool *stop, bool urgent,
                                    void (*progress)(void *,
                                                     const picco_fmt_prog_info_t *),
                                    void *ctx,
                                    char *out_path, size_t out_cap,
                                    picco_fmt_prog_info_t *info)
{
    if (!s_convert_mu) {
        portENTER_CRITICAL(&s_convert_mu_mux);
        if (!s_convert_mu)
            s_convert_mu = xSemaphoreCreateMutexStatic(&s_convert_mu_buf);
        portEXIT_CRITICAL(&s_convert_mu_mux);
    }
    if (s_convert_mu) xSemaphoreTake(s_convert_mu, portMAX_DELAY);
    esp_err_t err = epub_convert_until_locked(src, mode, cover_offset, stop,
                                              urgent, progress, ctx,
                                              out_path, out_cap, info);
    if (s_convert_mu) xSemaphoreGive(s_convert_mu);
    return err;
}

esp_err_t picco_fmt_open_cache(const char *src_path, size_t cover_offset,
                               char *out_path, size_t cap,
                               picco_fmt_prog_info_t *info)
{
    if (!src_path || !out_path) return ESP_ERR_INVALID_ARG;
    struct stat st;
    if (stat(src_path, &st) != 0) return ESP_ERR_NOT_FOUND;
    if (picco_fmt_is_epub(src_path))
        return epub_convert_until(src_path, EPUB_MODE_INITIAL, cover_offset,
                                  NULL, false, NULL, NULL,
                                  out_path, cap, info);
    if (picco_fmt_is_pdf(src_path)) {
        /* PDFs have no spine to walk: whole conversion, as before. */
        char dst[96];
        epub_cache_paths(src_path, dst, sizeof(dst), NULL, 0, NULL, 0, NULL, 0);
        struct stat cs;
        esp_err_t err = ESP_OK;
        bool trunc = false;
        if (!(stat(dst, &cs) == 0 && S_ISREG(cs.st_mode) && cs.st_size > 0))
            err = pdf_to_text(src_path, dst, &trunc);
        else {
            char tp[112];
            snprintf(tp, sizeof(tp), "%s.trunc", dst);
            trunc = stat(tp, &cs) == 0;   /* partial marker sidecar */
        }
        if (err != ESP_OK) return err;
        picco_epub_prog_t pst;
        memset(&pst, 0, sizeof(pst));
        if (stat(dst, &cs) == 0) pst.bytes = (uint32_t)cs.st_size;
        epub_info_fill(&pst, true, dst, info);
        if (info) info->truncated = trunc;
        strlcpy(out_path, dst, cap);
        return ESP_OK;
    }
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t picco_fmt_convert_rest(const char *src_path, volatile bool *stop,
                                 bool urgent,
                                 void (*progress)(void *,
                                                  const picco_fmt_prog_info_t *),
                                 void *ctx)
{
    if (!src_path) return ESP_ERR_INVALID_ARG;
    if (!picco_fmt_is_epub(src_path)) return ESP_OK;   /* PDF: already whole */
    return epub_convert_until(src_path, EPUB_MODE_REST, 0, stop, urgent,
                              progress, ctx, NULL, 0, NULL);
}

bool picco_fmt_prog_info(const char *src_path, picco_fmt_prog_info_t *info,
                         char *read_path, size_t cap)
{
    if (!src_path) return false;
    char dst[96], prog[112], meta[112];
    epub_cache_paths(src_path, dst, sizeof(dst), prog, sizeof(prog),
                     meta, sizeof(meta), NULL, 0);
    struct stat cs;
    if (stat(dst, &cs) == 0 && S_ISREG(cs.st_mode) && cs.st_size > 0) {
        picco_epub_prog_t st;
        memset(&st, 0, sizeof(st));
        epub_meta_load(meta, &st, NULL, 0, NULL);
        st.bytes = (uint32_t)cs.st_size;
        if (st.spine_total > 0) st.next_spine = st.spine_total;
        epub_info_fill(&st, true, dst, info);
        if (info) {
            char tp[112];
            snprintf(tp, sizeof(tp), "%s.trunc", dst);
            struct stat ts;
            info->truncated = info->truncated || stat(tp, &ts) == 0;
        }
        if (read_path) strlcpy(read_path, dst, cap);
        return true;
    }
    picco_epub_prog_t st;
    memset(&st, 0, sizeof(st));
    if (!epub_meta_load(meta, &st, NULL, 0, NULL)) return false;
    if (st.bytes > 0 &&
        (stat(prog, &cs) != 0 || cs.st_size < (long)st.bytes))
        return false;   /* corrupt partial: no trustworthy prefix */
    epub_info_fill(&st, false, dst, info);
    if (read_path) strlcpy(read_path, prog, cap);
    return true;
}

int picco_fmt_prog_chapters(const char *src_path, uint32_t *chaps, int cap)
{
    if (!src_path || !chaps || cap <= 0) return 0;
    char dst[96], meta[112];
    epub_cache_paths(src_path, dst, sizeof(dst), NULL, 0,
                     meta, sizeof(meta), NULL, 0);
    picco_epub_prog_t st;
    memset(&st, 0, sizeof(st));
    int n = 0;
    if (!epub_meta_load(meta, &st, chaps, cap, &n)) return 0;
    return n;
}

/* ─── EPUB pictures ──────────────────────────────────────────────────────────
 * Each JPEG picture becomes its own page: decoded, fitted into the reader's page
 * area and dithered to 1 bit, saved as <cache>_<n>.pim ("PIM1", w, h as 16-bit
 * little-endian, then BW1 rows), and marked in the text by a line
 * "\x01IMG <path>" that the reader shows as a picture page. */

#define PICTURES_MAX 300

static bool fit_dither_bw1(const uint8_t *src, int sw, int sh, int dw, int dh, uint8_t *bw1)
{
    int16_t *err = (int16_t *)heap_caps_malloc((size_t)dw * dh * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    const int bpr = (dw + 7) / 8;
    memset(bw1, 0, (size_t)bpr * dh);
    if (!err) return false;   /* OOM: caller must not cache blank */
    for (int y = 0; y < dh; ++y) {   /* box-average down, nearest up */
        int y0 = y * sh / dh, y1 = (y + 1) * sh / dh;
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < dw; ++x) {
            int x0 = x * sw / dw, x1 = (x + 1) * sw / dw;
            if (x1 <= x0) x1 = x0 + 1;
            unsigned sum = 0, n = 0;
            for (int yy = y0; yy < y1 && yy < sh; ++yy)
                for (int xx = x0; xx < x1 && xx < sw; ++xx) { sum += src[yy * sw + xx]; n++; }
            err[y * dw + x] = (int16_t)(n ? sum / n : 255);
        }
    }
    for (int y = 0; y < dh; ++y) {   /* Floyd-Steinberg */
        for (int x = 0; x < dw; ++x) {
            int v = err[y * dw + x];
            int out = v < 128 ? 0 : 255;
            if (out == 0) bw1[y * bpr + x / 8] |= (uint8_t)(0x80 >> (x % 8));   /* set bit = ink */
            int e = v - out;
            if (x + 1 < dw) err[y * dw + x + 1] += (int16_t)(e * 7 / 16);
            if (y + 1 < dh) {
                if (x > 0) err[(y + 1) * dw + x - 1] += (int16_t)(e * 3 / 16);
                err[(y + 1) * dw + x] += (int16_t)(e * 5 / 16);
                if (x + 1 < dw) err[(y + 1) * dw + x + 1] += (int16_t)(e / 16);
            }
        }
    }
    free(err);
    return true;
}

static bool epub_picture(txt_t *t, const char *src)
{
    if (!t->zip || strncmp(src, "data:", 5) == 0) return false;
    if (t->images >= PICTURES_MAX) { t->pictures_capped = true; return false; }
    if (txt_expired(t)) return false;   /* picture decoding is the expensive part */
    char full[288];
    join_path(t->chap_dir, src, full, sizeof(full));
    int idx = picco_zip_find(t->zip, full);
    if (idx < 0) return false;
    size_t len = 0;
    bool extract_oom = false;
    uint8_t *jpg = picco_zip_extract_oom(t->zip, idx, &len, &extract_oom);
    if (!jpg) { if (extract_oom) t->picture_oom = true; return false; }
    if (!picco_fmt_image_decodable(jpg, len)) {   /* GIF, SVG, progressive JPEG */
        free(jpg);
        return false;
    }
    int gw = 0, gh = 0;
    bool oom = false;
    uint8_t *gray = image_decode_gray(jpg, len, PICTURE_MAX_W, PICTURE_MAX_H, &gw, &gh, &oom);
    free(jpg);
    if (!gray) {
        if (oom) t->picture_oom = true;   /* retry chapter, don't bake alt */
        return false;
    }
    if (gw * gh < 96 * 96) {   /* an ornament or a drop cap, not a picture */
        free(gray);
        return false;
    }
    /* Fit the page area, keeping its shape; small pictures grow at most 2x. */
    int dw = PICTURE_MAX_W, dh = gh * PICTURE_MAX_W / gw;
    if (dh > PICTURE_MAX_H) { dh = PICTURE_MAX_H; dw = gw * PICTURE_MAX_H / gh; }
    if (dw > gw * 2) { dw = gw * 2; dh = gh * 2; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;   /* extreme strip: the fit above can round to 0 */
    if (dw < 8 && gw >= 8) dw = 8;
    if (dh < 8 && gh >= 8) dh = 8;
    size_t bytes = (size_t)((dw + 7) / 8) * dh;
    uint8_t *bw1 = (uint8_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    bool shown = false;
    if (bw1 && fit_dither_bw1(gray, gw, gh, dw, dh, bw1)) {
        char path[96];
        snprintf(path, sizeof(path), "%.60s_%d.pim", t->img_base, t->images);
        FILE *f = fopen(path, "wb");
        if (f) {
            uint8_t hdr[8] = {'P', 'I', 'M', '1', (uint8_t)dw, (uint8_t)(dw >> 8), (uint8_t)dh, (uint8_t)(dh >> 8)};
            bool ok = fwrite(hdr, 1, 8, f) == 8 && fwrite(bw1, 1, bytes, f) == bytes;
            if (fclose(f) != 0) ok = false;
            if (ok) {
                txt_newline(t, 2);
                fprintf(t->out, "\x01IMG %s\n", path);
                t->newlines = 1;
                t->space = true;
                t->images++;
                shown = true;
            } else {
                remove(path);
            }
        }
        free(bw1);
    } else {
        t->picture_oom = true;   /* bw1/dither OOM: no blank .pim, no alt */
        free(bw1);
    }
    free(gray);
    return shown;
}

bool picco_fmt_load_picture(const char *path, uint8_t **bw1, int *w, int *h)
{
    if (!path || !bw1 || !w || !h) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t hdr[8];
    bool ok = false;
    if (fread(hdr, 1, 8, f) == 8 && memcmp(hdr, "PIM1", 4) == 0) {
        int pw = hdr[4] | (hdr[5] << 8), ph = hdr[6] | (hdr[7] << 8);
        size_t bytes = (size_t)((pw + 7) / 8) * ph;
        uint8_t *b = (pw > 0 && ph > 0 && pw <= 480 && ph <= 800)
                         ? (uint8_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM) : NULL;
        if (b && fread(b, 1, bytes, f) == bytes) {
            *bw1 = b;
            *w = pw;
            *h = ph;
            ok = true;
        } else {
            free(b);
        }
    }
    fclose(f);
    return ok;
}

/* ─── PDF (best-effort text extraction) ──────────────────────────────────── */

static const char *mem_find(const char *hay, const char *end, const char *needle)
{
    size_t nl = strlen(needle);
    for (; hay + nl <= end; ++hay) {
        if (*hay == needle[0] && memcmp(hay, needle, nl) == 0) return hay;
    }
    return NULL;
}

static bool is_delim(char c) { return isspace((unsigned char)c) || c == 0 || c == '(' || c == ')' || c == '[' || c == ']' || c == '<' || c == '>'; }

static void pdf_stream_text(const char *s, size_t len, txt_t *t)
{
    bool in_bt = false;
    for (size_t i = 0; i < len; ++i) {
        if ((i & 0xFFFF) == 0 && i && txt_expired(t)) return;
        char c = s[i];
        if (c == '<' && in_bt && i + 1 < len && s[i + 1] != '<') {
            /* Hex string <48656C6C6F> Tj: plenty of PDFs write all
             * their text this way, and it extracted as nothing. */
            size_t j = i + 1;
            while (j < len && s[j] != '>') j++;
            if (j < len) {
                uint8_t bytes[512];
                bool first = true, utf16 = false;
                uint32_t pending_high = 0;   /* surrogate split by a segment */
                for (size_t off = i + 1; off < j;) {
                    /* Split on an even digit count, never mid-byte:
                     * whitespace in a long hex string otherwise pads
                     * a nibble and garbles every following pair. */
                    size_t seg = picco_pdf_hex_segment_len(s + off, j - off, 1024);
                    int nb = picco_pdf_hex_decode(s + off, seg, bytes, sizeof(bytes));
                    if (nb < 0) break;
                    off += seg;
                    size_t b = 0;
                    /* UTF-16BE (BOM) stays UTF-16 across segments;
                     * segment byte counts are even, pairs never split. */
                    if (first && nb >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF) {
                        utf16 = true;
                        b = 2;
                    }
                    if (utf16) {
                        for (; b + 1 < (size_t)nb; b += 2) {
                            uint32_t cp = ((uint32_t)bytes[b] << 8) | bytes[b + 1];
                            if (pending_high) {
                                uint32_t hi = pending_high;
                                pending_high = 0;
                                if (cp >= 0xDC00 && cp <= 0xDFFF) {
                                    txt_char(t, 0x10000 + ((hi - 0xD800) << 10) +
                                                    (cp - 0xDC00));
                                    continue;
                                }
                                txt_char(t, hi);   /* lone, as before */
                            }
                            if (cp >= 0xD800 && cp <= 0xDBFF && b + 3 >= (size_t)nb &&
                                off < j) {
                                pending_high = cp;   /* low half next segment */
                                continue;
                            }
                            if (cp >= 0xD800 && cp <= 0xDBFF && b + 3 < (size_t)nb) {
                                uint32_t lo = ((uint32_t)bytes[b + 2] << 8) | bytes[b + 3];
                                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                                    b += 2;
                                }
                            }
                            if (cp >= 32) txt_char(t, cp);
                        }
                    } else {
                        for (; b < (size_t)nb; ++b)
                            if (bytes[b] >= 32) txt_char(t, bytes[b]);
                    }
                    first = false;
                }
                i = j;
            }
        } else if (c == '(' && in_bt) {
            int depth = 1;
            for (++i; i < len && depth > 0; ++i) {
                if ((i & 0xFFFF) == 0 && i && txt_expired(t)) return;
                char d = s[i];
                if (d == '\\' && i + 1 < len) {
                    char e = s[++i];
                    /* \t \b \f are whitespace, not the letters t/b/f. */
                    if (e == 'n' || e == 'r' || e == 't' || e == 'b' || e == 'f') txt_char(t, ' ');
                    else if (e >= '0' && e <= '7') {
                        int v = e - '0';
                        for (int k = 0; k < 2 && i + 1 < len && s[i + 1] >= '0' && s[i + 1] <= '7'; ++k) v = v * 8 + (s[++i] - '0');
                        /* WinAnsi high bytes too (\222 is a curly quote):
                         * raw high bytes already pass through txt_char. */
                        if (v >= 32 && v <= 255) txt_char(t, (uint32_t)v);
                    } else txt_char(t, (unsigned char)e);
                } else if (d == '(') {
                    depth++;
                    txt_char(t, '(');
                } else if (d == ')') {
                    if (--depth > 0) txt_char(t, ')');
                } else if ((unsigned char)d >= 32) {
                    txt_char(t, (unsigned char)d);
                }
            }
            --i;
        } else if (c == ']' && in_bt) {
            /* end of TJ array: nothing */
        } else if (c == '-' && in_bt && i + 1 < len && isdigit((unsigned char)s[i + 1])) {
            /* TJ kerning adjustment: large negative = word gap */
            long v = strtol(s + i, NULL, 10);
            if (v <= -250) txt_char(t, ' ');
        } else if ((c == 'B' && i + 1 < len && s[i + 1] == 'T' && (i == 0 || is_delim(s[i - 1])) &&
                    (i + 2 >= len || is_delim(s[i + 2])))) {
            in_bt = true;
            i++;
        } else if (c == 'E' && i + 1 < len && s[i + 1] == 'T' && (i == 0 || is_delim(s[i - 1])) &&
                   (i + 2 >= len || is_delim(s[i + 2]))) {
            in_bt = false;
            txt_newline(t, 1);
            i++;
        } else if (in_bt && (c == 'T' && i + 1 < len && (s[i + 1] == '*' || s[i + 1] == 'd' || s[i + 1] == 'D'))) {
            txt_newline(t, 1);
            i++;
        }
    }
}

static esp_err_t pdf_to_text(const char *src, const char *dst,
                             bool *truncated)
{
    if (truncated) *truncated = false;
    FILE *f = fopen(src, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > (long)PICCO_ZIP_EXTRACT_FEASIBLE_BYTES ||
        !picco_pdf_feasible((uint32_t)sz)) {
        /* Whole file is held in PSRAM: past the feasible cap this
         * can never convert, so refuse deterministically instead
         * of NO_MEM evict/retry on every open. */
        ESP_LOGW(TAG, "PDF %s: %ld bytes over feasible cap, refusing",
                 src, sz);
        fclose(f);
        return ESP_ERR_NOT_SUPPORTED;
    }
    char *pdf = (char *)heap_caps_malloc((size_t)sz + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pdf) {
        fclose(f);
        return ESP_ERR_NO_MEM;
    }
    size_t got = fread(pdf, 1, (size_t)sz, f);
    bool short_read = got < (size_t)sz;
    fclose(f);
    pdf[got] = '\0';
    const char *end = pdf + got;

    mkdir(CACHE_DIR, 0775);
    char part[160] = {0};
    if (!part_path_for(dst, part, sizeof(part))) {
        free(pdf);
        return ESP_FAIL;
    }
    FILE *out = fopen(part, "wb");
    if (!out) {
        free(pdf);
        return ESP_FAIL;
    }
    txt_t t = {.out = out, .newlines = 2, .space = true,
               .deadline_us = esp_timer_get_time() + CONVERT_BUDGET_US};

    size_t cap = 256 * 1024;
    char *buf = (char *)heap_caps_malloc(cap + PICCO_INFLATE_OUT_SPARE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int streams = 0;
    int failed_streams = 0;
    if (!buf) failed_streams++;   /* stream buffer OOM: no streams read */
    for (const char *p = pdf; buf && (p = mem_find(p, end, "stream")) != NULL;) {
        if (txt_expired(&t)) break;
        if (!picco_pdf_stream_keyword_at(pdf, got, (size_t)(p - pdf))) {
            /* "stream" in object text (URI, endstream, ...), not
             * a keyword: step past it, never jump to endstream. */
            p += 6;
            continue;
        }
        const char *dict_end = p;
        /* Dictionary may run well past 600 B (long /DecodeParms,
         * metadata): search back to the previous object boundary,
         * capped, or a long-dict Flate stream reads as unfiltered
         * and its page vanishes without a failed-stream mark. */
        const char *dict = dict_end - 16384;
        if (dict < pdf) dict = pdf;
        const char *bound = mem_find(dict, dict_end, "endobj");
        const char *bound2 = mem_find(dict, dict_end, "endstream");
        while (bound2 && (!bound || bound2 > bound)) {
            bound = bound2;
            bound2 = mem_find(bound + 9, dict_end, "endstream");
        }
        while (bound) {
            const char *next = mem_find(bound + 6, dict_end, "endobj");
            if (!next) break;
            bound = next;
        }
        if (bound) dict = bound;
        const char *s = p + 6;
        while (*s == ' ' || *s == '\t') s++;   /* tolerated EOL padding */
        if (*s == '\r') s++;
        if (*s == '\n') s++;
        const char *e = mem_find(s, end, "endstream");
        int action = picco_pdf_stream_action(
            dict, (size_t)(dict_end - dict),
            e && mem_find(s, e, "BT") != NULL);
        bool flate = action == 1;
        bool skip = action == 0;
        if (!e) { if (!skip) failed_streams++; break; }
        if (!skip) {
            size_t clen = (size_t)(e - s);
            if (flate) {
                size_t olen = clen * 4 > 64 * 1024 ? clen * 4 : 64 * 1024;
                for (;;) {
                    if (txt_expired(&t)) break;   /* corrupt streams must not burn past budget */
                    if (olen > cap) {
                        char *nb = (char *)heap_caps_realloc(buf, olen + PICCO_INFLATE_OUT_SPARE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                        if (!nb) { olen = 0; failed_streams++; break; }
                        buf = nb;
                        cap = olen;
                    }
                    size_t r = picco_inflate_mem(buf, cap, s, clen, TINFL_FLAG_PARSE_ZLIB_HEADER);
                    if (r != TINFL_DECOMPRESS_MEM_TO_MEM_FAILED) {
                        fputc('\f', out);   /* one mark per text stream, about a page */
                        pdf_stream_text(buf, r, &t);
                        streams++;
                        break;
                    }
                    if (cap >= 8 * 1024 * 1024) { failed_streams++; break; }
                    olen = cap * 2;
                }
            } else if (action == 2) {
                fputc('\f', out);
                pdf_stream_text(s, clen, &t);
                streams++;
            } else {
                /* Filtered but not Flate: undecodable here, fail
                 * closed instead of dropping the page silently. */
                failed_streams++;
            }
        }
        p = e + 9;
    }
    bool partial = picco_pdf_text_partial(t.aborted, failed_streams,
                                          short_read);
    if (partial && t.chars >= 100)   /* partial beats no book; mark it */
        fprintf(out, "\n[Truncated: some of this PDF couldn't be converted on the Picco.]\n");
    free(buf);
    free(pdf);
    bool werr = ferror(out) != 0;
    if (fclose(out) != 0) werr = true;
    if (werr) { remove(part); return ESP_FAIL; }
    ESP_LOGI(TAG, "PDF %s: %d text streams, %u chars", src, streams, (unsigned)t.chars);
    if (t.aborted && t.chars < 100) {
        remove(part);
        return ESP_ERR_TIMEOUT;
    }
    if (partial)
        ESP_LOGW(TAG, "PDF %s: keeping partial (%u chars, %d failed streams)",
                 src, (unsigned)t.chars, failed_streams);
    if (t.chars < 100) {
        remove(part);
        return ESP_ERR_NOT_SUPPORTED; /* scanned or CID-font PDF */
    }
    /* Persist partial-ness beside the cache BEFORE commit so a
     * crash cannot lose it (no finished marking, place kept). */
    char tp[112];
    snprintf(tp, sizeof(tp), "%s.trunc", dst);
    if (partial) {
        FILE *tf = fopen(tp, "wb");
        if (!tf || fclose(tf) != 0) { remove(part); return ESP_FAIL; }
    } else {
        remove(tp);
    }
    if (!commit_part(part, dst)) return ESP_FAIL;
    if (truncated) *truncated = partial;
    return ESP_OK;
}

/* Whole-book conversion, kept for callers that need the finished
 * cache synchronously; the reader uses the progressive open. */
esp_err_t picco_fmt_to_text_cache(const char *src_path, char *out_path, size_t cap)
{
    if (!src_path || !out_path) return ESP_ERR_INVALID_ARG;
    struct stat st;
    if (stat(src_path, &st) != 0) return ESP_ERR_NOT_FOUND;
    if (picco_fmt_is_pdf(src_path))
        return picco_fmt_open_cache(src_path, 0, out_path, cap, NULL);
    if (!picco_fmt_is_epub(src_path)) return ESP_ERR_NOT_SUPPORTED;
    picco_fmt_prog_info_t info;
    esp_err_t err = picco_fmt_open_cache(src_path, 0, out_path, cap, &info);
    if (err != ESP_OK || info.complete) return err;
    err = picco_fmt_convert_rest(src_path, NULL, true, NULL, NULL);
    if (err != ESP_OK) return err;
    return picco_fmt_prog_info(src_path, &info, out_path, cap) && info.complete
               ? ESP_OK : ESP_FAIL;
}

void picco_fmt_forget_stat(const char *src_path, size_t size, long mtime)
{
    if (!src_path) return;
    if (!picco_fmt_is_epub(src_path) && !picco_fmt_is_pdf(src_path)) return;
    char cache[96];
    cache_path_for(src_path, size, mtime, cache, sizeof(cache));
    remove(cache);
    char extra[112];
    snprintf(extra, sizeof(extra), "%s.part", cache);
    remove(extra);
    snprintf(extra, sizeof(extra), "%s.bak", cache);
    remove(extra);
    /* Progressive conversion state dies with the book too, or a
     * re-added copy resumes a stranger's half-converted prefix. */
    snprintf(extra, sizeof(extra), "%s.prog", cache);
    remove(extra);
    snprintf(extra, sizeof(extra), "%s.meta", cache);
    remove(extra);
    snprintf(extra, sizeof(extra), "%s.chap", cache);
    remove(extra);
    snprintf(extra, sizeof(extra), "%s.trunc", cache);
    remove(extra);
    char *dot = strrchr(cache, '.');
    if (dot) *dot = '\0';
    for (int i = 0; i < PICTURES_MAX; ++i) {
        char pim[112];
        snprintf(pim, sizeof(pim), "%s_%d.pim", cache, i);
        remove(pim);   /* no break: a gap must not orphan the rest */
    }
}

void picco_fmt_forget(const char *src_path)
{
    struct stat st;
    if (!src_path || stat(src_path, &st) != 0 || S_ISDIR(st.st_mode)) return;
    picco_fmt_forget_stat(src_path, (size_t)st.st_size, (long)st.st_mtime);
}

/* One book's cache set, keyed by the 8-hex hash cache_path_for
 * writes. live = a .txt or progressive sidecar exists; a set with
 * only staging (.part/.bak) or picture pages is orphaned weight
 * from a crashed conversion or a deleted book. Cover .bw1 files
 * share the directory and never match. */
typedef struct {
    char key[9];
    long mtime;   /* newest .txt/.prog mtime; 0 when neither */
    bool live;
} cache_set_t;

static bool cache_set_parse(const char *name, char key[9], bool *live,
                            bool *dated)
{
    for (int i = 0; i < 8; ++i) {
        char c = name[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return false;
    }
    const char *rest = name + 8;
    *live = false;
    *dated = false;
    if (strcmp(rest, ".txt") == 0 || strcmp(rest, ".txt.prog") == 0) {
        *live = true;
        *dated = true;
    } else if (strcmp(rest, ".txt.meta") == 0 ||
               strcmp(rest, ".txt.chap") == 0 ||
               strcmp(rest, ".txt.trunc") == 0) {
        *live = true;
    } else if (strcmp(rest, ".txt.part") == 0 ||
               strcmp(rest, ".txt.bak") == 0) {
        /* staging only */
    } else if (rest[0] == '_') {
        const char *p = rest + 1;
        if (!isdigit((unsigned char)*p)) return false;
        while (isdigit((unsigned char)*p)) ++p;
        if (strcmp(p, ".pim") != 0) return false;
    } else {
        return false;
    }
    memcpy(key, name, 8);
    key[8] = '\0';
    return true;
}

static int cache_set_cmp(const void *x, const void *y)
{
    long a = ((const cache_set_t *)x)->mtime;
    long b = ((const cache_set_t *)y)->mtime;
    return (a < b) - (a > b);   /* newest first */
}

int picco_fmt_prune_cache(int keep_sets, int max_delete)
{
    if (keep_sets < 1) keep_sets = 1;
    if (max_delete < 1) return 0;
    if (max_delete > 8) max_delete = 8;
    DIR *d = opendir(CACHE_DIR);
    if (!d) return 0;
    cache_set_t *sets = NULL;
    size_t n = 0, cap = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        char key[9];
        bool live, dated;
        if (!cache_set_parse(e->d_name, key, &live, &dated)) continue;
        size_t i;
        for (i = 0; i < n; ++i)
            if (strcmp(sets[i].key, key) == 0) break;
        if (i == n) {
            if (n >= 1024) continue;   /* next wake sees the rest */
            if (n == cap) {
                size_t ncap = cap ? cap * 2 : 64;
                cache_set_t *grown = realloc(sets, ncap * sizeof(*sets));
                if (!grown) break;
                sets = grown;
                cap = ncap;
            }
            memset(&sets[n], 0, sizeof(sets[n]));
            memcpy(sets[n].key, key, sizeof(sets[n].key));
            ++n;
        }
        if (live) sets[i].live = true;
        if (dated) {
            char path[160];
            struct stat st;
            if (snprintf(path, sizeof(path), CACHE_DIR "/%s",
                         e->d_name) < (int)sizeof(path) &&
                stat(path, &st) == 0 && (long)st.st_mtime > sets[i].mtime)
                sets[i].mtime = (long)st.st_mtime;
        }
    }
    closedir(d);
    if (!sets) return 0;

    /* Victims: orphan sets first, then oldest live sets past the
     * keep count, each kind bounded so FAT deletes stay short. */
    char victims[16][9];
    int nv = 0, orphans = 0;
    for (size_t i = 0; i < n && orphans < max_delete; ++i) {
        if (sets[i].live) continue;
        memcpy(victims[nv++], sets[i].key, 9);
        ++orphans;
    }
    qsort(sets, n, sizeof(*sets), cache_set_cmp);
    int live_total = 0;
    for (size_t i = 0; i < n; ++i)
        if (sets[i].live) ++live_total;
    /* Victims come off the oldest end: taking the first sets past
     * the keep count in newest-first order would evict newer books
     * while the oldest stayed, wake after wake. */
    int excess = live_total - keep_sets;
    if (excess > max_delete) excess = max_delete;
    if (excess < 0) excess = 0;
    int taken = 0;
    for (size_t i = n; i-- > 0 && taken < excess;) {
        if (!sets[i].live) continue;
        memcpy(victims[nv++], sets[i].key, 9);
        ++taken;
    }
    excess = taken;
    free(sets);
    if (!nv) return 0;

    /* Second pass removes only files that exist (a set can hold
     * up to PICTURES_MAX picture pages; probing each name would
     * be hundreds of failed FAT lookups per set). */
    d = opendir(CACHE_DIR);
    if (!d) return 0;
    int removed = 0;
    while ((e = readdir(d)) != NULL && removed < 512) {
        char key[9];
        bool live, dated;
        if (!cache_set_parse(e->d_name, key, &live, &dated)) continue;
        for (int v = 0; v < nv; ++v) {
            if (strcmp(victims[v], key) != 0) continue;
            char path[160];
            if (snprintf(path, sizeof(path), CACHE_DIR "/%s",
                         e->d_name) < (int)sizeof(path) &&
                remove(path) == 0)
                ++removed;
            break;
        }
    }
    closedir(d);
    ESP_LOGI(TAG, "cache prune: %d sets (%d orphan, %d excess), %d files",
             nv, orphans, excess, removed);
    return nv;
}

/* ─── CBZ ────────────────────────────────────────────────────────────────── */

static picco_zip_t s_cbz;
static int *s_cbz_pages; /* entry indexes, natural-sorted */
static int s_cbz_count;
static bool s_cbz_truncated;   /* pages past the cap, or kept pages that can never render */

static bool is_image_name(const char *n) { return picco_cbz_is_image_name(n); }

#define natural_cmp picco_natural_cmp

static int cbz_sort_cmp(const void *x, const void *y)
{
    return natural_cmp(s_cbz.ents[*(const int *)x].name, s_cbz.ents[*(const int *)y].name);
}

void picco_cbz_close(void)
{
    picco_zip_close(&s_cbz);
    free(s_cbz_pages);
    s_cbz_pages = NULL;
    s_cbz_count = 0;
    s_cbz_truncated = false;
}

bool picco_cbz_truncated(void) { return s_cbz_truncated; }

esp_err_t picco_cbz_open(const char *path)
{
    picco_cbz_close();
    esp_err_t err = picco_zip_open(&s_cbz, path);
    if (err != ESP_OK) return err;
    if (s_cbz.count <= 0) {
        picco_cbz_close();
        return ESP_ERR_NOT_FOUND;
    }
    s_cbz_pages = (int *)heap_caps_malloc(sizeof(int) * (size_t)s_cbz.count, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_cbz_pages) {
        picco_cbz_close();
        return ESP_ERR_NO_MEM;
    }
    for (int i = 0; i < s_cbz.count; ++i) {
        if (is_image_name(s_cbz.ents[i].name)) s_cbz_pages[s_cbz_count++] = i;
    }
    if (s_cbz_count == 0) {
        picco_cbz_close();
        return ESP_ERR_NOT_FOUND;
    }
    if (s_cbz.blanked_image) {
        /* A page entry was blanked at zip-open (over-long path,
         * control bytes, multi-disk, ZIP64 sentinel) and never
         * reached this list: unseen page, report truncated so
         * the last kept page cannot mark the chapter finished. */
        ESP_LOGW(TAG, "%s: blanked page entry, truncated", path);
        s_cbz_truncated = true;
    }
    qsort(s_cbz_pages, (size_t)s_cbz_count, sizeof(int), cbz_sort_cmp);
    /* Duplicate first pages inside the archive (01.jpg progressive
     * beside a converted/baseline 01.png): sync conversion never
     * reaches inside a CBZ, and Harry hit both copies back to back
     * in a folder chapter (2026-12-20). Same-stem neighbours are
     * one page, and so are exact/case-variant duplicate entry
     * names a re-zipped archive can hold (picco_cbz_same_page):
     * extract only the duplicate candidates, keep the first
     * decodable, drop the rest before the cap counts them. */
    {
        int out = 0;
        for (int i = 0; i < s_cbz_count; ) {
            int j = i + 1;
            while (j < s_cbz_count &&
                   picco_cbz_same_page(s_cbz.ents[s_cbz_pages[i]].name,
                                       s_cbz.ents[s_cbz_pages[j]].name))
                j++;
            if (j == i + 1) {
                s_cbz_pages[out++] = s_cbz_pages[i];
                i = j;
                continue;
            }
            int keep = i;
            bool keep_ok = false;
            for (int k = i; k < j; k++) {
                const picco_zip_entry_t *e = &s_cbz.ents[s_cbz_pages[k]];
                if (!picco_cbz_page_renderable(e->name, e->method,
                                               e->flags, e->csize,
                                               e->usize))
                    continue;
                size_t len = 0;
                uint8_t *img = picco_zip_extract(&s_cbz, s_cbz_pages[k],
                                                 &len);
                if (!img) continue;
                /* GIF/BMP pages render via their decoders too, so
                 * such a duplicate beats a progressive JPEG twin. */
                bool ok = picco_manga_bytes_decodable(img, len);
                free(img);
                if (ok) { keep = k; keep_ok = true; break; }
            }
            ESP_LOGI(TAG, "%s: duplicate page %s, keeping %s (%s)", path,
                     s_cbz.ents[s_cbz_pages[i]].name,
                     s_cbz.ents[s_cbz_pages[keep]].name,
                     keep_ok ? "decodable" : "none decodable");
            if (!keep_ok) s_cbz_truncated = true;
            s_cbz_pages[out++] = s_cbz_pages[keep];
            i = j;
        }
        s_cbz_count = out;
    }
    /* Same cap as a manga folder: keep the first 1024 natural-sorted
     * pages readable and report the rest truncated, so the last kept
     * page is not mistaken for the end of the book. Sorting first
     * (allocation is already bounded by the archive directory cap)
     * keeps page 1, not an arbitrary central-directory slice. */
    bool dedupe_truncated = s_cbz_truncated;
    int capped = picco_cbz_cap_count(s_cbz_count, &s_cbz_truncated);
    if (s_cbz_truncated)
        ESP_LOGW(TAG, "%s: %d image pages, keeping first %d", path, s_cbz_count, capped);
    s_cbz_truncated = s_cbz_truncated || dedupe_truncated;
    s_cbz_count = capped;
    /* Kept pages that can never render (WebP/BMP, oversize GIF, encrypted,
     * unsupported method) are unseen pages, same as the folder path's
     * unrenderable images: report truncated so the last kept page
     * cannot mark the chapter finished/.mread at open. */
    for (int i = 0; i < s_cbz_count; ++i) {
        const picco_zip_entry_t *e = &s_cbz.ents[s_cbz_pages[i]];
        if (!picco_cbz_page_renderable(e->name, e->method, e->flags,
                                       e->csize, e->usize)) {
            if (!s_cbz_truncated)
                ESP_LOGW(TAG, "%s: page %s can never render", path, e->name);
            s_cbz_truncated = true;
            break;
        }
    }
    return ESP_OK;
}

int picco_cbz_page_count(void) { return s_cbz_count; }

uint8_t *picco_cbz_extract_page(int idx, size_t *len)
{
    if (len) *len = 0;
    if (idx < 0 || idx >= s_cbz_count || !s_cbz_pages) return NULL;
    return picco_zip_extract(&s_cbz, s_cbz_pages[idx], len);
}

/* Entry basename of page idx (footer / couldn't-show placeholder);
 * "" when out of range. Points into the open archive's table. */
const char *picco_cbz_page_name(int idx)
{
    if (idx < 0 || idx >= s_cbz_count || !s_cbz_pages || !s_cbz.ents)
        return "";
    const char *name = s_cbz.ents[s_cbz_pages[idx]].name;
    const char *slash = strrchr(name, '/');
    return slash ? slash + 1 : name;
}

typedef struct {
    const uint8_t *data;   /* NULL: stream from file */
    FILE *file;
    size_t len, pos;
    uint8_t *gray;
    int gw, gh;
} jpg_ctx_t;

static size_t jpg_in(JDEC *jd, uint8_t *buf, size_t n)
{
    jpg_ctx_t *c = (jpg_ctx_t *)jd->device;
    if (c->file) {
        if (!buf) return fseek(c->file, (long)n, SEEK_CUR) == 0 ? n : 0;
        return fread(buf, 1, n, c->file);
    }
    size_t left = c->len - c->pos;
    if (n > left) n = left;
    if (buf) memcpy(buf, c->data + c->pos, n);
    c->pos += n;
    return n;
}

static UINT jpg_out(JDEC *jd, void *bitmap, JRECT *rect)
{
    jpg_ctx_t *c = (jpg_ctx_t *)jd->device;
    const uint8_t *px = (const uint8_t *)bitmap; /* RGB888 */
    for (int y = rect->top; y <= rect->bottom; ++y) {
        if (y >= c->gh) { px += 3 * (rect->right - rect->left + 1); continue; }
        for (int x = rect->left; x <= rect->right; ++x, px += 3) {
            if (x >= c->gw) continue;
            c->gray[y * c->gw + x] = (uint8_t)((px[0] * 77 + px[1] * 150 + px[2] * 29) >> 8);
        }
    }
    return 1;
}

/* Decode a JPEG to 8-bit gray, downscaled 1/1..1/8 as far as it still covers min_w x min_h. */
static uint8_t *jpeg_decode_gray(const uint8_t *jpg, size_t len, int min_w, int min_h, int *ow, int *oh, bool *oom)
{
    if (oom) *oom = false;
    if (len < 4 || jpg[0] != 0xFF || jpg[1] != 0xD8) return NULL;
    const size_t pool_sz = 32 * 1024;
    void *pool = heap_caps_malloc(pool_sz, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!pool) pool = heap_caps_malloc(pool_sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);   /* slower, but works */
    if (!pool) { if (oom) *oom = true; return NULL; }
    jpg_ctx_t ctx = {.data = jpg, .len = len, .pos = 0};
    JDEC jd;
    uint8_t *gray = NULL;
    JRESULT prep = jd_prepare(&jd, jpg_in, pool, pool_sz, &ctx);
    if (prep != JDR_OK) {
        /* tjpgd is baseline-only: progressive JPEGs (common in scanlations) land here. */
        int sof = -1;
        for (size_t i = 2; i + 3 < len; ++i) {
            if (jpg[i] != 0xFF) continue;
            uint8_t m = jpg[i + 1];
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) { sof = m; break; }
            if (m == 0xDA) break;
        }
        ESP_LOGW("picco.formats", "jpeg prepare failed %d, SOF marker 0x%02x%s", (int)prep, sof,
                 sof == 0xC2 ? " (progressive: tjpgd cannot decode)" : "");
    }
    if (prep == JDR_OK) {
        uint8_t scale = 0;
        while (scale < 3 &&
               (((jd.width >> (scale + 1)) >= min_w &&
                 (jd.height >> (scale + 1)) >= min_h) ||
                (long)(jd.width >> scale) * (jd.height >> scale) >
                    PICCO_JPEG_GRAY_MAX_AREA))
            scale++;   /* wide/tall strips must not decode full-size */
        ctx.gw = jd.width >> scale;
        ctx.gh = jd.height >> scale;
        if (ctx.gw <= 0 || ctx.gh <= 0) { free(pool); return NULL; }
        if (!picco_jpeg_gray_fits(ctx.gw, ctx.gh)) {
            /* Still over the area cap at 1/8: deterministic refusal,
             * oom stays false so callers bake alt/placeholder
             * instead of discarding the chapter and retrying. */
            ESP_LOGW("picco.formats", "jpeg %dx%d too large to decode",
                     jd.width, jd.height);
            free(pool);
            return NULL;
        }
        gray = (uint8_t *)heap_caps_malloc((size_t)ctx.gw * ctx.gh, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!gray && oom) *oom = true;
        if (gray) {
            ctx.gray = gray;
            memset(gray, 0xFF, (size_t)ctx.gw * ctx.gh);
            if (jd_decomp(&jd, jpg_out, scale) == JDR_OK) {
                *ow = ctx.gw;
                *oh = ctx.gh;
                /* EXIF orientation: phone-photo pages are stored
                 * sideways (6/8) or flipped; tjpgd ignores EXIF and
                 * they showed rotated. Reorient the gray buffer. */
                int ori = picco_jpeg_exif_orientation(jpg, len);
                if (ori > 1) {
                    int w = ctx.gw, h = ctx.gh;
                    bool swap = ori >= 5;
                    uint8_t *rot = (uint8_t *)heap_caps_malloc(
                        (size_t)w * h, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                    if (rot) {
                        for (int y = 0; y < h; y++)
                            for (int x = 0; x < w; x++) {
                                int dx, dy;
                                switch (ori) {
                                case 2: dx = w - 1 - x; dy = y; break;
                                case 3: dx = w - 1 - x; dy = h - 1 - y; break;
                                case 4: dx = x; dy = h - 1 - y; break;
                                case 5: dx = y; dy = x; break;
                                case 6: dx = h - 1 - y; dy = x; break;
                                case 7: dx = h - 1 - y; dy = w - 1 - x; break;
                                default: dx = y; dy = w - 1 - x; break;   /* 8 */
                                }
                                rot[dy * (swap ? h : w) + dx] = gray[y * w + x];
                            }
                        free(gray);
                        gray = rot;
                        *ow = swap ? h : w;
                        *oh = swap ? w : h;
                    }
                }
            } else {
                free(gray);
                gray = NULL;
            }
        }
    }
    free(pool);
    return gray;
}

/* Fit src (sw x sh gray) into 480x800 keeping aspect; rotate landscape spreads. */
/* Fit src into W x H (a page, or a zoomed page twice the size), keeping its shape. */
static void fit_to_size(const uint8_t *src, int sw, int sh, uint8_t *dst, int W, int H)
{
    if (!src || !dst || sw <= 0 || sh <= 0 || W <= 0 || H <= 0) return;
    memset(dst, 0xFF, (size_t)W * H);
    bool rot = sw > sh * 12 / 10;
    int rw = rot ? sh : sw, rh = rot ? sw : sh; /* logical size after rotation */
    int dw = W, dh = rh * W / rw;
    if (dh > H) {
        dh = H;
        dw = rw * H / rh;
    }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    int ox = (W - dw) / 2, oy = (H - dh) / 2;
    for (int y = 0; y < dh; ++y) {
        int ry0 = y * rh / dh, ry1 = (y + 1) * rh / dh;
        if (ry1 <= ry0) ry1 = ry0 + 1;
        for (int x = 0; x < dw; ++x) {
            int rx0 = x * rw / dw, rx1 = (x + 1) * rw / dw;
            if (rx1 <= rx0) rx1 = rx0 + 1;
            unsigned sum = 0, n = 0;
            for (int ry = ry0; ry < ry1 && ry < rh; ++ry) {
                for (int rx = rx0; rx < rx1 && rx < rw; ++rx) {
                    int sx = rot ? ry : rx;
                    int sy = rot ? (sh - 1 - rx) : ry; /* 90 degrees clockwise */
                    sum += src[sy * sw + sx];
                    n++;
                }
            }
            dst[(oy + y) * W + ox + x] = n ? (uint8_t)(sum / n) : 0xFF;
        }
    }
}

static void fit_to_page(const uint8_t *src, int sw, int sh, uint8_t *dst) { fit_to_size(src, sw, sh, dst, PAGE_W, PAGE_H); }

/* ─── PNG ──────────────────────────────────────────────────────────────────
 * Decoded a row at a time (inflate into a 32 KB window, unfilter, to gray) and
 * box-averaged down by a whole factor while it still covers min_w x min_h, so a
 * big page never needs its full size in memory. Adam7 interlaced PNGs
 * scatter into the same box-average accumulator (Harry: 19.png). */

static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

typedef struct {
    int w, h, depth, ctype, channels, bpp;   /* bpp: bytes per pixel, for unfiltering (at least 1) */
    size_t rowbytes;
    const uint8_t *pal;                      /* PLTE, 3 bytes an entry */
    int npal;
    const uint8_t *pal_alpha;                /* tRNS palette alpha, may be NULL */
    int npal_alpha;
    uint16_t trns[3];                        /* tRNS transparent sample(s), sample domain */
    bool has_trns;
    uint8_t *cur, *prev;                     /* filter byte + row */
    size_t filled;                           /* bytes of the current row so far */
    int y;                                   /* rows done */
    int f, ow, oh;                           /* scale factor, output size */
    uint32_t *acc;                           /* ow sums */
    int acc_rows;
    uint8_t *out;
    uint8_t *grow;                           /* one row in gray, full width */
    int interlace, pass, pass_w, pass_h, pass_y, total_rows;
    bool bad;   /* invalid filter type etc: decode must fail, not garble */
    void *acc2;                              /* interlaced: ow*oh sums, u16 when f<=16 */
    bool acc2_16;
    /* Strip sink (bw1 manga pages): each decoded gray row goes
     * straight to the strip renderer, no out/acc buffers at all.
     * Non-interlaced only; interlaced rows arrive out of order. */
    void (*row_sink)(void *ctx, const uint8_t *grow, int w, int y);
    void *sink_ctx;
} png_t;
static const int PNG_X0[7] = {0, 4, 0, 2, 0, 1, 0};
static const int PNG_Y0[7] = {0, 0, 4, 0, 2, 0, 1};
static const int PNG_XS[7] = {8, 8, 4, 4, 2, 2, 1};
static const int PNG_YS[7] = {8, 8, 8, 4, 4, 2, 2};
static void png_pass_setup(png_t *g)
{
    while (g->pass < 7) {
        int pw = g->w > PNG_X0[g->pass]
            ? (g->w - PNG_X0[g->pass] + PNG_XS[g->pass] - 1) / PNG_XS[g->pass] : 0;
        int ph = g->h > PNG_Y0[g->pass]
            ? (g->h - PNG_Y0[g->pass] + PNG_YS[g->pass] - 1) / PNG_YS[g->pass] : 0;
        if (pw > 0 && ph > 0) {
            g->pass_w = pw; g->pass_h = ph; g->pass_y = 0;
            g->rowbytes = ((size_t)pw * g->channels * g->depth + 7) / 8;
            /* Prior row for the pass's first row is zero: calloc
             * covers pass 0, png_row_done zeroes prev after the
             * cur/prev swap on later pass changes. */
            return;
        }
        g->pass++;
    }
    g->pass_w = g->pass_h = 0;
}

/* Output scale + size. Interlaced decoding needs an ow*oh
 * accumulator beside the output: at zoom scale a 2000x3000 Adam7
 * page wanted 6 MB of sums + 3 MB of counts and OOM-failed where
 * the same page non-interlaced (or at fit scale) decoded fine.
 * Counts are not stored (every covered cell holds exactly f*f
 * pixels, see png_interlace_finish), sums are u16 while f<=16
 * (255*16*16 fits), and the cell count is capped by raising f --
 * a slightly softer zoom beats a page that won't open. */
static void png_setup_scale(png_t *g, int min_w, int min_h)
{
    g->f = picco_img_scale_factor(g->w, g->h, min_w, min_h);
    for (;;) {
        g->ow = g->w / g->f > 0 ? g->w / g->f : 1;
        g->oh = g->h / g->f > 0 ? g->h / g->f : 1;
        /* Cap decode buffers (out + interlace sums) so a huge
         * page downscales softer instead of OOM-placeholdering
         * beside prefetch/cover decodes (13.png regression). */
        size_t bytes = (size_t)g->ow * g->oh *
                       (g->interlace ? (g->f <= 16 ? 3 : 5) : 1);
        if (bytes <= 1200000 || g->f >= g->w || g->f >= g->h) break;
        g->f++;
    }
    g->acc2_16 = g->f <= 16;
}

static void *png_alloc_acc2(png_t *g)
{
    if (!g->interlace) return NULL;
    return heap_caps_calloc((size_t)g->ow * g->oh, g->acc2_16 ? 2 : 4,
                            MALLOC_CAP_SPIRAM);
}

static void png_interlace_finish(png_t *g)
{
    int cw = (g->ow == 1 && g->w < g->f) ? g->w : g->f;
    int ch = (g->oh == 1 && g->h < g->f) ? g->h : g->f;
    uint32_t cnt = (uint32_t)(cw * ch);
    for (size_t i = 0; i < (size_t)g->ow * g->oh; i++) {
        uint32_t sum = g->acc2_16 ? ((const uint16_t *)g->acc2)[i]
                                  : ((const uint32_t *)g->acc2)[i];
        g->out[i] = cnt ? (uint8_t)(sum / cnt) : 0xFF;
    }
}

static inline uint8_t paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (uint8_t)((pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c));
}

static uint8_t png_sample(const png_t *g, const uint8_t *row, int x, int ch)
{
    if (g->depth == 8) return row[x * g->channels + ch];
    if (g->depth == 16) return row[(x * g->channels + ch) * 2];   /* the high byte */
    int bits = x * g->depth;   /* 1, 2, 4 bits: grey or palette, one channel */
    int v = (row[bits >> 3] >> (8 - g->depth - (bits & 7))) & ((1 << g->depth) - 1);
    return (uint8_t)v;
}

static void png_row_done(png_t *g)
{
    uint8_t *row = g->cur + 1;
    const uint8_t *up = g->prev + 1;
    const int bpp = g->bpp;
    bool new_pass = false;
    if (g->cur[0] > 4) g->bad = true;   /* filter types are 0-4; else corrupt */
    switch (g->cur[0]) {   /* unfilter */
    case 1: for (size_t i = bpp; i < g->rowbytes; ++i) row[i] += row[i - bpp]; break;
    case 2: for (size_t i = 0; i < g->rowbytes; ++i) row[i] += up[i]; break;
    case 3:
        for (size_t i = 0; i < g->rowbytes; ++i) row[i] += (uint8_t)(((i >= (size_t)bpp ? row[i - bpp] : 0) + up[i]) >> 1);
        break;
    case 4:
        for (size_t i = 0; i < g->rowbytes; ++i)
            row[i] += paeth(i >= (size_t)bpp ? row[i - bpp] : 0, up[i], i >= (size_t)bpp ? up[i - bpp] : 0);
        break;
    default: break;
    }
    int row_w = g->interlace ? g->pass_w : g->w;
    for (int x = 0; x < row_w; ++x) {   /* to gray, on white where there's alpha */
        int v, a = 255;
        if (g->ctype == 3) {
            int idx = png_sample(g, row, x, 0);
            /* Out-of-palette index is corrupt data: white, not a black
             * block smeared across the page. */
            const uint8_t *c = (g->pal && idx < g->npal) ? g->pal + idx * 3 : (const uint8_t *)"\xFF\xFF\xFF";
            v = (c[0] * 77 + c[1] * 150 + c[2] * 29) >> 8;
            if (g->pal_alpha && idx < g->npal_alpha) a = g->pal_alpha[idx];
        } else if (g->ctype == 2 || g->ctype == 6) {
            int r = png_sample(g, row, x, 0), gg = png_sample(g, row, x, 1), b = png_sample(g, row, x, 2);
            v = (r * 77 + gg * 150 + b * 29) >> 8;
            if (g->ctype == 6) a = png_sample(g, row, x, 3);
            else if (g->has_trns && r == g->trns[0] && gg == g->trns[1] && b == g->trns[2]) a = 0;
        } else {
            v = png_sample(g, row, x, 0);
            if (g->ctype == 0 && g->has_trns && v == g->trns[0]) a = 0;
            if (g->depth < 8) v = v * 255 / ((1 << g->depth) - 1);
            if (g->ctype == 4) a = png_sample(g, row, x, 1);
        }
        g->grow[x] = (uint8_t)((v * a + 255 * (255 - a)) / 255);
    }
    if (g->interlace) {
        int yy = PNG_Y0[g->pass] + g->pass_y * PNG_YS[g->pass];
        for (int px = 0; px < g->pass_w; ++px) {
            int xx = PNG_X0[g->pass] + px * PNG_XS[g->pass];
            /* Remainder columns/rows past ow*f/oh*f are dropped like
             * the non-interlaced path drops them: xx/f == ow used to
             * spill into the next row's first cell, smearing the
             * right edge down the left of the page. */
            if (xx / g->f >= g->ow || yy / g->f >= g->oh) continue;
            size_t oi = (size_t)(yy / g->f) * g->ow + (xx / g->f);
            if (g->acc2_16) ((uint16_t *)g->acc2)[oi] += g->grow[px];
            else ((uint32_t *)g->acc2)[oi] += g->grow[px];
        }
        if (++g->pass_y >= g->pass_h) {
            g->pass++;
            png_pass_setup(g);
            new_pass = true;
        }
    } else if (g->row_sink) {
        g->row_sink(g->sink_ctx, g->grow, g->w, g->y);
    } else if (g->y < g->oh * g->f) {   /* box-average into the output */
        for (int ox = 0; ox < g->ow; ++ox) {
            uint32_t sum = 0;
            for (int k = 0; k < g->f; ++k) sum += g->grow[ox * g->f + k];
            g->acc[ox] += sum;
        }
        if (++g->acc_rows == g->f) {
            uint8_t *o = g->out + (size_t)(g->y / g->f) * g->ow;
            for (int ox = 0; ox < g->ow; ++ox) o[ox] = (uint8_t)(g->acc[ox] / (uint32_t)(g->f * g->f));
            memset(g->acc, 0, sizeof(uint32_t) * g->ow);
            g->acc_rows = 0;
        }
    }
    uint8_t *t = g->prev; g->prev = g->cur; g->cur = t;
    /* Adam7: the first row of a pass unfilters against a zero
     * prior row, not the previous pass's last row. Zeroing prev
     * inside png_pass_setup hit the wrong buffer (it runs before
     * this swap, so it cleared the next cur) and Up/Average/Paeth
     * first rows -- and every row chained below them -- decoded
     * garbled on interlaced pages. */
    if (new_pass) memset(g->prev, 0, g->rowbytes + 1);
    g->filled = 0;
    g->y++;
}

typedef struct {
    tinfl_decompressor *d;
    uint8_t *dict;
    size_t dict_ofs;
    bool first;
} png_inflate_t;

/* Feed one input segment. Returns 1 when the image is complete
 * (rows done / stream DONE), -1 on a decompress failure, 0 when
 * more input is needed. The in/in_left pair advances past consumed bytes;
 * a nonzero remainder on return 0 is unconsumed input the caller
 * must carry into the next segment: tinfl can stop with
 * HAS_MORE_OUTPUT and zero progress at an input boundary (a
 * 100-byte-IDAT PNG stalled at row 709 when that was treated as
 * failure instead of "feed the next chunk"). */
static int png_feed(png_t *g, png_inflate_t *z, const uint8_t **in,
                    size_t *in_left)
{
    tinfl_status st = TINFL_STATUS_HAS_MORE_OUTPUT;
    while (*in_left > 0 || st == TINFL_STATUS_HAS_MORE_OUTPUT) {
        size_t in_bytes = *in_left;
        size_t out_bytes = TINFL_LZ_DICT_SIZE - z->dict_ofs;
        st = tinfl_decompress(z->d, *in, &in_bytes, z->dict,
                              z->dict + z->dict_ofs, &out_bytes,
                              (z->first ? TINFL_FLAG_PARSE_ZLIB_HEADER : 0) |
                                  TINFL_FLAG_HAS_MORE_INPUT);
        z->first = false;
        *in += in_bytes;
        *in_left -= in_bytes;
        for (size_t i = 0; i < out_bytes && g->y < g->total_rows; ++i) {
            g->cur[g->filled++] = z->dict[z->dict_ofs + i];
            if (g->filled == g->rowbytes + 1) png_row_done(g);
        }
        z->dict_ofs = (z->dict_ofs + out_bytes) & (TINFL_LZ_DICT_SIZE - 1);
        if (st != TINFL_STATUS_DONE &&
            st != TINFL_STATUS_HAS_MORE_OUTPUT &&
            st != TINFL_STATUS_NEEDS_MORE_INPUT) {
            /* Corrupt stream (incl. Adler mismatch at the tail):
             * bad even if every row already filled, so a flipped
             * IDAT byte placeholders instead of rendering garbled
             * (render-budget poison fixture, 2026-12-25). */
            g->bad = true;
            return -1;
        }
        /* Rows done is not stream done: keep feeding until DONE
         * so the zlib Adler tail is actually verified. Callers
         * still accept rows-complete at end of IDATs. */
        if (st == TINFL_STATUS_DONE) return 1;
        if (in_bytes == 0 && out_bytes == 0) return 0;   /* feed more */
    }
    return 0;
}

static uint8_t *png_decode_gray(const uint8_t *png, size_t len, int min_w, int min_h, int *ow, int *oh, bool *oom)
{
    if (oom) *oom = false;
    static const uint8_t SIG[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (len < 33 || memcmp(png, SIG, 8) != 0 || memcmp(png + 12, "IHDR", 4) != 0 ||
        be32(png + 8) != 13 || png[26] != 0 || png[27] != 0) return NULL;
    png_t g = {0};
    g.w = (int)be32(png + 16);
    g.h = (int)be32(png + 20);
    g.depth = png[24];
    g.ctype = png[25];
    bool depth_ok = g.depth == 1 || g.depth == 2 || g.depth == 4 ||
                    g.depth == 8 || g.depth == 16;
    bool ctype_ok = g.ctype == 0 || g.ctype == 2 || g.ctype == 3 ||
                    g.ctype == 4 || g.ctype == 6;
    if (g.ctype != 0 && g.ctype != 3 && g.depth < 8) depth_ok = false;
    if (g.ctype == 3 && g.depth > 8) depth_ok = false;
    g.interlace = png[28] == 1;
    if (png[28] > 1 || g.w <= 0 || g.h <= 0 || g.w > 16384 ||
        g.h > 16384 || !depth_ok || !ctype_ok) {
        ESP_LOGW(TAG, "PNG %dx%d depth %d type %d %s: not supported",
                 g.w, g.h, g.depth, g.ctype,
                 png[28] ? "bad interlace" : "");
        return NULL;
    }
    g.channels = g.ctype == 2 ? 3 : g.ctype == 4 ? 2 : g.ctype == 6 ? 4 : 1;
    g.bpp = (g.channels * g.depth + 7) / 8;
    g.rowbytes = ((size_t)g.w * g.channels * g.depth + 7) / 8;
    ESP_LOGI(TAG, "PNG %dx%d depth %d type %d interlace %d",
             g.w, g.h, g.depth, g.ctype, g.interlace);

    /* Palette/tRNS scan (they precede IDAT). The IDATs themselves
     * are fed to inflate in place below: joining them into a second
     * whole-stream copy doubled a large page's RAM beside the
     * extracted image (a 5 MB CBZ PNG needed 10 MB) and OOM-failed. */
    bool have_idat = false;
    for (size_t p = 8; p + 12 <= len;) {
        uint32_t n = be32(png + p);
        if (!picco_fmt_chunk_fits(len, p, n)) break;
        if (!memcmp(png + p + 4, "IDAT", 4) && n > 0) have_idat = true;
        if (!memcmp(png + p + 4, "PLTE", 4)) { g.pal = png + p + 8; g.npal = (int)(n / 3); }
        if (!memcmp(png + p + 4, "tRNS", 4)) {
            if (g.ctype == 3) { g.pal_alpha = png + p + 8; g.npal_alpha = (int)n; }
            else if (g.ctype == 0 && n >= 2) {
                uint16_t v = (uint16_t)((png[p + 8] << 8) | png[p + 9]);
                g.trns[0] = g.depth == 16 ? (uint16_t)(v >> 8) : v;
                g.has_trns = true;
            } else if (g.ctype == 2 && n >= 6) {
                for (int k = 0; k < 3; ++k) {
                    uint16_t v = (uint16_t)((png[p + 8 + 2 * k] << 8) | png[p + 9 + 2 * k]);
                    g.trns[k] = g.depth == 16 ? (uint16_t)(v >> 8) : v;
                }
                g.has_trns = true;
            }
        }
        if (!memcmp(png + p + 4, "IEND", 4)) break;
        p += 12 + n;
    }
    if (g.ctype == 3 && !g.pal) return NULL;   /* palette image with no palette: white page, not a decode */
    if (!have_idat) return NULL;

    png_setup_scale(&g, min_w, min_h);
    g.cur = (uint8_t *)heap_caps_calloc(1, g.rowbytes + 1, MALLOC_CAP_SPIRAM);
    g.prev = (uint8_t *)heap_caps_calloc(1, g.rowbytes + 1, MALLOC_CAP_SPIRAM);
    g.grow = (uint8_t *)heap_caps_malloc((size_t)g.w, MALLOC_CAP_SPIRAM);
    g.acc = (uint32_t *)heap_caps_calloc((size_t)g.ow, sizeof(uint32_t), MALLOC_CAP_SPIRAM);
    g.out = (uint8_t *)heap_caps_malloc((size_t)g.ow * g.oh, MALLOC_CAP_SPIRAM);
    if (g.interlace) {
        g.acc2 = png_alloc_acc2(&g);
        g.pass = 0;
        /* cur/prev sized for the full row; passes only shrink. */
        png_pass_setup(&g);
        g.total_rows = 0;
        for (int i = 0; i < 7; i++) {
            int pw = g.w > PNG_X0[i] ? (g.w - PNG_X0[i] + PNG_XS[i] - 1) / PNG_XS[i] : 0;
            int ph = g.h > PNG_Y0[i] ? (g.h - PNG_Y0[i] + PNG_YS[i] - 1) / PNG_YS[i] : 0;
            if (pw > 0) g.total_rows += ph;
        }
    } else {
        g.total_rows = g.h;
    }
    uint8_t *dict = (uint8_t *)heap_caps_malloc(TINFL_LZ_DICT_SIZE + 8, MALLOC_CAP_SPIRAM);
    tinfl_decompressor *d = (tinfl_decompressor *)heap_caps_malloc(sizeof(*d) + 1024, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool ok = false;
    if (!(g.cur && g.prev && g.grow && g.acc && g.out && dict && d &&
          (!g.interlace || g.acc2)) && oom)
        *oom = true;   /* alloc failure, not a bad page: caller retries */
    if (g.cur && g.prev && g.grow && g.acc && g.out && dict && d &&
        (!g.interlace || g.acc2)) {
        memset(g.out, 0xFF, (size_t)g.ow * g.oh);
        tinfl_init(d);
        png_inflate_t z = {.d = d, .dict = dict, .dict_ofs = 0, .first = true};
        /* Staging buffer: an unconsumed tail from one IDAT is
         * concatenated with the next IDAT's head before feeding,
         * so no bytes are dropped at chunk boundaries. */
        uint8_t *stage = (uint8_t *)heap_caps_malloc(16384, MALLOC_CAP_SPIRAM);
        if (!stage && oom) *oom = true;
        size_t stage_len = 0;
        bool done = !stage;
        for (size_t p = 8; p + 12 <= len && !done;) {
            uint32_t n = be32(png + p);
            if (!picco_fmt_chunk_fits(len, p, n)) break;
            if (!memcmp(png + p + 4, "IEND", 4)) break;
            if (!memcmp(png + p + 4, "IDAT", 4) && n > 0) {
                size_t off = 0;
                while (!done && (off < n || stage_len > 0)) {
                    size_t take = n - off;
                    if (take > 16384 - stage_len) take = 16384 - stage_len;
                    memcpy(stage + stage_len, png + p + 8 + off, take);
                    stage_len += take;
                    off += take;
                    const uint8_t *in = stage;
                    size_t in_left = stage_len;
                    int rc = png_feed(&g, &z, &in, &in_left);
                    if (rc != 0) { done = true; break; }
                    if (in_left == stage_len && off >= n) break;  /* tail waits for next IDAT */
                    if (in_left == stage_len) { done = true; break; }  /* full stage, no progress: corrupt */
                    memmove(stage, in, in_left);
                    stage_len = in_left;
                    if (off >= n && stage_len > 0) break;   /* tail waits for next IDAT */
                }
            }
            p += 12 + n;
        }
        free(stage);
        ok = g.y >= g.total_rows && !g.bad;
    }
    if (ok && g.interlace) png_interlace_finish(&g);
    free(d); free(dict); free(g.cur); free(g.prev); free(g.grow); free(g.acc);
    free(g.acc2);
    if (!ok) {
        ESP_LOGW(TAG, "PNG %dx%d depth %d type %d interlace %d didn't decode (%d of %d rows)", g.w, g.h, g.depth, g.ctype, g.interlace, g.y, g.total_rows);
        free(g.out);
        return NULL;
    }
    *ow = g.ow;
    *oh = g.oh;
    return g.out;
}

/* A JPEG or a PNG, to gray (see jpeg_decode_gray / png_decode_gray). */
static uint8_t *image_decode_gray(const uint8_t *img, size_t len, int min_w, int min_h, int *ow, int *oh, bool *oom)
{
    if (len >= 8 && img[0] == 0x89 && img[1] == 'P') return png_decode_gray(img, len, min_w, min_h, ow, oh, oom);
    return jpeg_decode_gray(img, len, min_w, min_h, ow, oh, oom);
}

esp_err_t picco_fmt_jpeg_page(const uint8_t *jpg, size_t len, uint8_t *gray)
{
    if (!jpg || !gray) return ESP_ERR_INVALID_ARG;
    int w = 0, h = 0;
    bool oom = false;
    uint8_t *tmp = image_decode_gray(jpg, len, PAGE_W, PAGE_W, &w, &h, &oom);
    if (!tmp) return oom ? ESP_ERR_NO_MEM : ESP_FAIL;
    fit_to_page(tmp, w, h, gray);
    free(tmp);
    return ESP_OK;
}


static void png_strip_sink(void *ctx, const uint8_t *grow, int w, int y)
{
    picco_strip_rows((picco_strip_t *)ctx, grow, w, y, 1);
}

static esp_err_t png_file_common(const char *path, uint8_t *gray,
                                 int W, int H, uint8_t *bw1)
{
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    uint8_t hdr[33];
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr) ||
        memcmp(hdr, "\x89PNG\r\n\x1a\n", 8) != 0 ||
        memcmp(hdr + 12, "IHDR", 4) != 0 || be32(hdr + 8) != 13 ||
        hdr[26] != 0 || hdr[27] != 0) {
        fclose(f);
        return ESP_ERR_NOT_SUPPORTED;
    }
    png_t g = {0};
    g.w = (int)be32(hdr + 16);
    g.h = (int)be32(hdr + 20);
    g.depth = hdr[24];
    g.ctype = hdr[25];
    g.interlace = hdr[28] == 1;
    bool depth_ok = g.depth == 1 || g.depth == 2 || g.depth == 4 ||
                    g.depth == 8 || g.depth == 16;
    bool ctype_ok = g.ctype == 0 || g.ctype == 2 || g.ctype == 3 ||
                    g.ctype == 4 || g.ctype == 6;
    if (g.ctype != 0 && g.ctype != 3 && g.depth < 8) depth_ok = false;
    if (g.ctype == 3 && g.depth > 8) depth_ok = false;
    ESP_LOGI(TAG, "PNG file %s %dx%d depth %d type %d interlace %d",
             path, g.w, g.h, g.depth, g.ctype, g.interlace);
    if (hdr[28] > 1 || g.w <= 0 || g.h <= 0 || g.w > 16384 ||
        g.h > 16384 || !depth_ok || !ctype_ok) {
        fclose(f);
        return ESP_ERR_NOT_SUPPORTED;
    }
    g.channels = g.ctype == 2 ? 3 : g.ctype == 4 ? 2 : g.ctype == 6 ? 4 : 1;
    g.bpp = (g.channels * g.depth + 7) / 8;
    g.rowbytes = ((size_t)g.w * g.channels * g.depth + 7) / 8;
    /* Strip (bw1) mode: rows arrive in order into the 48K bitmap,
     * tens of KB total -- the gray path's 384K page + decode
     * buffers OOMed at ~135K free PSRAM and Harry's PNG pages
     * placeholdered / crash-looped (2026-12-23). Interlaced rows
     * arrive out of order and landscape spreads rotate, so both
     * refuse to the checked gray path; a row wider than 16K of
     * raw samples does too. 16K is the render-budget bound
     * (boss pass bar, test_picco_render_budget): cur+prev 32K +
     * grow 16K + tinfl dict 32K + inbuf 16K + strip/palette
     * stays under the 128K transient cap (48K bw1 separate);
     * at 32K rows the same sum breaks it. */
    picco_strip_t strip;
    bool strip_ok = false;
    if (bw1) {
        if (g.interlace || g.w > g.h * 12 / 10 || g.rowbytes > 16384) {
            fclose(f);
            return ESP_ERR_NOT_SUPPORTED;
        }
        strip_ok = picco_strip_init(&strip, bw1, g.w, g.h);
        if (!strip_ok) { fclose(f); return ESP_ERR_NO_MEM; }
        g.f = 1; g.ow = g.w; g.oh = g.h;
        g.row_sink = png_strip_sink;
        g.sink_ctx = &strip;
    } else {
        png_setup_scale(&g, W, W);
    }
    g.cur = (uint8_t *)heap_caps_calloc(1, g.rowbytes + 1, MALLOC_CAP_SPIRAM);
    g.prev = (uint8_t *)heap_caps_calloc(1, g.rowbytes + 1, MALLOC_CAP_SPIRAM);
    g.grow = (uint8_t *)heap_caps_malloc((size_t)g.w, MALLOC_CAP_SPIRAM);
    if (!bw1) {
        g.acc = (uint32_t *)heap_caps_calloc((size_t)g.ow, sizeof(uint32_t), MALLOC_CAP_SPIRAM);
        g.out = (uint8_t *)heap_caps_malloc((size_t)g.ow * g.oh, MALLOC_CAP_SPIRAM);
    }
    uint8_t *pal = NULL;
    uint8_t *pal_alpha = NULL;
    uint8_t *dict = (uint8_t *)heap_caps_malloc(TINFL_LZ_DICT_SIZE + 8, MALLOC_CAP_SPIRAM);
    uint8_t *inbuf = (uint8_t *)heap_caps_malloc(16384, MALLOC_CAP_SPIRAM);
    tinfl_decompressor *d = (tinfl_decompressor *)heap_caps_malloc(sizeof(*d) + 1024, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool ok = false;
    if (g.interlace) {
        g.acc2 = png_alloc_acc2(&g);
        g.pass = 0;
        png_pass_setup(&g);
        g.total_rows = 0;
        for (int i = 0; i < 7; i++) {
            int pw = g.w > PNG_X0[i] ? (g.w - PNG_X0[i] + PNG_XS[i] - 1) / PNG_XS[i] : 0;
            int ph = g.h > PNG_Y0[i] ? (g.h - PNG_Y0[i] + PNG_YS[i] - 1) / PNG_YS[i] : 0;
            if (pw > 0) g.total_rows += ph;
        }
    } else {
        g.total_rows = g.h;
    }
    /* Alloc failure is OOM, not a bad file: the caller frees its
     * prefetch cache and retries instead of showing "couldn't
     * show this page" for a good PNG (Harry 2026-12-20). */
    bool oom = !(g.cur && g.prev && g.grow &&
                 (bw1 || (g.acc && g.out)) && dict &&
                 inbuf && d && (!g.interlace || g.acc2));
    if (!oom) {
        if (g.out) memset(g.out, 0xFF, (size_t)g.ow * g.oh);
        tinfl_init(d);
        png_inflate_t z = {.d = d, .dict = dict, .dict_ofs = 0, .first = true};
        size_t stage_len = 0;   /* unconsumed tail kept in inbuf */
        bool done = false;
        fseek(f, 8 + 25, SEEK_SET);   /* past signature + IHDR chunk */
        while (!done) {
            uint8_t ch[8];
            if (fread(ch, 1, 8, f) != 8) break;
            uint32_t n = be32(ch);
            if (!memcmp(ch + 4, "IEND", 4)) break;
            if (!memcmp(ch + 4, "PLTE", 4) && n <= 768) {
                free(pal);   /* a second PLTE must not leak the first */
                pal = (uint8_t *)heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM);
                g.pal = NULL;
                g.npal = 0;
                if (pal && fread(pal, 1, n, f) == n) {
                    g.pal = pal;
                    g.npal = (int)(n / 3);
                } else break;
            } else if (!memcmp(ch + 4, "tRNS", 4) && n <= 768) {
                uint8_t tr[768];
                if (fread(tr, 1, n, f) != n) break;
                if (g.ctype == 3) {
                    free(pal_alpha);
                    pal_alpha = (uint8_t *)heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM);
                    if (pal_alpha) {
                        memcpy(pal_alpha, tr, n);
                        g.pal_alpha = pal_alpha;
                        g.npal_alpha = (int)n;
                    }
                } else if (g.ctype == 0 && n >= 2) {
                    uint16_t v = (uint16_t)((tr[0] << 8) | tr[1]);
                    g.trns[0] = g.depth == 16 ? (uint16_t)(v >> 8) : v;
                    g.has_trns = true;
                } else if (g.ctype == 2 && n >= 6) {
                    for (int k = 0; k < 3; ++k) {
                        uint16_t v = (uint16_t)((tr[2 * k] << 8) | tr[2 * k + 1]);
                        g.trns[k] = g.depth == 16 ? (uint16_t)(v >> 8) : v;
                    }
                    g.has_trns = true;
                }
            } else if (!memcmp(ch + 4, "IDAT", 4)) {
                if (g.ctype == 3 && !g.pal) { g.bad = true; break; }
                uint32_t rem = n;
                while (!done && (rem > 0 || stage_len > 0)) {
                    if (rem > 0 && stage_len < 16384) {
                        size_t want = rem > 16384 - stage_len
                                          ? 16384 - stage_len : rem;
                        size_t got = fread(inbuf + stage_len, 1, want, f);
                        if (!got) { rem = 0; break; }
                        rem -= (uint32_t)got;
                        stage_len += got;
                    }
                    const uint8_t *in = inbuf;
                    size_t in_left = stage_len;
                    int rc = png_feed(&g, &z, &in, &in_left);
                    if (rc != 0) { done = true; break; }
                    if (in_left == stage_len && rem == 0) break;  /* tail waits for next IDAT */
                    if (in_left == stage_len) { done = true; break; }  /* full stage, no progress */
                    memmove(inbuf, in, in_left);
                    stage_len = in_left;
                    if (rem == 0 && stage_len > 0) break;   /* tail waits for next IDAT */
                }
                if (rem > 0) fseek(f, (long)rem, SEEK_CUR);
            } else {
                fseek(f, (long)n, SEEK_CUR);
            }
            fseek(f, 4, SEEK_CUR);   /* CRC */
            if (g.y >= g.total_rows) done = true;
        }
        ok = g.y >= g.total_rows && !g.bad;
        if (ok && bw1) ok = picco_strip_finish(&strip);
        if (ok && g.interlace) png_interlace_finish(&g);
        if (!ok)
            ESP_LOGW(TAG, "PNG file %dx%d depth %d type %d interlace %d "
                          "didn't decode (%d of %d rows) png_reason=%s",
                     g.w, g.h, g.depth, g.ctype, g.interlace, g.y,
                     g.total_rows,
                     g.bad ? "bad_filter_or_palette" : "short_rows");
    }
    fclose(f);
    free(pal); free(pal_alpha); free(d); free(dict); free(inbuf);
    free(g.cur); free(g.prev); free(g.grow); free(g.acc);
    free(g.acc2);
    if (strip_ok) picco_strip_free(&strip);
    if (!ok) {
        free(g.out);
        return oom ? ESP_ERR_NO_MEM : ESP_FAIL;
    }
    if (!bw1) fit_to_size(g.out, g.ow, g.oh, gray, W, H);
    free(g.out);
    return ESP_OK;
}

esp_err_t picco_fmt_png_file_sized(const char *path, uint8_t *gray, int W, int H)
{
    if (!path || !gray) return ESP_ERR_INVALID_ARG;
    return png_file_common(path, gray, W, H, NULL);
}

esp_err_t picco_fmt_png_file_bw1(const char *path, uint8_t *bw1)
{
    if (!path || !bw1) return ESP_ERR_INVALID_ARG;
    return png_file_common(path, NULL, PAGE_W, PAGE_H, bw1);
}

esp_err_t picco_fmt_image_sized(const uint8_t *img, size_t len, uint8_t *gray, int W, int H)
{
    if (!img || !gray) return ESP_ERR_INVALID_ARG;
    int w = 0, h = 0;
    bool oom = false;
    uint8_t *tmp = image_decode_gray(img, len, W, W, &w, &h, &oom);
    /* OOM is not a bad page: show_manga_page drops its prefetch
     * cache and retries on NO_MEM, but a plain FAIL went straight
     * to "couldn't show this page" for JPEG/CBZ pages. */
    if (!tmp) return oom ? ESP_ERR_NO_MEM : ESP_FAIL;
    fit_to_size(tmp, w, h, gray, W, H);
    free(tmp);
    return ESP_OK;
}

/* JPEG streamed from SD: comics JPEGs loaded whole (up to 6 MB)
 * beside decode buffers OOMed PSRAM (Garfield, Harry 2026-12-22).
 * tjpgd pulls through jpg_in, so only pool + fitted gray live. */
esp_err_t picco_fmt_jpeg_file_sized(const char *path, uint8_t *gray,
                                    int W, int H)
{
    if (!path || !gray) return ESP_ERR_INVALID_ARG;
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    uint8_t magic[2] = {0, 0};
    if (fread(magic, 1, 2, f) != 2 || magic[0] != 0xFF ||
        magic[1] != 0xD8) {
        fclose(f);
        return ESP_ERR_NOT_SUPPORTED;
    }
    fseek(f, 0, SEEK_SET);
    const size_t pool_sz = 32 * 1024;
    void *pool = heap_caps_malloc(pool_sz,
                                  MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!pool)
        pool = heap_caps_malloc(pool_sz,
                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pool) { fclose(f); return ESP_ERR_NO_MEM; }
    jpg_ctx_t ctx = {.file = f};
    JDEC jd;
    esp_err_t err = ESP_FAIL;
    if (jd_prepare(&jd, jpg_in, pool, pool_sz, &ctx) == JDR_OK) {
        uint8_t scale = 0;
        while (scale < 3 &&
               (((jd.width >> (scale + 1)) >= W &&
                 (jd.height >> (scale + 1)) >= W) ||
                (long)(jd.width >> scale) * (jd.height >> scale) >
                    PICCO_JPEG_GRAY_MAX_AREA))
            scale++;
        ctx.gw = jd.width >> scale;
        ctx.gh = jd.height >> scale;
        /* Over the area cap at 1/8: err stays ESP_FAIL (undecodable),
         * never NO_MEM, so comics marks it bad instead of retrying
         * the identical deterministic failure as transient. */
        if (picco_jpeg_gray_fits(ctx.gw, ctx.gh)) {
            uint8_t *tmp = heap_caps_malloc((size_t)ctx.gw * ctx.gh,
                                            MALLOC_CAP_SPIRAM |
                                                MALLOC_CAP_8BIT);
            if (!tmp) err = ESP_ERR_NO_MEM;
            else {
                ctx.gray = tmp;
                memset(tmp, 0xFF, (size_t)ctx.gw * ctx.gh);
                if (jd_decomp(&jd, jpg_out, scale) == JDR_OK) {
                    fit_to_size(tmp, ctx.gw, ctx.gh, gray, W, H);
                    err = ESP_OK;
                }
                free(tmp);
            }
        }
    }
    free(pool);
    fclose(f);
    return err;
}

typedef struct {
    FILE *file;
    picco_strip_t strip;
    uint8_t *rows;      /* one MCU strip of gray, gw x 16 */
    int gw, gh;
    int strip_top;      /* source row rows[0] holds, -1 = empty */
    bool bad;
} jpg_bw1_ctx_t;

static size_t jpg_bw1_in(JDEC *jd, uint8_t *buf, size_t n)
{
    jpg_bw1_ctx_t *c = (jpg_bw1_ctx_t *)jd->device;
    if (!buf) return fseek(c->file, (long)n, SEEK_CUR) == 0 ? n : 0;
    return fread(buf, 1, n, c->file);
}

static void jpg_bw1_flush(jpg_bw1_ctx_t *c)
{
    if (c->strip_top < 0) return;
    int rows = c->gh - c->strip_top;
    if (rows > 16) rows = 16;
    if (rows > 0) picco_strip_rows(&c->strip, c->rows, c->gw,
                                   c->strip_top, rows);
    c->strip_top = -1;
}

static UINT jpg_bw1_out(JDEC *jd, void *bitmap, JRECT *rect)
{
    jpg_bw1_ctx_t *c = (jpg_bw1_ctx_t *)jd->device;
    const uint8_t *px = (const uint8_t *)bitmap;   /* RGB888 */
    int top = (rect->top / 16) * 16;
    if (c->strip_top >= 0 && top != c->strip_top) jpg_bw1_flush(c);
    if (c->strip_top < 0) {
        c->strip_top = top;
        memset(c->rows, 0xFF, (size_t)c->gw * 16);
    }
    for (int y = rect->top; y <= rect->bottom; ++y) {
        int ry = y - top;
        for (int x = rect->left; x <= rect->right; ++x, px += 3) {
            if (ry < 0 || ry >= 16 || x < 0 || x >= c->gw) continue;
            c->rows[ry * c->gw + x] =
                (uint8_t)((px[0] * 77 + px[1] * 150 + px[2] * 29) >> 8);
        }
    }
    return 1;
}

esp_err_t picco_fmt_jpeg_file_bw1(const char *path, uint8_t *bw1)
{
    if (!path || !bw1) return ESP_ERR_INVALID_ARG;
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    /* EXIF orientation lives in the head; rotated pages need the
     * gray path's reorientation, so refuse them here. */
    uint8_t *head = (uint8_t *)heap_caps_malloc(32768, MALLOC_CAP_SPIRAM);
    if (!head) { fclose(f); return ESP_ERR_NO_MEM; }
    size_t hn = fread(head, 1, 32768, f);
    bool jpeg = hn >= 2 && head[0] == 0xFF && head[1] == 0xD8;
    /* 0 = walk cut off by the 32 KB head (EXIF APP1 with thumbnail,
     * or EXIF after a large ICC segment): orientation unknown, so
     * refuse and let the gray path reorient from the whole file
     * instead of rendering a sideways page upright here. */
    int ori = jpeg ? picco_jpeg_exif_orientation_head(head, hn) : 1;
    free(head);
    if (!jpeg) { fclose(f); return ESP_ERR_NOT_SUPPORTED; }
    if (ori != 1) { fclose(f); return ESP_ERR_NOT_SUPPORTED; }
    fseek(f, 0, SEEK_SET);
    const size_t pool_sz = 32 * 1024;
    void *pool = heap_caps_malloc(pool_sz,
                                  MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!pool)
        pool = heap_caps_malloc(pool_sz,
                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pool) { fclose(f); return ESP_ERR_NO_MEM; }
    jpg_bw1_ctx_t ctx = {.file = f, .strip_top = -1};
    JDEC jd;
    esp_err_t err = ESP_FAIL;
    if (jd_prepare(&jd, jpg_bw1_in, pool, pool_sz, &ctx) != JDR_OK) {
        err = ESP_ERR_NOT_SUPPORTED;   /* progressive etc: gray path */
    } else if (jd.width > jd.height * 12 / 10) {
        err = ESP_ERR_NOT_SUPPORTED;   /* landscape spread: gray rotates */
    } else {
        uint8_t scale = 0;
        while (scale < 3 &&
               ((jd.width >> (scale + 1)) >= PAGE_W &&
                (jd.height >> (scale + 1)) >= PAGE_W))
            scale++;
        while (scale < 3 && (jd.width >> scale) > 2048) scale++;
        ctx.gw = jd.width >> scale;
        ctx.gh = jd.height >> scale;
        if (picco_strip_refuses_landscape(ctx.gw, ctx.gh)) {
            /* Scaled truncation crossed 1.2: gray path, not OOM. */
            err = ESP_ERR_NOT_SUPPORTED;
            free(pool);
            fclose(f);
            return err;
        }
        ctx.rows = (uint8_t *)heap_caps_malloc((size_t)ctx.gw * 16,
                                               MALLOC_CAP_SPIRAM);
        if (ctx.gw <= 0 || ctx.gh <= 0) {
            err = ESP_ERR_NOT_SUPPORTED;   /* deterministic dims, gray fallback */
        } else if (!ctx.rows) {
            err = ESP_ERR_NO_MEM;
        } else if (!picco_strip_init(&ctx.strip, bw1, ctx.gw, ctx.gh)) {
            err = ESP_ERR_NO_MEM;
        } else {
            if (jd_decomp(&jd, jpg_bw1_out, scale) == JDR_OK) {
                jpg_bw1_flush(&ctx);
                err = picco_strip_finish(&ctx.strip) ? ESP_OK : ESP_FAIL;
            }
            picco_strip_free(&ctx.strip);
        }
        free(ctx.rows);
    }
    free(pool);
    fclose(f);
    return err;
}

esp_err_t picco_cbz_render_page_sized(int idx, uint8_t *gray, int W, int H)
{
    if (idx < 0 || idx >= s_cbz_count || !gray) return ESP_ERR_INVALID_ARG;
    const picco_zip_entry_t *e = &s_cbz.ents[s_cbz_pages[idx]];
    if (!(has_ext(e->name, ".jpg") || has_ext(e->name, ".jpeg") ||
        has_ext(e->name, ".jfif") || has_ext(e->name, ".jpe") ||
        has_ext(e->name, ".png"))) {
        memset(gray, 0xFF, (size_t)W * H);
        return ESP_ERR_NOT_SUPPORTED;
    }
    size_t len = 0;
    bool extract_oom = false;
    uint8_t *img = picco_zip_extract_oom(&s_cbz, s_cbz_pages[idx], &len,
                                         &extract_oom);
    /* A corrupt/oversize/encrypted entry is a bad page, not OOM:
     * NO_MEM made manga_decode_page drop its prefetch cache and
     * cover thumbs and retry the same deterministic failure 4x,
     * and render_unseen exempts NO_MEM so the chapter could
     * finish over the unseen placeholder. */
    if (!img) return extract_oom ? ESP_ERR_NO_MEM : ESP_FAIL;
    esp_err_t err = picco_fmt_image_sized(img, len, gray, W, H);
    free(img);
    return err;
}

esp_err_t picco_cbz_render_page(int idx, uint8_t *gray)
{
    if (idx < 0 || idx >= s_cbz_count || !gray) return ESP_ERR_INVALID_ARG;
    const picco_zip_entry_t *e = &s_cbz.ents[s_cbz_pages[idx]];
    if (!(has_ext(e->name, ".jpg") || has_ext(e->name, ".jpeg") ||
        has_ext(e->name, ".jfif") || has_ext(e->name, ".jpe") ||
        has_ext(e->name, ".png"))) {
        ESP_LOGW(TAG, "unsupported page format (convert to JPEG or PNG): %s", e->name);
        memset(gray, 0xFF, PAGE_W * PAGE_H);
        return ESP_ERR_NOT_SUPPORTED;
    }
    size_t len = 0;
    bool extract_oom = false;
    uint8_t *jpg = picco_zip_extract_oom(&s_cbz, s_cbz_pages[idx], &len,
                                         &extract_oom);
    if (!jpg) return extract_oom ? ESP_ERR_NO_MEM : ESP_FAIL;
    int w = 0, h = 0;
    bool oom = false;
    uint8_t *tmp = image_decode_gray(jpg, len, PAGE_W, PAGE_W, &w, &h, &oom);
    free(jpg);
    if (!tmp) return oom ? ESP_ERR_NO_MEM : ESP_FAIL;
    fit_to_page(tmp, w, h, gray);
    free(tmp);
    return ESP_OK;
}

/* Chapters inside a .cbz are its folders: ch01/001.jpg, ch02/001.jpg... */
static size_t dir_prefix_len(const char *name)
{
    const char *slash = strrchr(name, '/');
    return slash ? (size_t)(slash - name) : 0;
}

static bool same_dir(int a, int b)
{
    const char *na = s_cbz.ents[s_cbz_pages[a]].name, *nb = s_cbz.ents[s_cbz_pages[b]].name;
    size_t la = dir_prefix_len(na), lb = dir_prefix_len(nb);
    return la == lb && strncmp(na, nb, la) == 0;
}

int picco_cbz_chapter_page(int page, int dir)
{
    if (s_cbz_count <= 0) return 0;
    if (page < 0) page = 0;
    if (page >= s_cbz_count) page = s_cbz_count - 1;
    bool one_dir = same_dir(0, s_cbz_count - 1);
    if (one_dir) {
        int t = page + (dir > 0 ? 10 : -10);
        return t < 0 ? 0 : (t >= s_cbz_count ? s_cbz_count - 1 : t);
    }
    if (dir > 0) {
        for (int i = page + 1; i < s_cbz_count; ++i) {
            if (!same_dir(i, page)) return i;
        }
        return page;
    }
    int start = page;
    while (start > 0 && same_dir(start - 1, page)) start--;
    if (page - start > 1 || start == 0) return start;   /* into this chapter: back to its start */
    int prev = start - 1;
    while (prev > 0 && same_dir(prev - 1, start - 1)) prev--;
    return prev;
}

/* ─── Covers ─────────────────────────────────────────────────────────────── */

static uint8_t *epub_cover_jpeg(const char *path, size_t *out_len, bool *oom)
{
    picco_zip_t z;
    esp_err_t ze = picco_zip_open(&z, path);
    if (ze != ESP_OK) { if (oom && ze == ESP_ERR_NO_MEM) *oom = true; return NULL; }
    uint8_t *container = NULL, *opf = NULL, *img = NULL;
    int ci = picco_zip_find(&z, "META-INF/container.xml");
    size_t container_len = 0;
    if (ci < 0 || !(container = picco_zip_extract_oom(&z, ci, &container_len, oom))) goto done;
    container = xml_to_utf8(container, container_len);
    if (!container) { if (oom) *oom = true; goto done; }
    char opf_path[256] = {0};
    if (!epub_rootfile_path((const char *)container, opf_path, sizeof(opf_path))) goto done;
    {
        char decoded[256];
        join_path("", opf_path, decoded, sizeof(decoded));
        strlcpy(opf_path, decoded, sizeof(opf_path));
    }
    int oi = picco_zip_find(&z, opf_path);
    size_t opf_len = 0;
    if (oi < 0 || !(opf = picco_zip_extract_oom(&z, oi, &opf_len, oom))) goto done;
    opf = xml_to_utf8(opf, opf_len);
    if (!opf) { if (oom) *oom = true; goto done; }
    char opf_dir[256];
    path_dir(opf_path, opf_dir, sizeof(opf_dir));

    /* EPUB 2: <meta name="cover" content="ID">; EPUB 3: properties="cover-image";
     * else an image item whose id or href says "cover"; else any
     * JPEG/PNG image item. Each pass tries candidates in manifest
     * order until one extracts AND decodes: a designated cover that
     * is progressive/missing/corrupt must not hide a usable image
     * behind it (the old single-pick returned no cover at all). */
    char cover_id[128] = {0};
    for (const char *m = find_tag((const char *)opf, "meta"); m; m = find_tag(m + 1, "meta")) {
        const char *me = tag_end(m);
        char name[32];
        if (me && tag_attr(m, me, "name", name, sizeof(name)) && strcasecmp(name, "cover") == 0 &&
            tag_attr(m, me, "content", cover_id, sizeof(cover_id)))
            break;
    }
    int tried[8];
    int attempts = 0;
    for (int pass = 0; pass < 3 && !img && attempts < 8; pass++) {
        int ordinal = -1;
        for (const char *it = find_tag((const char *)opf, "item"); it && !img && attempts < 8;
             it = find_tag(it + 1, "item")) {
            const char *ie = tag_end(it);
            if (!ie) break;
            ordinal++;
            char id[128] = {0}, props[64] = {0}, h[256] = {0}, type[48] = {0};
            tag_attr(it, ie, "id", id, sizeof(id));
            tag_attr(it, ie, "properties", props, sizeof(props));
            tag_attr(it, ie, "href", h, sizeof(h));
            tag_attr(it, ie, "media-type", type, sizeof(type));
            /* An SVG/WebP cover can't decode: don't let it block the
             * fallback scan for a JPEG/PNG cover behind it. */
            if (!(has_ext(h, ".jpg") || has_ext(h, ".jpeg") || has_ext(h, ".jfif") || has_ext(h, ".jpe") || has_ext(h, ".png")))
                continue;
            bool designated = (cover_id[0] && strcmp(id, cover_id) == 0) ||
                              strstr(props, "cover-image") != NULL;
            bool named = (strncasecmp(type, "image/jp", 8) == 0 ||
                          strncasecmp(type, "image/png", 9) == 0) &&
                         (strcasestr(id, "cover") || strcasestr(h, "cover"));
            if ((pass == 0 && !designated) || (pass == 1 && !named))
                continue;
            bool seen = false;
            for (int t = 0; t < attempts; t++)
                if (tried[t] == ordinal) seen = true;
            if (seen) continue;
            tried[attempts++] = ordinal;
            char full[288];
            join_path(opf_dir, h, full, sizeof(full));
            int hi = picco_zip_find(&z, full);
            if (hi < 0 || z.ents[hi].usize > 8u * 1024u * 1024u) continue;
            size_t len = 0;
            img = picco_zip_extract_oom(&z, hi, &len, oom);
            if (!img && oom && *oom) goto done;   /* no substitute cover baked */
            if (img && !picco_fmt_image_decodable(img, len)) {
                free(img);
                img = NULL;
            } else if (img && out_len) {
                *out_len = len;
            }
        }
    }
done:
    free(container);
    free(opf);
    picco_zip_close(&z);
    return img;
}

static uint8_t *cbz_first_jpeg(const char *path, size_t *out_len, bool *oom)
{
    picco_zip_t z;
    esp_err_t ze = picco_zip_open(&z, path);
    if (ze != ESP_OK) { if (oom && ze == ESP_ERR_NO_MEM) *oom = true; return NULL; }
    if (z.count <= 0) {
        picco_zip_close(&z);
        return NULL;
    }
    /* Keep only the 32 natural-first decodable-type pages, insertion
     * sorted: no full-archive index allocation/sort for a cover, and
     * no shared sort state for a concurrent cover call to clobber
     * (the old s_sort_zip global raced UI thumbs vs chapter
     * prefetch). A WebP/BMP/progressive/huge first page must not hide
     * a cover behind it, but extraction attempts stay bounded — a
     * CBZ of 1,000 undecodable pages must not extract every one on
     * each cover-cache miss. */
    int cand[32];
    int n = 0;
    for (int i = 0; i < z.count; ++i) {
        const char *name = z.ents[i].name;
        if (!is_image_name(name) || z.ents[i].usize > 8u * 1024u * 1024u)
            continue;
        if (!(has_ext(name, ".jpg") || has_ext(name, ".jpeg") || has_ext(name, ".jfif") || has_ext(name, ".jpe") || has_ext(name, ".png")))
            continue;
        int pos = n;
        while (pos > 0 && natural_cmp(name, z.ents[cand[pos - 1]].name) < 0)
            pos--;
        if (pos >= 32) continue;
        int top = n < 32 ? n : 31;
        for (int j = top; j > pos; j--) cand[j] = cand[j - 1];
        cand[pos] = i;
        if (n < 32) n++;
    }
    uint8_t *img = NULL;
    for (int i = 0; i < n && !img; ++i) {
        size_t len = 0;
        img = picco_zip_extract_oom(&z, cand[i], &len, oom);
        if (!img && oom && *oom) break;
        if (img && !picco_fmt_image_decodable(img, len)) {
            free(img);
            img = NULL;
        } else if (img && out_len) {
            *out_len = len;
        }
    }
    picco_zip_close(&z);
    return img;
}

static uint8_t *file_bytes(const char *path, size_t max, size_t *out_len, bool *oom)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = NULL;
    if (sz > 0 && (size_t)sz <= max) {
        b = (uint8_t *)heap_caps_malloc((size_t)sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!b && oom) *oom = true;
        if (b && fread(b, 1, (size_t)sz, f) != (size_t)sz) {
            free(b);
            b = NULL;
        }
        if (b && out_len) *out_len = (size_t)sz;
    }
    fclose(f);
    return b;
}

/* Bounded natural-first candidate names, heap-held: the recursion
 * below runs on the 12 KB prefetch stack, so candidate arrays must
 * not multiply per depth level. */
typedef struct {
    char images[8][96];
    int n_images;
    char dirs[4][96];
    int n_dirs;
} cover_cands_t;

static void cover_cand_add(char (*names)[96], int *count, int cap, const char *name)
{
    int pos = *count;
    while (pos > 0 && natural_cmp(name, names[pos - 1]) < 0) pos--;
    if (pos >= cap) return;
    int top = *count < cap ? *count : cap - 1;
    for (int j = top; j > pos; j--) memcpy(names[j], names[j - 1], 96);
    strlcpy(names[pos], name, 96);
    if (*count < cap) (*count)++;
}

static uint8_t *dir_first_jpeg(const char *dir, size_t *out_len, int depth, bool *oom)
{
    if (depth > 8) return NULL;   /* deep SD tree must not overflow the cover task stack */
    DIR *d = opendir(dir);
    if (!d) return NULL;
    cover_cands_t *c = (cover_cands_t *)heap_caps_calloc(1, sizeof(*c),
                                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!c) {
        closedir(d);
        if (oom) *oom = true;
        return NULL;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        /* A name that doesn't fit would truncate into a wrong path:
         * skip it and let a shorter cover candidate win. */
        if (strlen(e->d_name) >= 96) continue;
        if (e->d_type == DT_DIR) {   /* a series: its first chapter's first page is the cover */
            cover_cand_add(c->dirs, &c->n_dirs, 4, e->d_name);
            continue;
        }
        if (!(has_ext(e->d_name, ".jpg") || has_ext(e->d_name, ".jpeg") || has_ext(e->d_name, ".jfif") || has_ext(e->d_name, ".jpe") || has_ext(e->d_name, ".png"))) continue;
        cover_cand_add(c->images, &c->n_images, 8, e->d_name);
    }
    closedir(d);
    /* Next-candidate fallback: a first page that is oversize,
     * unreadable or progressive must not hide page 2 (or the next
     * chapter folder when this one has no usable page). */
    uint8_t *img = NULL;
    for (int i = 0; i < c->n_images && !img; i++) {
        char path[300];
        if (snprintf(path, sizeof(path), "%s/%s", dir, c->images[i]) >= (int)sizeof(path))
            continue;
        size_t len = 0;
        img = file_bytes(path, PICCO_COVER_FILE_MAX_BYTES, &len, oom);
        if (!img && oom && *oom) break;
        if (img && !picco_fmt_image_decodable(img, len)) {
            free(img);
            img = NULL;
        } else if (img && out_len) {
            *out_len = len;
        }
    }
    for (int i = 0; i < c->n_dirs && !img; i++) {
        char sub[300];
        if (snprintf(sub, sizeof(sub), "%s/%s", dir, c->dirs[i]) >= (int)sizeof(sub))
            continue;
        img = dir_first_jpeg(sub, out_len, depth + 1, oom);
        if (!img && oom && *oom) break;
    }
    free(c);
    return img;
}

/* Crop-to-fill (like a book cover tile), then Floyd-Steinberg to 1 bit. */
static bool gray_to_bw1_cover(const uint8_t *src, int sw, int sh, uint8_t *bw1, int w, int h)
{
    int16_t *err = (int16_t *)heap_caps_calloc((size_t)w * h, sizeof(int16_t), MALLOC_CAP_SPIRAM);
    if (!err) {
        memset(bw1, 0, (size_t)((w + 7) / 8) * h);
        return false;   /* OOM: never cache the blank */
    }
    /* source crop with the target's aspect */
    int cw = sw, ch = sw * h / w;
    if (ch > sh) {
        ch = sh;
        cw = sh * w / h;
    }
    int cx = (sw - cw) / 2, cy = (sh - ch) / 2;
    for (int y = 0; y < h; ++y) {
        int sy = cy + y * ch / h;
        for (int x = 0; x < w; ++x) {
            int sx = cx + x * cw / w;
            err[y * w + x] = src[sy * sw + sx];
        }
    }
    const int bpr = (w + 7) / 8;
    memset(bw1, 0, (size_t)bpr * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int v = err[y * w + x];
            int out = v < 128 ? 0 : 255;
            if (out == 0) bw1[y * bpr + x / 8] |= (uint8_t)(0x80 >> (x % 8));   /* set bit = ink */
            int e = v - out;
            if (x + 1 < w) err[y * w + x + 1] += (int16_t)(e * 7 / 16);
            if (y + 1 < h) {
                if (x > 0) err[(y + 1) * w + x - 1] += (int16_t)(e * 3 / 16);
                err[(y + 1) * w + x] += (int16_t)(e * 5 / 16);
                if (x + 1 < w) err[(y + 1) * w + x + 1] += (int16_t)(e / 16);
            }
        }
    }
    free(err);
    return true;
}

/* One cover decode at a time: UI thumbs/Continue/sleep cover and the
 * chapter-prefetch task all land here, and concurrent calls raced
 * the same cache file (torn .bw1) and shared scan state. Static
 * storage + critical-section creation, as in picco_reader.c: the
 * first caller may be either task. */
static StaticSemaphore_t s_cover_mu_buf;
static SemaphoreHandle_t s_cover_mu;
static portMUX_TYPE s_cover_mu_mux = portMUX_INITIALIZER_UNLOCKED;
static void cover_lock(void)
{
    if (!s_cover_mu) {
        portENTER_CRITICAL(&s_cover_mu_mux);
        if (!s_cover_mu) s_cover_mu = xSemaphoreCreateMutexStatic(&s_cover_mu_buf);
        portEXIT_CRITICAL(&s_cover_mu_mux);
    }
    if (s_cover_mu) xSemaphoreTake(s_cover_mu, portMAX_DELAY);
}
static void cover_unlock(void)
{
    if (s_cover_mu) xSemaphoreGive(s_cover_mu);
}

/* No-cover results, remembered briefly (see picco_formats_parse.h).
 * Keyed without w/h: no cover at thumb size is no cover at any size,
 * so Continue/sleep/grid don't each rescan the same book. */
#define COVER_NEG_SLOTS 128
#define COVER_NEG_TTL_US (15LL * 60LL * 1000000LL)
static picco_cover_neg_t s_cover_neg[COVER_NEG_SLOTS];

static esp_err_t cover_bw1_locked(const char *path, bool is_dir, uint8_t *bw1, int w, int h)
{
    const size_t bytes = (size_t)((w + 7) / 8) * h;

    char cache[80];
    uint32_t hs = 2166136261u;
    for (const char *p = path; *p; ++p) {
        hs ^= (uint8_t)*p;
        hs *= 16777619u;
    }
    struct stat cst;
    bool have_stat = stat(path, &cst) == 0;
    uint32_t neg_key = hs ^ (is_dir ? 0x64697200u : 0x66696c00u);
    hs ^= (uint32_t)(w * 1000 + h);
    if (have_stat) {   /* replaced book/cover at same path must not serve stale cover */
        hs *= 16777619u;
        hs ^= (uint32_t)cst.st_size;
        hs *= 16777619u;
        hs ^= (uint32_t)cst.st_mtime;
        neg_key *= 16777619u;
        neg_key ^= (uint32_t)cst.st_size;
        neg_key *= 16777619u;
        neg_key ^= (uint32_t)cst.st_mtime;
    }
    hs ^= 0x76350000u;
    snprintf(cache, sizeof(cache), CACHE_DIR "/%08lx.bw1", (unsigned long)hs);
    FILE *f = fopen(cache, "rb");
    if (f) {
        size_t got = fread(bw1, 1, bytes, f);
        bool exact = got == bytes && fgetc(f) == EOF;   /* longer = not this cover */
        fclose(f);
        if (exact) {
            picco_cover_neg_clear(s_cover_neg, COVER_NEG_SLOTS, neg_key);
            return ESP_OK;
        }
    }
    int64_t now = esp_timer_get_time();
    if (have_stat && picco_cover_neg_hit(s_cover_neg, COVER_NEG_SLOTS, neg_key, now))
        return ESP_ERR_NOT_FOUND;

    size_t len = 0;
    uint8_t *jpg = NULL;
    bool extract_oom = false;
    if (is_dir) jpg = dir_first_jpeg(path, &len, 0, &extract_oom);
    else if (picco_fmt_is_epub(path)) jpg = epub_cover_jpeg(path, &len, &extract_oom);
    else if (picco_fmt_is_cbz(path)) jpg = cbz_first_jpeg(path, &len, &extract_oom);
    else if (has_ext(path, ".jpg") || has_ext(path, ".jpeg") || has_ext(path, ".jfif") || has_ext(path, ".jpe") || has_ext(path, ".png")) jpg = file_bytes(path, PICCO_COVER_FILE_MAX_BYTES, &len, &extract_oom);
    if (!jpg) {
        /* Extraction OOM is transient: no 15-min negative cache
         * (same policy as decode OOM below). Only a source that
         * stat'ed can be negative-cached either way. */
        if (picco_cover_neg_should_record(extract_oom, have_stat))
            picco_cover_neg_record(s_cover_neg, COVER_NEG_SLOTS, neg_key,
                                   now + COVER_NEG_TTL_US);
        return extract_oom ? ESP_ERR_NO_MEM : ESP_ERR_NOT_FOUND;
    }

    int gw = 0, gh = 0;
    bool oom = false;
    uint8_t *gray = image_decode_gray(jpg, len, w, h, &gw, &gh, &oom);
    free(jpg);
    if (!gray) {
        if (picco_cover_neg_should_record(oom, have_stat))
            picco_cover_neg_record(s_cover_neg, COVER_NEG_SLOTS, neg_key,
                                   now + COVER_NEG_TTL_US);
        return oom ? ESP_ERR_NO_MEM : ESP_ERR_NOT_SUPPORTED;
    }
    bool dithered = gray_to_bw1_cover(gray, gw, gh, bw1, w, h);
    free(gray);
    if (!dithered) return ESP_ERR_NO_MEM;   /* no blank .bw1 cache */
    picco_cover_neg_clear(s_cover_neg, COVER_NEG_SLOTS, neg_key);

    /* Atomic cache write, like text conversion: .part + rename, so a
     * crash/power loss mid-write never truncates the previous good
     * cover or leaves a torn file for the next reader. */
    mkdir(CACHE_DIR, 0775);
    char part[96];
    if (part_path_for(cache, part, sizeof(part))) {
        f = fopen(part, "wb");
        if (f) {
            bool ok = fwrite(bw1, 1, bytes, f) == bytes;
            if (fclose(f) != 0) ok = false;
            if (!ok) remove(part);
            else commit_part(part, cache);
        }
    }
    return ESP_OK;
}

esp_err_t picco_fmt_cover_bw1(const char *path, bool is_dir, uint8_t *bw1, int w, int h)
{
    if (!path || !bw1 || w <= 0 || h <= 0) return ESP_ERR_INVALID_ARG;
    cover_lock();
    esp_err_t err = cover_bw1_locked(path, is_dir, bw1, w, h);
    cover_unlock();
    return err;
}
