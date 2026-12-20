/* Host tests for picco_opds_parse.h. Not built into firmware.
 *   cc -Wall -Wextra -Werror test_picco_opds.c -o /tmp/t && /tmp/t
 */
#include "../picco_opds_parse.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void dec(const char *in, const char *want)
{
    char buf[128];
    strcpy(buf, in);
    picco_opds_xml_decode(buf);
    assert(strcmp(buf, want) == 0);
}
static void res(const char *base, const char *href, const char *want)
{
    char out[224];
    assert(picco_opds_resolve(base, href, out, sizeof(out)));
    if (strcmp(out, want)) printf("resolve %s + %s = %s want %s\n", base, href, out, want);
    assert(strcmp(out, want) == 0);
}

int main(void)
{
    dec("Tom &amp; Jerry", "Tom & Jerry");
    dec("a&lt;b&gt; &quot;q&quot; &apos;s&apos;", "a<b> \"q\" 's'");
    dec("caf&#233; &#x2014; ok", "caf\xc3\xa9 \xe2\x80\x94 ok");
    dec("bad &nope; &amp broken", "bad &nope; &amp broken");
    dec("x?a=1&amp;b=2", "x?a=1&b=2");

    char t[16];
    strcpy(t, "caf\xc3"); picco_opds_trim_utf8(t); assert(!strcmp(t, "caf"));
    strcpy(t, "caf\xc3\xa9"); picco_opds_trim_utf8(t); assert(!strcmp(t, "caf\xc3\xa9"));

    const char *b = "https://standardebooks.org/feeds/opds/all?query=x";
    res(b, "ebooks/123.epub", "https://standardebooks.org/feeds/opds/ebooks/123.epub");
    res(b, "../opds/new", "https://standardebooks.org/feeds/opds/new");
    res(b, "./new", "https://standardebooks.org/feeds/opds/new");
    res(b, "/feeds/opds", "https://standardebooks.org/feeds/opds");
    res(b, "//cdn.example.com/a.epub", "https://cdn.example.com/a.epub");
    res(b, "https://other.example.com/x.epub?y=1", "https://other.example.com/x.epub?y=1");
    res("https://www.gutenberg.org/ebooks.opds/", "123.epub",
        "https://www.gutenberg.org/ebooks.opds/123.epub");
    res("https://host.example.com", "a.epub", "https://host.example.com/a.epub");
    res(b, "?page=2", "https://standardebooks.org/feeds/opds/all?page=2");
    res(b, "../../etc", "https://standardebooks.org/etc");
    res(b, "a/../../b?x=../y", "https://standardebooks.org/feeds/b?x=../y");

    /* Surrogate/control entities stay literal (invalid UTF-8 out). */
    dec("a&#xD800;b", "a&#xD800;b");
    dec("a&#1;b", "a&#1;b");
    dec("a&#xFFFE;b", "a&#xFFFE;b");

    strcpy(t, "ab\x80\x80"); picco_opds_trim_utf8(t); assert(!strcmp(t, "ab"));
    strcpy(t, "caf\xc3\xa9x\xe2\x82"); picco_opds_trim_utf8(t);
    assert(!strcmp(t, "caf\xc3\xa9x"));

    /* Uppercase scheme is absolute; scheme with no host is rejected;
     * spaces never resolve. */
    res(b, "HTTPS://cdn.example.com/a.epub", "HTTPS://cdn.example.com/a.epub");
    {
        char out[224];
        assert(!picco_opds_resolve(b, "https:///a.epub", out, sizeof(out)));
        assert(picco_opds_resolve(b, "a b.epub", out, sizeof(out)));
    }
    /* >64 path segments: dots collapse must not drop the tail. */
    {
        char href[512] = "";
        for (int i = 0; i < 70; i++) strcat(href, "/s");
        strcat(href, "/../x.epub");
        char out[512];
        assert(picco_opds_resolve("https://h.example/", href, out, sizeof(out)));
        assert(strstr(out, "/x.epub") != NULL);
        assert(strlen(out) > 140);
    }

    char small[16];
    assert(!picco_opds_resolve(b, "ebooks/123.epub", small, sizeof(small)));
    assert(small[0] == '\0');
    /* Clean text: indented multi-line titles become one line. */
    {
        char c[64];
        strcpy(c, "  The\n\t  Time   Machine \r\n");
        picco_opds_clean_text(c);
        assert(!strcmp(c, "The Time Machine"));
        strcpy(c, " \n\t ");
        picco_opds_clean_text(c);
        assert(!strcmp(c, ""));
        strcpy(c, "caf\xc3\xa9  noir");
        picco_opds_clean_text(c);
        assert(!strcmp(c, "caf\xc3\xa9 noir"));
    }
    /* URL ok: scheme case forgiven, host required, no spaces. */
    assert(picco_opds_url_ok("HTTPS://example.com/opds"));
    assert(picco_opds_url_ok("http://192.168.1.5:8080/opds"));
    assert(!picco_opds_url_ok("https:///opds"));
    assert(!picco_opds_url_ok("ftp://example.com/opds"));
    assert(!picco_opds_url_ok("https://exa mple.com/"));
    assert(!picco_opds_url_ok(NULL));
    /* Download ext from path suffix only. */
    assert(!strcmp(picco_opds_download_ext("https://h/a.PDF?x=.epub"), "pdf"));
    assert(!strcmp(picco_opds_download_ext("https://h/a.cbz#frag"), "cbz"));
    assert(!strcmp(picco_opds_download_ext("https://h/a.epub"), "epub"));
    assert(!strcmp(picco_opds_download_ext("https://h/dl?id=3"), "epub"));
    assert(!strcmp(picco_opds_download_ext("https://h/x.pdfx"), "epub"));
    /* >64 segments: query token survives dot-collapse bail-out. */
    {
        char href[512] = "";
        for (int i = 0; i < 70; i++) strcat(href, "/s");
        strcat(href, "/../x.epub?token=abc");
        char out[512];
        assert(picco_opds_resolve("https://h.example/", href, out, sizeof(out)));
        assert(strstr(out, "?token=abc") != NULL);
    }
    /* Raw space/UTF-8 hrefs encode; foreign schemes and fragment-only
     * hrefs reject; fragment stripped from real links. */
    res(b, "my book.epub", "https://standardebooks.org/feeds/opds/my%20book.epub");
    res(b, "book.epub#chap1", "https://standardebooks.org/feeds/opds/book.epub");
    {
        char out[224];
        assert(!picco_opds_resolve(b, "ftp://x/y.epub", out, sizeof(out)));
        assert(!picco_opds_resolve(b, "urn:isbn:123", out, sizeof(out)));
        assert(!picco_opds_resolve(b, "#frag", out, sizeof(out)));
    }
    dec("a&nbsp;b &mdash; c &rsquo;d", "a b \xe2\x80\x94 c \xe2\x80\x99" "d");
    /* Link ranking: open-access epub > pdf > sample; DRM/audio out;
     * MIME case forgiven; atom self/search never a section. */
    assert(picco_opds_link_score("application/epub+zip",
        "http://opds-spec.org/acquisition/open-access", "a.epub") >
        picco_opds_link_score("application/pdf",
        "http://opds-spec.org/acquisition", "a.pdf"));
    assert(picco_opds_link_score("Application/EPUB+ZIP",
        "http://opds-spec.org/acquisition", "a") > 0);
    assert(picco_opds_link_score("application/epub+zip",
        "http://opds-spec.org/acquisition/sample", "a.epub") <
        picco_opds_link_score("application/pdf",
        "http://opds-spec.org/acquisition", "a.pdf"));
    assert(picco_opds_link_score("application/vnd.adobe.adept+xml",
        "http://opds-spec.org/acquisition", "a.acsm") == 0);
    assert(picco_opds_link_score("audio/mpeg",
        "http://opds-spec.org/acquisition", "a.mp3") == 0);
    assert(picco_opds_atom_fallback_ok("application/atom+xml",
        "subsection"));
    assert(!picco_opds_atom_fallback_ok("application/atom+xml", "self"));
    assert(!picco_opds_atom_fallback_ok("application/atom+xml", "search"));
    printf("opds parse tests ok\n");
    return 0;
}
