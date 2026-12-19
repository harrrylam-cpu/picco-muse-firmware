/* Host test: cc -Wall -Wextra -Werror -I.. test_picco_formats.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_formats_parse.h"

int main(void)
{
    /* PNG chunk bounds, incl. the 32-bit wrap a hostile length aims for. */
    assert(picco_fmt_chunk_fits(100, 8, 80));
    assert(picco_fmt_chunk_fits(100, 88, 0));
    assert(!picco_fmt_chunk_fits(100, 8, 81));
    assert(!picco_fmt_chunk_fits(100, 89, 0));
    assert(!picco_fmt_chunk_fits(100, 8, 0xFFFFFFF0u));
    assert(!picco_fmt_chunk_fits(0, 0, 0));

    /* Numeric entities: strict digits, no wrap, no surrogates. */
    uint32_t cp = 0;
    assert(picco_fmt_numeric_entity("#65", 3, &cp) && cp == 'A');
    assert(picco_fmt_numeric_entity("#x1F600", 7, &cp) && cp == 0x1F600);
    assert(picco_fmt_numeric_entity("#X41", 4, &cp) && cp == 'A');
    assert(!picco_fmt_numeric_entity("#12a", 4, &cp));
    assert(!picco_fmt_numeric_entity("#999999999", 10, &cp));
    assert(!picco_fmt_numeric_entity("#xD800", 6, &cp));
    assert(!picco_fmt_numeric_entity("#0", 2, &cp));
    assert(!picco_fmt_numeric_entity("#", 1, &cp));
    assert(!picco_fmt_numeric_entity("#x", 2, &cp));
    assert(!picco_fmt_numeric_entity("amp", 3, &cp));

    /* Attribute unescape: the five predefined + numeric, unknown kept. */
    char a1[] = "ch&amp;1.xhtml";
    assert(picco_fmt_attr_unescape(a1) == 10 && !strcmp(a1, "ch&1.xhtml"));
    char a2[] = "a&lt;b&gt;&quot;c&quot;&apos;d&apos;";
    picco_fmt_attr_unescape(a2);
    assert(!strcmp(a2, "a<b>\"c\"'d'"));
    char a3[] = "&#65;&#x42;C";
    picco_fmt_attr_unescape(a3);
    assert(!strcmp(a3, "ABC"));
    char a4[] = "keep &bogus; and &amp broken";
    picco_fmt_attr_unescape(a4);
    assert(!strcmp(a4, "keep &bogus; and &amp broken"));
    char a5[] = "plain.xhtml";
    assert(picco_fmt_attr_unescape(a5) == 11 && !strcmp(a5, "plain.xhtml"));

    /* Font obfuscation is not DRM; real content encryption is. */
    assert(picco_fmt_encryption_font_only(
        "<EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\"/>"));
    assert(picco_fmt_encryption_font_only(
        "<EncryptionMethod Algorithm='http://ns.adobe.com/pdf/enc#RC'/>"
        "<EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\"/>"));
    assert(!picco_fmt_encryption_font_only(
        "<EncryptionMethod Algorithm=\"http://www.w3.org/2001/04/xmlenc#aes128-cbc\"/>"));
    assert(!picco_fmt_encryption_font_only(
        "<EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\"/>"
        "<EncryptionMethod Algorithm=\"http://www.w3.org/2001/04/xmlenc#aes256-cbc\"/>"));
    assert(!picco_fmt_encryption_font_only("<encryption/>"));
    assert(!picco_fmt_encryption_font_only(NULL));

    /* PDF hex strings. */
    uint8_t out[16];
    assert(picco_pdf_hex_decode("48656C6C6F", 10, out, sizeof(out)) == 5 &&
           !memcmp(out, "Hello", 5));
    assert(picco_pdf_hex_decode("48 65\n6c", 8, out, sizeof(out)) == 3);
    assert(picco_pdf_hex_decode("486", 3, out, sizeof(out)) == 2 && out[1] == 0x60);
    assert(picco_pdf_hex_decode("", 0, out, sizeof(out)) == 0);
    assert(picco_pdf_hex_decode("48zz", 4, out, sizeof(out)) == -1);
    assert(picco_pdf_hex_decode("48656C6C6F", 10, out, 4) == -1);

    /* Central-directory entry cap. */
    assert(picco_zip_cd_cap(65535, 460) == 10);
    assert(picco_zip_cd_cap(5, 4600) == 5);
    assert(picco_zip_cd_cap(3, 10) == 1);

    puts("all formats tests passed");
    return 0;
}
