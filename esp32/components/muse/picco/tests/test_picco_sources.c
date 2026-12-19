/* Host tests: sources list validation/display hygiene.
 * cc -Wall -Wextra -Werror test_picco_sources.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_sources_parse.h"

int main(void)
{
    assert(picco_src_id_ok("cbc_bc"));
    assert(picco_src_id_ok("cAbC-123_x"));
    assert(!picco_src_id_ok(NULL));
    assert(!picco_src_id_ok(""));
    assert(!picco_src_id_ok("has space"));
    assert(!picco_src_id_ok("a&on=1"));
    assert(!picco_src_id_ok("a/b"));

    char kind[12];
    assert(picco_src_kind("news", kind, sizeof(kind)) && strcmp(kind, "news") == 0);
    assert(picco_src_kind("Catalog", kind, sizeof(kind)) && strcmp(kind, "catalog") == 0);
    assert(!picco_src_kind("podcast", kind, sizeof(kind)));
    assert(!picco_src_kind("", kind, sizeof(kind)));
    assert(!picco_src_kind(NULL, kind, sizeof(kind)));

    assert(picco_src_url_ok("https://example.com/feed", false));
    assert(picco_src_url_ok("http://192.168.1.5:8080/opds", false));
    assert(picco_src_url_ok("https://example.com/search?q={q}", true));
    assert(!picco_src_url_ok("https://example.com/search", true));  /* no {q} */
    assert(!picco_src_url_ok("ftp://example.com/feed", false));
    assert(!picco_src_url_ok("https:///feed", false));
    assert(!picco_src_url_ok("https://exa mple.com/feed", false));
    assert(!picco_src_url_ok("", false));
    assert(!picco_src_url_ok(NULL, false));

    assert(picco_src_add_url_ok("https://example.com/feed.xml"));
    assert(picco_src_add_url_ok("example.com/feed.xml"));            /* bare host */
    assert(picco_src_add_url_ok("name.substack.com/feed"));
    assert(picco_src_add_url_ok("http://localhost:8080/opds"));
    assert(picco_src_add_url_ok("192.168.1.5:8080/opds"));
    assert(!picco_src_add_url_ok("ftp://example.com/feed"));
    assert(!picco_src_add_url_ok("javascript:alert(1)"));
    assert(!picco_src_add_url_ok("not a link"));
    assert(!picco_src_add_url_ok("nodot/feed"));
    assert(!picco_src_add_url_ok("https://.example.com/feed"));
    assert(!picco_src_add_url_ok("https://example..com/feed"));
    assert(!picco_src_add_url_ok(""));
    assert(!picco_src_add_url_ok(NULL));

    char buf[64];
    strcpy(buf, "  CBC\n\tNews   Canada  ");
    assert(picco_src_clean(buf) == strlen("CBC News Canada"));
    assert(strcmp(buf, "CBC News Canada") == 0);
    strcpy(buf, "   ");
    assert(picco_src_clean(buf) == 0 && buf[0] == '\0');
    strcpy(buf, "caf\xc3\xa9 \xe4\xb8\xad\xe6\x96\x87");   /* valid UTF-8 kept */
    picco_src_clean(buf);
    assert(strcmp(buf, "caf\xc3\xa9 \xe4\xb8\xad\xe6\x96\x87") == 0);
    strcpy(buf, "bad \xff\xfe bytes");
    picco_src_clean(buf);
    assert(strcmp(buf, "bad ?? bytes") == 0);
    strcpy(buf, "over\xc0\xaf long");                      /* overlong '/' */
    picco_src_clean(buf);
    assert(strcmp(buf, "over?? long") == 0);

    char note[8];
    picco_src_copy_trunc(note, sizeof(note), "short");
    assert(strcmp(note, "short") == 0);
    picco_src_copy_trunc(note, sizeof(note), "a much longer note");
    assert(strcmp(note, "a much ") == 0);
    picco_src_copy_trunc(note, sizeof(note), "12345\xe4\xb8\xadx");  /* CJK split */
    assert(strcmp(note, "12345") == 0);
    picco_src_copy_trunc(note, sizeof(note), NULL);
    assert(note[0] == '\0');

    char enc[16];
    picco_src_url_encode("a b&c", enc, sizeof(enc));
    assert(strcmp(enc, "a%20b%26c") == 0);
    char exact[4];                                          /* "%20" + NUL */
    picco_src_url_encode(" ", exact, sizeof(exact));
    assert(strcmp(exact, "%20") == 0);
    picco_src_url_encode(NULL, enc, sizeof(enc));
    assert(enc[0] == '\0');

    printf("test_picco_sources: ok\n");
    return 0;
}
