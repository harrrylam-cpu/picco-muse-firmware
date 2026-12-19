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
        assert(!picco_opds_resolve(b, "a b.epub", out, sizeof(out)));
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
    printf("opds parse tests ok\n");
    return 0;
}
