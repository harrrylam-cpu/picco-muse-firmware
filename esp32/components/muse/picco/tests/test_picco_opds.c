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
    /* Custom-catalog policy: https anywhere, http LAN only, and
     * the authority is parsed (no prefix/substring bypasses). */
    assert(picco_opds_url_allowed("https://example.com/opds"));
    assert(picco_opds_url_allowed("http://192.168.1.5:8080/opds"));
    assert(picco_opds_url_allowed("http://10.0.0.9/opds"));
    assert(picco_opds_url_allowed("http://172.16.0.9/opds"));
    assert(picco_opds_url_allowed("http://172.31.255.1/opds"));
    assert(picco_opds_url_allowed("http://nas.local:8080/opds"));
    assert(picco_opds_url_allowed("http://localhost:8080/opds"));
    assert(!picco_opds_url_allowed("http://evil.com/.local"));
    assert(!picco_opds_url_allowed("http://foo.local.evil.com/opds"));
    assert(!picco_opds_url_allowed("http://192.168.1.1@evil.com/opds"));
    assert(!picco_opds_url_allowed("http://localhost@evil.com/opds"));
    assert(!picco_opds_url_allowed("https://user@example.com/opds"));
    assert(!picco_opds_url_allowed("http://192.168.evil.com/opds"));
    assert(!picco_opds_url_allowed("http://172.32.0.1/opds"));
    assert(!picco_opds_url_allowed("http://172.15.0.1/opds"));
    assert(!picco_opds_url_allowed("http://8.8.8.8/opds"));
    assert(!picco_opds_url_allowed("http://example.com/opds"));
    assert(!picco_opds_url_allowed("http://192.168.1.256/opds"));
    assert(!picco_opds_url_allowed("http://192.168.1/opds"));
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
        /* Hostless protocol-relative hrefs are not entries. */
        assert(!picco_opds_resolve(b, "//", out, sizeof(out)));
        assert(!picco_opds_resolve(b, "///a.epub", out, sizeof(out)));
        assert(!picco_opds_resolve(b, "//?page=2", out, sizeof(out)));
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
    /* Standard Ebooks Atom: recommended epub must beat kepub/azw3
     * regardless of order (kepub type contains "epub"). */
    assert(picco_opds_link_score("application/epub+zip", "enclosure",
        "https://standardebooks.org/ebooks/a/b/downloads/a_b.epub") >
        picco_opds_link_score("application/kepub+zip", "enclosure",
        "https://standardebooks.org/ebooks/a/b/downloads/a_b.kepub.epub"));
    assert(picco_opds_link_score("application/x-mobipocket-ebook",
        "enclosure", "a.azw3") == 0);

    /* Open Library OPDS 2.0 JSON: borrow-only publications are
     * dropped, open-access edition links become sub-feeds, direct
     * open-access epub becomes a download, navigation is kept. */
    {
        static const char *ol =
            "{\"metadata\":{\"title\":\"Open Library\"},"
            "\"links\":[{\"href\":\"https://openlibrary.org/opds/search{?query}\","
            "\"rel\":\"search\",\"templated\":true}],"
            "\"navigation\":[{\"href\":\"https://openlibrary.org/opds/search?sort=trending&interest=horror\","
            "\"title\":\"Horror\",\"type\":\"application/opds+json\"}],"
            "\"publications\":["
            "{\"metadata\":{\"title\":\"Borrow Me\",\"author\":[{\"name\":\"A. Lender\"}]},"
            "\"links\":[{\"href\":\"https://archive.org/services/loans/loan/?action=webpub&identifier=borrow1&opds=1\","
            "\"type\":\"application/opds-publication+json\",\"rel\":\"alternate\","
            "\"properties\":{\"offer\":{\"rel\":\"http://opds-spec.org/acquisition/borrow\"}}}]},"
            "{\"metadata\":{\"title\":\"Pride \\u0026 Prejudice\",\"author\":[{\"name\":\"Jane Austen\"}]},"
            "\"links\":[{\"href\":\"https://openlibrary.org/opds/books/OL123M\","
            "\"type\":\"application/opds-publication+json\",\"rel\":\"alternate\","
            "\"properties\":{\"offer\":{\"rel\":\"http://opds-spec.org/acquisition/open-access\"}}}]},"
            "{\"metadata\":{\"title\":\"Direct Book\",\"author\":[{\"name\":\"Dee Rect\"}]},"
            "\"links\":[{\"href\":\"https://archive.org/download/direct1/direct1.epub\","
            "\"type\":\"application/epub+zip\","
            "\"rel\":\"http://opds-spec.org/acquisition/open-access\"},"
            "{\"href\":\"https://archive.org/download/direct1/direct1.pdf\","
            "\"type\":\"application/pdf\","
            "\"rel\":\"http://opds-spec.org/acquisition/open-access\"}]}"
            "]}";
        picco_opds2_entry_t out[8];
        int n = picco_opds2_parse(ol, "https://openlibrary.org/opds/",
                                  out, 8);
        assert(n == 3);
        assert(!strcmp(out[0].title, "Horror") && !out[0].is_download);
        assert(!strcmp(out[1].title, "Pride & Prejudice"));
        assert(!strcmp(out[1].author, "Jane Austen"));
        assert(!out[1].is_download);
        assert(!strcmp(out[1].href,
                       "https://openlibrary.org/opds/books/OL123M"));
        assert(!strcmp(out[2].title, "Direct Book") && out[2].is_download);
        assert(strstr(out[2].href, ".epub") != NULL);
    }
    /* Single OPDS2 publication (OL edition page): direct epub. */
    {
        static const char *ed =
            "{\"metadata\":{\"title\":\"The Art of Money Getting\","
            "\"author\":[{\"name\":\"P. T. Barnum\"}]},\"links\":["
            "{\"href\":\"https://openlibrary.org/opds/books/OL37044572M\","
            "\"type\":\"application/opds-publication+json\",\"rel\":\"self\"},"
            "{\"href\":\"https://standardebooks.org/ebooks/p-t-barnum/the-art-of-money-getting/downloads/p-t-barnum_the-art-of-money-getting.epub\","
            "\"type\":\"application/epub+zip\","
            "\"rel\":\"http://opds-spec.org/acquisition/open-access\"}]}";
        picco_opds2_entry_t out[4];
        int n = picco_opds2_parse(ed, "https://openlibrary.org/opds/books/OL37044572M",
                                  out, 4);
        assert(n == 1 && out[0].is_download);
        assert(!strcmp(out[0].author, "P. T. Barnum"));
    }
    /* Malformed / borrow-only JSON yields nothing, never crashes. */
    {
        picco_opds2_entry_t out[4];
        assert(picco_opds2_parse("{not json", "https://h/", out, 4) == 0);
        assert(picco_opds2_parse("", "https://h/", out, 4) == 0);
        assert(picco_opds2_parse(NULL, "https://h/", out, 4) == 0);
        /* A stray '}' inside an array froze the catalog screen:
         * the value scanner returned a zero-length value and every
         * array walker spun on the same byte forever. All four
         * walkers (publications/groups/links/categorymembers)
         * must stop and yield nothing. */
        assert(picco_opds2_parse("{\"publications\":[}]}",
                                 "https://h/", out, 4) == 0);
        assert(picco_opds2_parse("{\"groups\":[}]}",
                                 "https://h/", out, 4) == 0);
        assert(picco_opds2_parse(
                   "{\"metadata\":{\"title\":\"T\"},\"links\":[}]}",
                   "https://h/", out, 4) == 0);
        assert(picco_wikisource_parse(
                   "{\"query\":{\"categorymembers\":[}]}}",
                   out, 4) == 0);
    }
    /* Wikisource: featured categorymembers (ns 0, no subpages) and
     * opensearch titles become ws-export epub downloads. */
    {
        static const char *cm =
            "{\"query\":{\"categorymembers\":["
            "{\"pageid\":1,\"ns\":100,\"title\":\"Portal:Featured texts\"},"
            "{\"pageid\":2,\"ns\":0,\"title\":\"Alice's Adventures in Wonderland (1866)\"},"
            "{\"pageid\":3,\"ns\":0,\"title\":\"Aesthetic Papers/Resistance\"}]}}";
        picco_opds2_entry_t out[8];
        int n = picco_wikisource_parse(cm, out, 8);
        assert(n == 1);
        assert(!strcmp(out[0].title,
                       "Alice's Adventures in Wonderland (1866)"));
        assert(out[0].is_download);
        assert(strstr(out[0].href, "ws-export.wmcloud.org") != NULL);
        assert(strstr(out[0].href, "Alice%27s_Adventures") != NULL);
        static const char *os =
            "[\"pride\",[\"Pride and Prejudice\",\"Pride and Prejudice (1813)\"],"
            "[\"\",\"\"],[\"https://en.wikisource.org/wiki/Pride_and_Prejudice\",\"x\"]]";
        n = picco_wikisource_parse(os, out, 8);
        assert(n == 2 && out[0].is_download);
        assert(picco_wikisource_parse("[]", out, 8) == 0);
        assert(picco_wikisource_parse(NULL, out, 8) == 0);
    }
    /* Feed validation: error/login/truncated 200s are not feeds;
     * complete empty feeds are. */
    assert(!picco_opds_body_is_feed("{\"error\":{\"code\":401}}"));
    assert(!picco_opds_body_is_feed("<html><body>login</body></html>"));
    assert(!picco_opds_body_is_feed("<feed><entry><title>x"));
    assert(!picco_opds_body_is_feed(""));
    assert(!picco_opds_body_is_feed(NULL));
    assert(picco_opds_body_is_feed(
        "<feed xmlns=\"http://www.w3.org/2005/Atom\"></feed>"));
    assert(picco_opds_body_is_feed("{\"publications\":[]}"));
    assert(picco_opds_body_is_feed("{\"navigation\":[]}"));
    assert(picco_opds_body_is_feed(
        "{\"query\":{\"categorymembers\":[]}}"));
    assert(picco_opds_body_is_feed("[\"q\",[]]"));
    printf("opds parse tests ok\n");
    return 0;
}
