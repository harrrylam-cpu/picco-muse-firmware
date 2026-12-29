/* Host tests for picco_textnorm.c. Not built into the firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_textnorm.c \
 *      ../picco_textnorm.c -o /tmp/t && /tmp/t
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "picco_textnorm.h"

static void check(const char *in, const char *want)
{
    char out[256];
    size_t n = picco_textnorm_utf8(in, strlen(in), out, sizeof(out));
    assert(n == strlen(want));
    assert(strcmp(out, want) == 0);
    assert(picco_textnorm_len(in, strlen(in)) == strlen(want));
}

int main(void)
{
    /* Smart punctuation: the classic book boxes. */
    check("\xE2\x80\x9C" "Hello,\xE2\x80\x9D she said\xE2\x80\x94" "don\xE2\x80\x99t wait\xE2\x80\xA6",
          "\"Hello,\" she said--don't wait...");
    check("pages 10\xE2\x80\x93" "12 \xE2\x80\x98quoted\xE2\x80\x99",
          "pages 10-12 'quoted'");
    check("it\xE2\x80\x99s \xE2\x80\x9C" "fine\xE2\x80\x9D", "it's \"fine\"");

    /* Renderable text passes through byte-identical: accents,
     * Cyrillic, CJK (Unifont fallback), bullet, pound, guillemets. */
    const char *keep = "caf\xC3\xA9 na\xC3\xAFve \xC2\xA3" "5 \xC2\xAB" "oui\xC2\xBB "
                       "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 "
                       "\xE4\xB8\xAD\xE6\x96\x87 \xE3\x81\x82 \xE2\x80\xA2 item";
    check(keep, keep);
    assert(!picco_textnorm_needed(keep, strlen(keep)));
    assert(picco_textnorm_needed("a\xE2\x80\x94" "b", 5));

    /* Combining accent drops, base letter stays; NBSP/thin space. */
    check("cafe\xCC\x81", "cafe");
    check("a\xC2\xA0" "b\xE2\x80\x89" "c", "a b c");

    /* Bidi marks/embeddings/overrides/isolates are invisible format
     * controls (&lrm;/&rlm; entities, mixed-direction text): they
     * dropped, not a literal '?' mid-sentence. Ogham space is a space. */
    check("a\xE2\x80\x8E" "b\xE2\x80\x8F" "c", "abc");       /* LRM RLM */
    check("a\xE2\x80\xAA" "b\xE2\x80\xAE" "c\xE2\x80\xAC" "d", "abcd");
    check("a\xE2\x81\xA6" "b\xE2\x81\xA9" "c", "abc");       /* isolates */
    check("a\xE1\x9A\x80" "b", "a b");                       /* U+1680 */

    /* Ligatures, symbols, arrows, euro, trademark. */
    check("\xEF\xAC\x81sh \xEF\xAC\x82ow", "fish flow");
    check("\xE2\x82\xAC" "5 \xE2\x84\xA2 \xE2\x86\x92 next \xE2\x98\x85",
          "EUR5 (TM) -> next *");

    /* Greek transliterates; unsupported script collapses to one '?';
     * emoji drop entirely. */
    check("\xCE\xB1\xCE\xB2 \xCF\x80", "ab pi");
    check("a \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D b", "a ? b");
    check("hi \xF0\x9F\x98\x80 there", "hi  there");

    /* Windows-1252 single bytes (old .txt): curly quotes, dash,
     * ellipsis, accented Latin-1. */
    check("\x93Hello\x94 \x97 wait\x85 caf\xE9", "\"Hello\" -- wait... caf\xC3\xA9");
    /* C1 codepoints (PDF WinAnsi path) map the same way. */
    char rep[8];
    assert(picco_textnorm_cp(0x93, rep, sizeof(rep)) == 1 && rep[0] == '"');
    assert(picco_textnorm_cp(0x2014, rep, sizeof(rep)) == 2 && memcmp(rep, "--", 2) == 0);
    assert(picco_textnorm_cp(0x4E2D, rep, sizeof(rep)) == 3);   /* CJK kept */

    /* CRLF, controls, BOM, zero-width. */
    check("\xEF\xBB\xBF" "a\r\nb\x01\xE2\x80\x8B" "c", "a\nbc");

    /* Soft hyphen (&shy; in EPUBs) is a break hint, not a visible
     * hyphen: words join back up with nothing between. */
    check("extra" "\xC2\xAD" "ordinary hyphen" "\xC2\xAD" "ation",
          "extraordinary hyphenation");

    /* Truncation never splits a sequence and always NUL-terminates. */
    char small[6];
    size_t n = picco_textnorm_utf8("caf\xC3\xA9\xE4\xB8\xADx", 9, small, sizeof(small));
    assert(n < sizeof(small) && small[n] == '\0');
    assert(strcmp(small, "caf\xC3\xA9") == 0);

    /* Empty / NULL safety. */
    assert(picco_textnorm_utf8("", 0, small, sizeof(small)) == 0 && small[0] == '\0');
    assert(picco_textnorm_len(NULL, 0) == 0);
    assert(!picco_textnorm_needed(NULL, 0));

    /* Invalid-but-well-formed UTF-8: one '?' per sequence, no garbage
     * expansion; truncated prefix at end likewise; lone CP1252 kept. */
    check("a\xE0\x80\xAF" "b", "a?b");          /* overlong */
    check("a\xED\xA0\x80" "b", "a?b");          /* surrogate */
    check("a\xF4\x90\x80\x80" "b", "a?b");      /* > U+10FFFF */
    check("a\xE4\xB8", "a?");                    /* truncated */
    check("\x93x\x94", "\"x\"");               /* lone CP1252 quotes */
    /* '?' run survives dropped emoji between unsupported chars. */
    check("\xD7\xA9\xF0\x9F\x98\x80\xD7\xA9", "?");
    /* A literal '?' joins the run instead of doubling it. */
    check("what?\xD7\xA9\xD7\x9C", "what?");
    check("\xD7\xA9?", "?");

    /* Corrupt sequence (lead + continuation, then junk) is one '?',
     * not CP1252 garbage; overlong C0 pair likewise, lone C0 kept. */
    check("a\xE4\xB8" "Ab", "a?Ab");
    check("a\xC0\xAF" "b", "a?b");
    check("\xC0 la", "\xC3\x80 la");

    /* Line/paragraph separators break lines; word joiner, keycap
     * mark and tag chars (subdivision flags) drop invisibly. */
    check("a\xE2\x80\xA8" "b\xE2\x80\xA9" "c", "a\nb\nc");
    check("a\xE2\x81\xA0" "b 1\xEF\xB8\x8F\xE2\x83\xA3"
          "\xF3\xA0\x81\xA7\xF3\xA0\x81\xA2\xF3\xA0\x81\xBF", "ab 1");

    /* Latin Extended Additional folds to the base letter, case kept:
     * Vietnamese tones, dotted transliteration, Welsh ll. */
    check("Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t", "Tieng Viet");
    check("\xE1\xB8\xA4" "asan \xE1\xBA\x9E" " \xE1\xBB\xBA", "Hasan SS LL");

    /* Gaps in the Montserrat subset's real cmap (asked for the whole
     * blocks, face lacks these): must not pass through to tofu.
     * U+0180/U+0193 Latin Extended-B, U+0460/U+04C5 Cyrillic. */
    check("a\xC6\x80" "b", "a?b");
    check("a\xC6\x93" "b", "a?b");
    check("a\xD1\xA0" "b", "a?b");
    check("a\xD3\x85" "b", "a?b");
    /* Neighbours the face does carry stay byte-identical:
     * U+018F, U+01A0, U+021B, U+045F, U+04C6. */
    const char *edges = "\xC6\x8F\xC6\xA0\xC8\x9B\xD1\x9F\xD3\x86";
    check(edges, edges);
    /* Hyphenation point drops; double low line reads as =. */
    check("hy\xE2\x80\xA7phen a\xE2\x80\x97" "b", "hyphen a=b");

    /* UTF-16 plain-text books: BOM-marked LE/BE transcode to UTF-8
     * (CJK intact, BOM gone); no BOM means no guess. */
    {
        const char le[] = "\xFF\xFE" "H\0i\0 \0" "\x2D\x4E\x87\x65" "\n\0";
        const char be[] = "\xFE\xFF" "\0H\0i\0 " "\x4E\x2D\x65\x87" "\0\n";
        const char *want = "Hi \xE4\xB8\xAD\xE6\x96\x87\n";
        char out[256];
        assert(picco_textnorm_utf16_bom(le, sizeof(le) - 1) == 1);
        assert(picco_textnorm_utf16_bom(be, sizeof(be) - 1) == -1);
        assert(picco_textnorm_utf16_bom("Hi", 2) == 0);
        assert(picco_textnorm_utf16_bom("\xFF", 1) == 0);
        assert(picco_textnorm_utf16_len(le, sizeof(le) - 1) == strlen(want));
        assert(picco_textnorm_utf16_utf8(le, sizeof(le) - 1, out,
                                         sizeof(out)) == strlen(want));
        assert(strcmp(out, want) == 0);
        assert(picco_textnorm_utf16_utf8(be, sizeof(be) - 1, out,
                                         sizeof(out)) == strlen(want));
        assert(strcmp(out, want) == 0);
        /* Surrogate pair, lone surrogate, embedded NUL, odd tail. */
        const char mix[] = "\xFF\xFE" "\x3D\xD8\x00\xDE"  /* U+1F600 */
                           "A\0" "\x00\xD8" "B\0" "\0\0" "C";
        assert(picco_textnorm_utf16_utf8(mix, sizeof(mix) - 1, out,
                                         sizeof(out)) == 7);
        assert(memcmp(out, "\xF0\x9F\x98\x80" "A?B", 7) == 0);
        /* Small cap truncates on a character boundary. */
        assert(picco_textnorm_utf16_utf8(le, sizeof(le) - 1, out, 5) == 3);
        assert(strcmp(out, "Hi ") == 0);
        assert(picco_textnorm_utf16_utf8("Hi", 2, out, sizeof(out)) == 0);
        assert(picco_textnorm_utf16_len("\xFF\xFE", 2) == 0);
    }

    printf("picco_textnorm OK\n");
    return 0;
}
