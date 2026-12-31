/* Host test: real multi-chapter EPUB through the progressive
 * converter (picco_formats.c + picco_archive.c with host stubs;
 * fixture entries are stored, so inflate/JPEG decode are stubbed
 * and pictures take the placeholder path).
 *
 *   cc -Wall -Wextra -Ihost_stubs -I.. \
 *      -DCACHE_DIR='"/tmp/picco_epub_fixture/cache"' \
 *      -include host_stubs/host_compat.h \
 *      test_picco_epub_fixture.c ../picco_formats.c \
 *      ../picco_archive.c ../picco_textnorm.c ../picco_heavy.c \
 *      ../picco_natural.c ../picco_formats_parse.c \
 *      -o /tmp/t && /tmp/t
 *
 * Covers: first-chunk open (partial, no .txt), resume from partial
 * without reconverting, background stop/resume, completion rename,
 * chapter marks, missing-chapter note, linear=no skip, torn meta +
 * garbage prog tail recovery, DRM refusal, forget cleanup. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <utime.h>
#include "../picco_formats.h"

#define ROOT "/tmp/picco_epub_fixture"
#define BOOK ROOT "/book.epub"
#define BOOK2 ROOT "/book2.epub"
#define DRM_BOOK ROOT "/drm.epub"

static uint32_t crc32_of(const uint8_t *buf, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int)(crc & 1));
    }
    return ~crc;
}

static void wr16(FILE *f, uint32_t v)
{
    fputc((int)(v & 0xFF), f);
    fputc((int)((v >> 8) & 0xFF), f);
}
static void wr32(FILE *f, uint32_t v)
{
    wr16(f, v & 0xFFFF);
    wr16(f, (v >> 16) & 0xFFFF);
}

typedef struct { const char *name; const char *data; } entry_t;

static void write_zip(const char *path, const entry_t *ents, int n)
{
    FILE *f = fopen(path, "wb");
    assert(f);
    long offsets[32];
    assert(n <= 32);
    for (int i = 0; i < n; i++) {
        size_t len = strlen(ents[i].data);
        offsets[i] = ftell(f);
        wr32(f, 0x04034b50);
        wr16(f, 20); wr16(f, 0); wr16(f, 0);   /* version, flags, stored */
        wr16(f, 0); wr16(f, 0);                /* time, date */
        wr32(f, crc32_of((const uint8_t *)ents[i].data, len));
        wr32(f, (uint32_t)len);
        wr32(f, (uint32_t)len);
        wr16(f, (uint32_t)strlen(ents[i].name));
        wr16(f, 0);
        fwrite(ents[i].name, 1, strlen(ents[i].name), f);
        fwrite(ents[i].data, 1, len, f);
    }
    long cd_start = ftell(f);
    for (int i = 0; i < n; i++) {
        size_t len = strlen(ents[i].data);
        wr32(f, 0x02014b50);
        wr16(f, 20); wr16(f, 20); wr16(f, 0); wr16(f, 0);
        wr16(f, 0); wr16(f, 0);
        wr32(f, crc32_of((const uint8_t *)ents[i].data, len));
        wr32(f, (uint32_t)len);
        wr32(f, (uint32_t)len);
        wr16(f, (uint32_t)strlen(ents[i].name));
        wr16(f, 0); wr16(f, 0); wr16(f, 0); wr16(f, 0);
        wr32(f, 0);
        wr32(f, (uint32_t)offsets[i]);
        fwrite(ents[i].name, 1, strlen(ents[i].name), f);
    }
    long cd_end = ftell(f);
    wr32(f, 0x06054b50);
    wr16(f, 0); wr16(f, 0);
    wr16(f, (uint32_t)n);
    wr16(f, (uint32_t)n);
    wr32(f, (uint32_t)(cd_end - cd_start));
    wr32(f, (uint32_t)cd_start);
    wr16(f, 0);
    assert(fclose(f) == 0);
}

static char *chapter_html(const char *token, int target_chars)
{
    char *buf = (char *)malloc(32768);
    assert(buf);
    int n = snprintf(buf, 32768,
                     "<html><body><h1>%s</h1>", token);
    while (n < target_chars)
        n += snprintf(buf + n, 32768 - (size_t)n,
                      "<p>The quick brown fox jumps over the lazy dog "
                      "while Harry reads slowly and switches to manga.</p>");
    snprintf(buf + n, 32768 - (size_t)n, "</body></html>");
    return buf;
}

static void write_book(const char *path, bool drm)
{
    char *title = chapter_html("TITLEPAGE", 300);
    char *ch1 = chapter_html("CHAPTERONE", 9000);
    char *ch2 = chapter_html("CHAPTERTWO", 9000);
    char *ch3 = chapter_html("CHAPTERTHREE", 9000);
    char *ch4 = chapter_html("CHAPTERFOUR", 9000);
    char *ch5 = chapter_html("CHAPTERFIVE", 9000);
    char *ch6 = chapter_html("CHAPTERSIX", 4000);
    static const char *container =
        "<?xml version=\"1.0\"?><container><rootfiles>"
        "<!-- <rootfile full-path=\"bogus.pdf\" "
        "media-type=\"application/oebps-package+xml\"/> -->"
        "<rootfile full-path=\"OEBPS/content.opf\" "
        "media-type=\"application/oebps-package+xml\"/>"
        "</rootfiles></container>";
    static const char *opf =
        "<?xml version=\"1.0\"?><package><manifest>"
        "<!-- <item id=\"ghost\" href=\"ghost.xhtml\" "
        "media-type=\"application/xhtml+xml\"/> -->"
        "<![CDATA[<item id=\"cdata\" href=\"cdata.xhtml\"/>]]>"
        "<item id=\"title\" href=\"title.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item data-note=\" id=ghost href=ghost.xhtml\" id=\"c1\" "
        "href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c2\" href=\"ch2.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"pic\" href=\"pic.jpg\" media-type=\"image/jpeg\"/>"
        "<item id=\"c3\" href=\"ch3.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"gone\" href=\"gone.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c4\" href=\"ch4.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c5\" href=\"ch5.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c6\" href=\"ch6.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "</manifest><spine>"
        "<!-- <itemref idref=\"ghost\"/> -->"
        "<![CDATA[<itemref idref=\"cdata\"/>]]>"
        "<itemref idref=\"title\"/><itemref idref=\"c1\"/>"
        "<itemref idref=\"c2\"/><itemref idref=\"pic\"/>"
        "<itemref idref=\"c3\"/><itemref idref=\"gone\"/>"
        "<itemref idref=\"c4\"/><itemref idref=\"c5\"/>"
        "<itemref idref=\"c6\"/><itemref idref=\"nav\" linear=\"no\"/>"
        "</spine></package>";
    entry_t ents[] = {
        {"mimetype", "application/epub+zip"},
        {"META-INF/container.xml", container},
        {"OEBPS/content.opf", opf},
        {"OEBPS/title.xhtml", title},
        {"OEBPS/ch1.xhtml", ch1},
        {"OEBPS/ch2.xhtml", ch2},
        {"OEBPS/pic.jpg", "not really a jpeg"},
        {"OEBPS/ch3.xhtml", ch3},
        {"OEBPS/ch4.xhtml", ch4},
        {"OEBPS/ch5.xhtml", ch5},
        {"OEBPS/ch6.xhtml", ch6},
        {"OEBPS/nav.xhtml", "<html><body>NAVTOKEN</body></html>"},
    };
    if (drm) {
        entry_t with_drm[13];
        memcpy(with_drm, ents, sizeof(ents));
        with_drm[12].name = "META-INF/encryption.xml";
        with_drm[12].data =
            "<encryption><EncryptionMethod "
            "Algorithm=\"http://www.w3.org/2001/04/xmlenc#aes128-cbc\"/>"
            "</encryption>";
        write_zip(path, with_drm, 13);
    } else {
        write_zip(path, ents, 12);
    }
    free(title); free(ch1); free(ch2); free(ch3);
    free(ch4); free(ch5); free(ch6);
}

static char *read_all(const char *path, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = (char *)malloc((size_t)sz + 1);
    assert(buf);
    assert(fread(buf, 1, (size_t)sz, f) == (size_t)sz);
    fclose(f);
    buf[sz] = '\0';
    if (len_out) *len_out = (size_t)sz;
    return buf;
}

static int count_sub(const char *hay, const char *needle)
{
    int n = 0;
    const char *p = hay;
    while ((p = strstr(p, needle)) != NULL) { n++; p += strlen(needle); }
    return n;
}

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static volatile bool s_stop;
static int s_progress_calls;
static void stop_after_first(void *ctx, const picco_fmt_prog_info_t *info)
{
    (void)ctx;
    (void)info;
    s_progress_calls++;
    s_stop = true;
}

static char s_vanish_prog[160];
static bool s_last_stalled;
static void delete_prog_after_first(void *ctx,
                                    const picco_fmt_prog_info_t *info)
{
    (void)ctx;
    s_last_stalled = info->stalled;
    if (s_vanish_prog[0]) {
        remove(s_vanish_prog);   /* .prog vanishes mid-conversion */
        s_vanish_prog[0] = '\0';
    }
}

int main(void)
{
    mkdir(ROOT, 0777);
    mkdir(ROOT "/cache", 0777);
    /* Hermetic: cache keys hash the book mtime, so sets from a
     * previous run would linger and skew the prune counts. */
    assert(system("rm -f " ROOT "/cache/*") == 0);
    write_book(BOOK, false);
    write_book(BOOK2, false);
    write_book(DRM_BOOK, true);

    /* First open: title + ch1 + ch2 is enough; the rest is not
     * converted, no .txt exists, percent has an honest estimate. */
    char cache[160];
    picco_fmt_prog_info_t info;
    assert(picco_fmt_open_cache(BOOK, 0, cache, sizeof(cache), &info) == ESP_OK);
    assert(info.partial && !info.complete);
    assert(info.spine_total == 10);
    assert(info.spine_done == 3);            /* title, ch1, ch2 */
    assert(info.converted_bytes > 12000);
    assert(info.est_total > info.converted_bytes);
    assert(strstr(cache, ".prog") != NULL);
    char txt[160], meta[176];
    snprintf(txt, sizeof(txt), "%s", cache);
    txt[strlen(txt) - 5] = '\0';             /* strip .prog */
    snprintf(meta, sizeof(meta), "%s.meta", txt);
    assert(!exists(txt));                    /* partial is never .txt */
    assert(exists(cache) && exists(meta));
    size_t plen = 0;
    char *ptext = read_all(cache, &plen);
    assert(plen == info.converted_bytes);
    assert(count_sub(ptext, "CHAPTERONE") == 1);
    assert(count_sub(ptext, "CHAPTERTWO") == 1);
    assert(count_sub(ptext, "CHAPTERTHREE") == 0);
    free(ptext);

    /* Resume halfway inside the partial: no reconversion, same
     * converted prefix, previous chapters untouched. */
    size_t saved = info.converted_bytes - 1000;
    char cache2[160];
    picco_fmt_prog_info_t info2;
    assert(picco_fmt_open_cache(BOOK, saved, cache2, sizeof(cache2),
                                &info2) == ESP_OK);
    assert(info2.partial && info2.spine_done == 3);
    assert(info2.converted_bytes == info.converted_bytes);

    /* Chapter marks so far: title, ch1, ch2. */
    uint32_t chaps[16];
    assert(picco_fmt_prog_chapters(BOOK, chaps, 16) == 3);
    assert(chaps[0] == 0 && chaps[1] > chaps[0] && chaps[2] > chaps[1]);

    /* Background conversion stops cleanly after one more item
     * (the picture page placeholder), state resumable. */
    s_stop = false;
    s_progress_calls = 0;
    assert(picco_fmt_convert_rest(BOOK, &s_stop, false,
                                  stop_after_first, NULL) == ESP_OK);
    assert(s_progress_calls >= 1);
    assert(picco_fmt_prog_info(BOOK, &info, cache, sizeof(cache)));
    assert(info.partial && info.spine_done == 4);
    assert(!exists(txt));

    /* Convert the rest: completion renames to .txt, prog is gone,
     * every chapter present once, in order, missing noted,
     * linear=no nav excluded. */
    s_stop = false;
    assert(picco_fmt_convert_rest(BOOK, &s_stop, false, NULL, NULL) == ESP_OK);
    assert(picco_fmt_prog_info(BOOK, &info, cache, sizeof(cache)));
    assert(info.complete && !info.partial);
    assert(info.spine_done == info.spine_total);
    assert(exists(txt));
    snprintf(cache, sizeof(cache), "%s.prog", txt);
    assert(!exists(cache));
    size_t tlen = 0;
    char *text = read_all(txt, &tlen);
    assert(tlen == info.converted_bytes);
    assert(info.est_total == info.converted_bytes);
    const char *order[] = {"TITLEPAGE", "CHAPTERONE", "CHAPTERTWO",
                           "Page image couldn't be shown", "CHAPTERTHREE",
                           "CHAPTERFOUR", "CHAPTERFIVE", "CHAPTERSIX"};
    const char *at = text;
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
        const char *found = strstr(at, order[i]);
        assert(found);
        assert(count_sub(text, order[i]) == 1);
        at = found + strlen(order[i]);
    }
    assert(count_sub(text, "NAVTOKEN") == 0);
    /* gone.xhtml plus the placeholder pic.jpg spine page: both
     * unseen, both counted missing, book truncated. */
    assert(count_sub(text, "2 chapters couldn't be read") == 1);
    assert(info.truncated);
    free(text);
    /* 8 chapter marks: title, 1, 2, pic, 3, 4, 5, 6 (missing/nav none). */
    assert(picco_fmt_prog_chapters(BOOK, chaps, 16) == 8);

    /* Reopen is a complete cache hit. */
    assert(picco_fmt_open_cache(BOOK, saved, cache, sizeof(cache),
                                &info) == ESP_OK);
    assert(info.complete);

    /* Torn recovery on book2: partial, then garbage appended to
     * .prog and a torn meta line (crash mid-commit). Conversion
     * must roll back, overwrite the tail, and finish exact. */
    assert(picco_fmt_open_cache(BOOK2, 0, cache, sizeof(cache), &info) == ESP_OK);
    assert(info.partial);
    char prog2[160], txt2[160], meta2[176];
    snprintf(prog2, sizeof(prog2), "%s", cache);
    snprintf(txt2, sizeof(txt2), "%s", cache);
    txt2[strlen(txt2) - 5] = '\0';
    snprintf(meta2, sizeof(meta2), "%s.meta", txt2);
    FILE *f = fopen(prog2, "ab");
    assert(f);
    fputs("GARBAGETAILGARBAGETAIL", f);
    fclose(f);
    f = fopen(meta2, "ab");
    assert(f);
    fputs("S next=99 total=10 chapters=99 miss", f);   /* torn, no newline */
    fclose(f);
    s_stop = false;
    assert(picco_fmt_convert_rest(BOOK2, &s_stop, false, NULL, NULL) == ESP_OK);
    assert(picco_fmt_prog_info(BOOK2, &info, cache, sizeof(cache)));
    assert(info.complete);
    text = read_all(txt2, &tlen);
    assert(count_sub(text, "GARBAGETAIL") == 0);
    assert(count_sub(text, "CHAPTERTHREE") == 1);
    assert(count_sub(text, "CHAPTERSIX") == 1);
    assert(count_sub(text, "2 chapters couldn't be read") == 1);
    free(text);

    /* DRM still refuses, with no partial cache left behind. */
    assert(picco_fmt_open_cache(DRM_BOOK, 0, cache, sizeof(cache),
                                &info) != ESP_OK);
    assert(!picco_fmt_prog_info(DRM_BOOK, &info, cache, sizeof(cache)));

    /* Forget after delete: the UI captures size+mtime before
     * removing the book, then forgets with them. Statting after
     * removal (plain picco_fmt_forget) no-ops, stranding the cache
     * set to evict live books' caches in prune. */
    {
        struct stat bst;
        assert(stat(BOOK, &bst) == 0);
        assert(remove(BOOK) == 0);
        picco_fmt_forget(BOOK);   /* gone: must not crash, cannot key */
        assert(exists(txt));
        picco_fmt_forget_stat(BOOK, (size_t)bst.st_size,
                              (long)bst.st_mtime);
    }
    assert(!exists(txt));
    assert(!exists(meta));

    /* Cache prune: book2's live set (mtime now) plus fake sets.
     * Oldest live set + orphan staging go first, bounded per call;
     * cover .bw1 and the newest partial are never touched. */
    {
        const char *names[] = {
            "aaaa0001.txt", "aaaa0001.txt.meta", "aaaa0001_0.pim",
            "aaaa0002.txt", "aaaa0003.txt.part", "aaaa0004.bw1",
            "aaaa0005.txt.prog",
        };
        const long times[] = { 1000000, 1000000, 1000000, 2000000,
                               1000000, 1000000, 3000000 };
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
            char p[192];
            snprintf(p, sizeof(p), ROOT "/cache/%s", names[i]);
            FILE *wf = fopen(p, "wb");
            assert(wf);
            fputs("x", wf);
            fclose(wf);
            struct utimbuf ut = { times[i], times[i] };
            assert(utime(p, &ut) == 0);
        }
        /* Live: book2 (now), aaaa0005, aaaa0002, aaaa0001.
         * keep 2, delete at most 1 excess + orphans. */
        assert(picco_fmt_prune_cache(2, 1) == 2);
        assert(!exists(ROOT "/cache/aaaa0001.txt"));
        assert(!exists(ROOT "/cache/aaaa0001.txt.meta"));
        assert(!exists(ROOT "/cache/aaaa0001_0.pim"));
        assert(!exists(ROOT "/cache/aaaa0003.txt.part"));
        assert(exists(ROOT "/cache/aaaa0002.txt"));   /* bounded */
        assert(exists(ROOT "/cache/aaaa0004.bw1"));   /* cover kept */
        assert(exists(ROOT "/cache/aaaa0005.txt.prog"));
        assert(exists(txt2));
        assert(picco_fmt_prune_cache(2, 5) == 1);
        assert(!exists(ROOT "/cache/aaaa0002.txt"));
        assert(exists(ROOT "/cache/aaaa0004.bw1"));
        assert(exists(txt2));
        assert(picco_fmt_prune_cache(2, 5) == 0);     /* at cap */
    }

    /* Producer quirks: a JS string holding "<body>" in the head must
     * not hijack the chapter start, long HTML5 space entities must
     * not leak literally or as '?', and linear="No" still skips. */
    {
        static const char *qcontainer =
            "<?xml version=\"1.0\"?><container><rootfiles>"
            "<rootfile full-path=\"OEBPS/content.opf\" "
            "media-type=\"application/oebps-package+xml\"/>"
            "</rootfiles></container>";
        static const char *qopf =
            "<?xml version=\"1.0\"?><package><manifest>"
            "<item id=\"q1\" href=\"q1.xhtml\" "
            "media-type=\"application/xhtml+xml\"/>"
            "<item id=\"qs\" href=\"qs.xhtml\" "
            "media-type=\"application/xhtml+xml\"/>"
            "</manifest><spine>"
            "<itemref idref=\"q1\"/>"
            "<itemref idref=\"qs\" linear=\"No\"/>"
            "</spine></package>";
        entry_t qents[] = {
            {"mimetype", "application/epub+zip"},
            {"META-INF/container.xml", qcontainer},
            {"OEBPS/content.opf", qopf},
            {"OEBPS/q1.xhtml",
             "<html><head><script>var s=\"<body>FAKEBODY\";</script>"
             "<title>HEADTITLE</title></head><body>"
             "<p>QUIRKALPHA &ZeroWidthSpace; beta&NonBreakingSpace;gamma "
             "&ThickSpace; delta</p>"
             /* Short HTML5 names some producers emit: unknown ones
              * used to land as '?' mid-text (hairsp between
              * initials is the common case). */
             "<p>J.&hairsp;R.&puncsp;Tolkien &numsp;one&mldr; "
             "wait&hyphen;what &dash;dash &horbar;bar &nldr;dots "
             "a&midast;b</p>"
             "<script src=\"x.js\"/><p>AFTERSCRIPT</p>"
             "<style/><p>AFTERSTYLE</p>"
             /* Apostrophe in an unquoted attribute value is not a
              * quote opener: it used to swallow the rest of the
              * chapter. A quoted '>' must still not end the tag. */
             "<p class=don't>APOSTEXT</p><p title='a > b'>AFTERAPOS</p>"
             /* Hidden content is not book text: a hidden heading
              * duplicated the visible one, a display:none page
              * number landed mid-sentence, and an aria-hidden
              * drop cap doubled the sr-only word ("TThehe").
              * sr-only text is FOR text readers: keep it. Hidden
              * footnote/endnote asides stay readable inline. */
             "<h1 hidden>HIDDENHEAD</h1><h1>Visible Head</h1>"
             "<p>bright <span style=\"display: none\">42</span> day</p>"
             "<p><span aria-hidden=\"true\">T</span>"
             "<span class=\"sr-only\">The</span>he rain fell</p>"
             "<div hidden><div><p>NESTEDHIDDEN</p></div>"
             "<p>STILLHIDDEN</p></div><p>AFTERNEST</p>"
             "<p><span style=\"visibility:hidden\">VISIHIDDEN</span>"
             "<span aria-hidden=\"false\">ARIAFALSE</span>"
             "<span style=\"color:red;display:none !important\">"
             "STYLEHIDDEN</span>"
             "<span style=\"display:block\">DISPLAYBLOCK</span></p>"
             "<img hidden alt=\"HIDDENALT\"/>"
             /* Alt text is book text when the picture cannot
              * decode: named entities there printed literally
              * ("caf&eacute; &mdash;") while the same entities in
              * body text decoded. */
             "<p><img src=\"missing.gif\" alt=\"caf&eacute; &mdash; "
             "Tom &amp; Jerry&rsquo;s map\"/></p>"
             /* <template> content is inert (never rendered until
              * script clones it, and this reader runs no script):
              * it leaked as prose. <q> quotes are CSS-generated,
              * so dialogue lost its quotation marks entirely;
              * nested <q> takes single quotes like a browser. */
             "<template><p>TEMPLATETEXT</p></template>"
             /* <datalist> options are an input's suggestion list,
              * never rendered as page text: they leaked as prose
              * lines in interactive chapters. A plain <select>'s
              * options ARE its visible text and stay. */
             "<p>pickalpha</p><datalist><option>DATALISTONE</option>"
             "<option>DATALISTTWO</option></datalist>"
             "<p>pickbeta <select><option>SELECTONE</option>"
             "</select> pickgamma</p>"
             "<p>He said <q>stay <q>here</q> now</q> then left</p>"
             /* Print page-break markers are not prose: publishers
              * emit epub:type="pagebreak" spans carrying the print
              * page number as text, and Project Gutenberg uses
              * class="pagenum">[Pg 13]</span> — both landed
              * mid-sentence. A merely similar class stays. */
             "<p>pagebreakalpha <span epub:type=\"pagebreak\" "
             "title=\"12\">12</span> pagebreakbeta "
             "<span role=\"doc-pagebreak\" aria-label=\"13\">13</span> "
             "pagebreakgamma <span class=\"pagenum\">[Pg 14]</span> "
             "pagebreakdelta <span class=\"pagenum-note\">"
             "PAGENUMNOTE</span></p>"
             "<aside epub:type=\"footnote\" hidden>"
             "<p>FOOTNOTETEXT</p></aside>"
             "<aside role=\"doc-endnote\" style=\"display:none\">"
             "<p>ENDNOTETEXT</p></aside>"
             /* List markers are CSS-generated like <q> quotes:
              * ordered steps lost their numbers entirely and
              * bullets vanished, so instructions read as loose
              * paragraphs. Nested lists indent; start/value/
              * reversed/type set the counter like a browser. */
             "<ol><li>StepAlpha</li><li>StepBeta"
             "<ol type=\"a\"><li>SubAlpha</li><li>SubBeta</li></ol>"
             "</li><li value=\"7\">StepSeven</li>"
             "<li>StepEight</li></ol>"
             "<ol start=\"3\" reversed><li>CountThree</li>"
             "<li>CountTwo</li></ol>"
             "<ol reversed><li>RevTwo</li><li>RevOne</li></ol>"
             "<ol type=\"i\"><li>RomanOne</li><li>RomanTwo</li>"
             "<li>RomanThree</li><li>RomanFour</li></ol>"
             "<ul><li>BulletAlpha</li><li>BulletBeta"
             "<ul><li>NestedBullet</li></ul></li></ul>"
             "<menu><li>MenuItem</li></menu>"
             "<li>OrphanItem</li>"
             /* Table rows: each cell used to land on its own line,
              * so a stats/price table read as a column of loose
              * values with the row pairing lost. Cells of one row
              * join with " | "; rows stay separate lines. An empty
              * cell keeps its slot; a cell holding paragraphs still
              * breaks inside itself. */
             "<table><tr><th>Year</th><th>Sales</th></tr>"
             "<tr><td>2024</td><td>10</td></tr>"
             "<tr><td>2025</td><td></td><td>note</td></tr></table>"
             "<p>AFTERTABLE</p>"
             "</body></html>"},
            {"OEBPS/qs.xhtml", "<html><body>SKIPTOKEN</body></html>"},
        };
        write_zip(ROOT "/quirks.epub", qents, 5);
        s_stop = false;
        assert(picco_fmt_open_cache(ROOT "/quirks.epub", 0, cache,
                                    sizeof(cache), &info) == ESP_OK);
        assert(picco_fmt_convert_rest(ROOT "/quirks.epub", &s_stop, false,
                                     NULL, NULL) == ESP_OK);
        assert(picco_fmt_prog_info(ROOT "/quirks.epub", &info, cache,
                                   sizeof(cache)));
        assert(info.complete);
        text = read_all(cache, &tlen);
        assert(count_sub(text, "QUIRKALPHA") == 1);
        assert(count_sub(text, "FAKEBODY") == 0);
        assert(count_sub(text, "HEADTITLE") == 0);
        assert(count_sub(text, "ZeroWidthSpace") == 0);
        assert(count_sub(text, "NonBreakingSpace") == 0);
        assert(count_sub(text, "gamma ?") == 0);
        assert(count_sub(text, "J. R. Tolkien one... wait-what "
                               "-dash --bar ..dots a*b") == 1);
        /* Self-closing <script/>/<style/> must not eat the chapter. */
        assert(count_sub(text, "AFTERSCRIPT") == 1);
        assert(count_sub(text, "AFTERSTYLE") == 1);
        assert(count_sub(text, "APOSTEXT") == 1);
        assert(count_sub(text, "AFTERAPOS") == 1);
        assert(count_sub(text, "SKIPTOKEN") == 0);
        assert(count_sub(text, "HIDDENHEAD") == 0);
        assert(count_sub(text, "Visible Head") == 1);
        assert(count_sub(text, "bright day") == 1);
        assert(count_sub(text, "TThe") == 0);
        assert(count_sub(text, "Thehe rain") == 1);
        assert(count_sub(text, "NESTEDHIDDEN") == 0);
        assert(count_sub(text, "STILLHIDDEN") == 0);
        assert(count_sub(text, "AFTERNEST") == 1);
        assert(count_sub(text, "VISIHIDDEN") == 0);
        assert(count_sub(text, "ARIAFALSE") == 1);
        assert(count_sub(text, "STYLEHIDDEN") == 0);
        assert(count_sub(text, "DISPLAYBLOCK") == 1);
        assert(count_sub(text, "HIDDENALT") == 0);
        assert(count_sub(text, "&eacute;") == 0);
        assert(count_sub(text, "&mdash;") == 0);
        assert(count_sub(text, "Jerry's map") == 1);
        assert(count_sub(text, "TEMPLATETEXT") == 0);
        assert(count_sub(text, "DATALISTONE") == 0);
        assert(count_sub(text, "DATALISTTWO") == 0);
        assert(count_sub(text, "SELECTONE") == 1);
        assert(count_sub(text, "He said \"stay 'here' now\" "
                               "then left") == 1);
        assert(count_sub(text, "pagebreakalpha pagebreakbeta "
                               "pagebreakgamma pagebreakdelta "
                               "PAGENUMNOTE") == 1);
        assert(count_sub(text, "[Pg 14]") == 0);
        assert(count_sub(text, "FOOTNOTETEXT") == 1);
        assert(count_sub(text, "ENDNOTETEXT") == 1);
        assert(count_sub(text, "1. StepAlpha") == 1);
        assert(count_sub(text, "2. StepBeta") == 1);
        assert(count_sub(text, "  a. SubAlpha") == 1);
        assert(count_sub(text, "  b. SubBeta") == 1);
        assert(count_sub(text, "7. StepSeven") == 1);
        assert(count_sub(text, "8. StepEight") == 1);
        assert(count_sub(text, "3. CountThree") == 1);
        assert(count_sub(text, "2. CountTwo") == 1);
        assert(count_sub(text, "2. RevTwo") == 1);
        assert(count_sub(text, "1. RevOne") == 1);
        assert(count_sub(text, "i. RomanOne") == 1);
        assert(count_sub(text, "ii. RomanTwo") == 1);
        assert(count_sub(text, "iii. RomanThree") == 1);
        assert(count_sub(text, "iv. RomanFour") == 1);
        assert(count_sub(text, "- BulletAlpha") == 1);
        assert(count_sub(text, "  - NestedBullet") == 1);
        assert(count_sub(text, "- MenuItem") == 1);
        assert(count_sub(text, "- OrphanItem") == 1);
        assert(count_sub(text, "Year | Sales") == 1);
        assert(count_sub(text, "2024 | 10") == 1);
        assert(count_sub(text, "2025 | | note") == 1);
        assert(count_sub(text, "AFTERTABLE") == 1);
        free(text);
    }

    /* Producer bug: every spine item linear="no" used to leave an
     * empty book that refused to open; the whole spine is then the
     * reading order. (Mixed linear/non-linear still skips, above.) */
    {
        static const char *nopf =
            "<?xml version=\"1.0\"?><package><manifest>"
            "<item id=\"n1\" href=\"n1.xhtml\" "
            "media-type=\"application/xhtml+xml\"/>"
            "<item id=\"n2\" href=\"n2.xhtml\" "
            "media-type=\"application/xhtml+xml\"/>"
            "</manifest><spine>"
            "<itemref idref=\"n1\" linear=\"no\"/>"
            "<itemref idref=\"n2\" linear=\"No\"/>"
            "</spine></package>";
        entry_t nents[] = {
            {"mimetype", "application/epub+zip"},
            {"META-INF/container.xml",
             "<?xml version=\"1.0\"?><container><rootfiles>"
             "<rootfile full-path=\"OEBPS/content.opf\" "
             "media-type=\"application/oebps-package+xml\"/>"
             "</rootfiles></container>"},
            {"OEBPS/content.opf", nopf},
            {"OEBPS/n1.xhtml", "<html><body><p>NONLINONE</p></body></html>"},
            {"OEBPS/n2.xhtml", "<html><body><p>NONLINTWO</p></body></html>"},
        };
        write_zip(ROOT "/nonlin.epub", nents, 5);
        s_stop = false;
        assert(picco_fmt_open_cache(ROOT "/nonlin.epub", 0, cache,
                                    sizeof(cache), &info) == ESP_OK);
        assert(picco_fmt_convert_rest(ROOT "/nonlin.epub", &s_stop, false,
                                      NULL, NULL) == ESP_OK);
        assert(picco_fmt_prog_info(ROOT "/nonlin.epub", &info, cache,
                                   sizeof(cache)));
        assert(info.complete);
        text = read_all(cache, &tlen);
        assert(count_sub(text, "NONLINONE") == 1);
        assert(count_sub(text, "NONLINTWO") == 1);
        free(text);
    }

    /* Fixed-layout pages whose producer omitted media-type: a
     * WebP/GIF spine item fell into the HTML path and became a
     * junk chapter ("RIFF"/"GIF89a") instead of holding its place
     * as the named placeholder. */
    {
        static const char *iopf =
            "<?xml version=\"1.0\"?><package><manifest>"
            "<item id=\"i1\" href=\"i1.xhtml\" "
            "media-type=\"application/xhtml+xml\"/>"
            "<item id=\"p1\" href=\"page1.webp\"/>"
            "<item id=\"p2\" href=\"page2.gif#frag\"/>"
            "<item id=\"i2\" href=\"i2.xhtml\" "
            "media-type=\"application/xhtml+xml\"/>"
            "</manifest><spine>"
            "<itemref idref=\"i1\"/><itemref idref=\"p1\"/>"
            "<itemref idref=\"p2\"/><itemref idref=\"i2\"/>"
            "</spine></package>";
        entry_t ients[] = {
            {"mimetype", "application/epub+zip"},
            {"META-INF/container.xml",
             "<?xml version=\"1.0\"?><container><rootfiles>"
             "<rootfile full-path=\"OEBPS/content.opf\" "
             "media-type=\"application/oebps-package+xml\"/>"
             "</rootfiles></container>"},
            {"OEBPS/content.opf", iopf},
            {"OEBPS/i1.xhtml", "<html><body><p>IMGSPINEONE</p></body></html>"},
            {"OEBPS/page1.webp", "RIFFxxxxWEBPVP8 junk"},
            {"OEBPS/page2.gif", "GIF89a junk"},
            {"OEBPS/i2.xhtml", "<html><body><p>IMGSPINETWO</p></body></html>"},
        };
        write_zip(ROOT "/imgspine.epub", ients, 7);
        s_stop = false;
        assert(picco_fmt_open_cache(ROOT "/imgspine.epub", 0, cache,
                                    sizeof(cache), &info) == ESP_OK);
        assert(picco_fmt_convert_rest(ROOT "/imgspine.epub", &s_stop, false,
                                      NULL, NULL) == ESP_OK);
        assert(picco_fmt_prog_info(ROOT "/imgspine.epub", &info, cache,
                                   sizeof(cache)));
        assert(info.complete);
        /* Placeholder spine pages are unseen pages: the book must
         * report truncated (finish blocked), with the .trunc
         * sidecar, never complete-and-finishable over them. */
        assert(info.truncated);
        {
            char tp[192];
            snprintf(tp, sizeof(tp), "%s.trunc", cache);
            assert(exists(tp));
        }
        text = read_all(cache, &tlen);
        assert(count_sub(text, "IMGSPINEONE") == 1);
        assert(count_sub(text, "IMGSPINETWO") == 1);
        assert(count_sub(text, "[Page image couldn't be shown: "
                               "page1.webp]") == 1);
        assert(count_sub(text, "[Page image couldn't be shown: "
                               "page2.gif#frag]") == 1);
        assert(count_sub(text, "RIFF") == 0);
        assert(count_sub(text, "GIF89a") == 0);
        free(text);
    }

    /* .prog vanishes mid-conversion (SD error / cache prune race)
     * with chapters already committed: the next append must fail,
     * never recreate the file and commit a zero-gap prefix as the
     * book. Reopening discards the corrupt partial and reconverts
     * a clean prefix. */
    {
        write_book(ROOT "/vanish.epub", false);
        assert(picco_fmt_open_cache(ROOT "/vanish.epub", 0, cache,
                                    sizeof(cache), &info) == ESP_OK);
        assert(info.partial && info.converted_bytes > 0);
        char vtxt[160];
        snprintf(s_vanish_prog, sizeof(s_vanish_prog), "%s", cache);
        snprintf(vtxt, sizeof(vtxt), "%s", cache);
        vtxt[strlen(vtxt) - 5] = '\0';       /* strip .prog */
        s_stop = false;
        s_last_stalled = false;
        assert(picco_fmt_convert_rest(ROOT "/vanish.epub", &s_stop, false,
                                      delete_prog_after_first,
                                      NULL) != ESP_OK);
        /* The failure must report stalled: the reader tick respawns
         * background conversion whenever it is wanted and not
         * running, so an unreported persistent error (SD full,
         * OOM, vanished prog) respawned every tick, reopening the
         * zip/OPF each time and burning battery unbounded. Stalled
         * pauses auto-retry; Harry's Next tap retries urgently. */
        assert(s_last_stalled);
        assert(!exists(vtxt));               /* no garbage .txt */
        assert(picco_fmt_open_cache(ROOT "/vanish.epub", 0, cache,
                                    sizeof(cache), &info) == ESP_OK);
        assert(info.partial && info.converted_bytes > 0);
        text = read_all(cache, &tlen);
        assert(tlen == info.converted_bytes);
        assert(memchr(text, '\0', tlen) == NULL);   /* no zero gap */
        assert(count_sub(text, "CHAPTERONE") == 1);
        assert(count_sub(text, "CHAPTERTWO") == 1);
        free(text);
    }

    /* CBZ page entry blanked at zip-open (internal path >= 256
     * chars): the page never reaches the page list, so the chapter
     * must report truncated -- otherwise its last kept page marks
     * it finished and Delete-all-read takes a page never seen.
     * A blanked non-page entry (long ComicInfo.xml) must not. */
    {
        char long_page[320], long_xml[320];
        memset(long_page, 'a', sizeof(long_page));
        memcpy(long_page, "chapter/", 8);
        strcpy(long_page + 300, "/002.jpg");
        memset(long_xml, 'b', sizeof(long_xml));
        memcpy(long_xml, "chapter/", 8);
        strcpy(long_xml + 300, "/ComicInfo.xml");
        assert(strlen(long_page) >= 256 && strlen(long_xml) >= 256);
        entry_t cbz[] = {
            {"001.jpg", "not really a jpeg but stored whole"},
            {long_page, "blanked page bytes"},
        };
        write_zip(ROOT "/longpage.cbz", cbz, 2);
        assert(picco_cbz_open(ROOT "/longpage.cbz") == ESP_OK);
        assert(picco_cbz_page_count() == 1);
        assert(picco_cbz_truncated());
        picco_cbz_close();
        entry_t cbz2[] = {
            {"001.jpg", "not really a jpeg but stored whole"},
            {long_xml, "<ComicInfo/>"},
        };
        write_zip(ROOT "/longxml.cbz", cbz2, 2);
        assert(picco_cbz_open(ROOT "/longxml.cbz") == ESP_OK);
        assert(picco_cbz_page_count() == 1);
        assert(!picco_cbz_truncated());
        picco_cbz_close();
    }

    /* OPF in a folder whose literal name carries '#' (and a chapter
     * folder literally named "Text%20notes"): the decoded directory
     * is a literal archive path, not a URL, so joining a chapter
     * href must not fragment-strip or percent-decode it a second
     * time -- every chapter used to go missing. */
    {
        static const char *hopf =
            "<?xml version=\"1.0\"?><package><manifest>"
            "<item id=\"h1\" href=\"Text/ch%201.xhtml#frag\" "
            "media-type=\"application/xhtml+xml\"/>"
            "<item id=\"h2\" href=\"Text%2520notes/ch2.xhtml\" "
            "media-type=\"application/xhtml+xml\"/>"
            "</manifest><spine>"
            "<itemref idref=\"h1\"/><itemref idref=\"h2\"/>"
            "</spine></package>";
        entry_t hents[] = {
            {"mimetype", "application/epub+zip"},
            {"META-INF/container.xml",
             "<?xml version=\"1.0\"?><container><rootfiles>"
             "<rootfile full-path=\"Vol%20%231/content.opf\" "
             "media-type=\"application/oebps-package+xml\"/>"
             "</rootfiles></container>"},
            {"Vol #1/content.opf", hopf},
            {"Vol #1/Text/ch 1.xhtml",
             "<html><body><p>HASHDIRONE</p></body></html>"},
            {"Vol #1/Text%20notes/ch2.xhtml",
             "<html><body><p>HASHDIRTWO</p></body></html>"},
        };
        write_zip(ROOT "/hashdir.epub", hents, 5);
        s_stop = false;
        assert(picco_fmt_open_cache(ROOT "/hashdir.epub", 0, cache,
                                    sizeof(cache), &info) == ESP_OK);
        assert(picco_fmt_convert_rest(ROOT "/hashdir.epub", &s_stop, false,
                                      NULL, NULL) == ESP_OK);
        assert(picco_fmt_prog_info(ROOT "/hashdir.epub", &info, cache,
                                   sizeof(cache)));
        assert(info.complete);
        text = read_all(cache, &tlen);
        assert(count_sub(text, "HASHDIRONE") == 1);
        assert(count_sub(text, "HASHDIRTWO") == 1);
        free(text);
    }

    puts("all epub fixture tests passed");
    return 0;
}
