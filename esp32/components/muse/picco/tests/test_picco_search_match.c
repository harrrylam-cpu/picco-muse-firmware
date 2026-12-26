/* Host test: cc -Wall -Wextra -Werror -I.. test_picco_search_match.c */
#include <stdio.h>
#include <string.h>
#include "picco_search_match.h"

static int fails;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %d: %s\n", __LINE__, #cond); fails++; } } while (0)

int main(void)
{
    /* Single token, case-insensitive, name or path. */
    CHECK(picco_search_match("Dune", "/sdcard/books/dune.epub", "DUN"));
    CHECK(picco_search_match("x", "/sdcard/manga/One_Piece", "piece"));
    CHECK(!picco_search_match("Dune", "/sdcard/books/dune.epub", "hobbit"));
    /* Multi-token AND across name+path, separators interchangeable. */
    CHECK(picco_search_match("One Piece - Vol.01", "/sdcard/manga/One_Piece/v1", "one piece"));
    CHECK(picco_search_match("x", "/sdcard/manga/One_Piece/Vol-01", "one-piece vol"));
    CHECK(picco_search_match("Dune Messiah", "/sdcard/books/dune2.epub", "dune messiah"));
    CHECK(!picco_search_match("Dune", "/sdcard/books/dune.epub", "dune messiah"));
    /* Extra/leading/trailing spaces are not tokens. */
    CHECK(picco_search_match("Dune", "/x", "  dune  "));
    CHECK(!picco_search_match("Dune", "/x", ""));
    CHECK(!picco_search_match("Dune", "/x", "   "));
    CHECK(!picco_search_match("Dune", "/x", NULL));
    CHECK(!picco_search_match(NULL, NULL, "dune"));
    /* Token longer than the haystack, and partial-token boundaries. */
    CHECK(!picco_search_match("Du", "/x", "dune"));
    CHECK(picco_search_match("Dune", "/x", "une"));
    /* Accents fold to the base letter both ways: the keyboard is
     * ASCII, so plain spelling must find accented titles. */
    CHECK(picco_search_match("caf\xc3\xa9", "/x", "caf\xc3\xa9"));
    CHECK(picco_search_match("caf\xc3\xa9", "/x", "cafe"));
    CHECK(picco_search_match("cafe", "/x", "caf\xc3\xa9"));
    CHECK(picco_search_match("Pok\xc3\xa9mon", "/x", "pokemon"));
    CHECK(picco_search_match("Montr\xc3\xa9" "al", "/x", "montreal"));
    CHECK(picco_search_match("Montr\xc3\xa9" "al", "/x", "MONTR\xc3\x89" "AL"));
    CHECK(picco_search_match("Qu\xc3\xa9" "bec", "/x", "quebec"));
    CHECK(picco_search_match("Na\xc3\xafve", "/x", "naive"));
    CHECK(picco_search_match("\xc3\x9c" "ber", "/x", "uber"));
    CHECK(picco_search_score("Pok\xc3\xa9mon", "/x", "pokemon") == 3);
    CHECK(!picco_search_match("Pok\xc3\xa9mon", "/x", "pokeman"));
    /* Decomposed form (e + combining acute) folds the same. */
    CHECK(picco_search_match("cafe\xcc\x81", "/x", "cafe"));
    CHECK(picco_search_match("cafe", "/x", "cafe\xcc\x81"));
    /* A combining mark alone is not a search. */
    CHECK(!picco_search_match("Dune", "/x", "\xcc\x81"));
    /* Invalid UTF-8 lookalikes are not combining marks: a legacy
     * FAT byte 0xCD before a letter (or 0xCC before >0xBF) must
     * not swallow that letter during matching. */
    CHECK(!picco_search_match("caf\xcd" "ax", "/x", "cafx"));
    CHECK(!picco_search_match("cafe", "/x", "cafe\xcd" "a"));
    CHECK(!picco_search_match("caf\xcc\xc3x", "/x", "cafx"));
    CHECK(picco_search_match("cafe\xcd\xaf", "/x", "cafe")); /* U+036F edge */
    /* Ranking: exact/prefix > word-start > name > path-only. */
    CHECK(picco_search_score("Dune", "/sdcard/books/dune.epub", "dune") == 3);
    CHECK(picco_search_score("Dune Messiah", "/x", "dune") == 3);
    CHECK(picco_search_score("Dune Messiah", "/x", "dune messiah") == 3);
    CHECK(picco_search_score("Dune Messiah", "/x", "messiah") == 2);
    CHECK(picco_search_score("One Piece - Vol.01", "/x", "piece vol") == 2);
    CHECK(picco_search_score("Dune", "/x", "une") == 1);
    CHECK(picco_search_score("Vol.01", "/sdcard/manga/Dune/Vol.01", "dune") == 0);
    CHECK(picco_search_score("Dune", "/x", "hobbit") == -1);
    CHECK(picco_search_score("Dune", "/x", "  dune  ") == 3);
    /* Punctuation is a word break, edges are not part of the word. */
    CHECK(picco_search_match("Vol 01", "/x", "vol.01"));
    CHECK(picco_search_match("Vol.01", "/x", "vol 01"));
    CHECK(picco_search_match("Re Zero", "/x", "re:zero"));
    CHECK(picco_search_match("Piece", "/x", "-piece-"));
    CHECK(picco_search_match("Dune", "/x", "_dune"));
    CHECK(!picco_search_match("Dune Messiah", "/x", "---"));
    CHECK(!picco_search_match("Dune Messiah", "/x", "-"));
    CHECK(picco_search_score("Vol.01", "/x", "01") == 2);
    CHECK(picco_search_score("Dune", "/x", "-dune") == 3);
    CHECK(picco_search_score("Dune Messiah", "/x", "dune mess") == 3);
    CHECK(picco_search_score("Dune", "/x", "---") == -1);
    /* Separator runs collapse; zero-padded volumes rank exact. */
    CHECK(picco_search_match("One Piece - Vol.01", "/x", "piece-vol"));
    CHECK(picco_search_match("One Piece", "/x", "one__piece"));
    CHECK(picco_search_match("Vol 01", "/x", "vol..01"));
    CHECK(picco_search_score("One Piece - Vol.01", "/x", "one piece vol") == 3);
    CHECK(picco_search_score("Vol.01", "/x", "vol 1") == 3);
    CHECK(picco_search_score("Vol.10", "/x", "vol 1") < 3);
    CHECK(picco_search_match("Ch 1", "/x", "ch 01"));
    CHECK(picco_search_score("Ch 10", "/x", "ch 1") <
          picco_search_score("Ch 1", "/x", "ch 1"));
    CHECK(picco_search_score("[Dune]", "/x", "dune") == 3);
    CHECK(picco_search_score("JoJo's Bizarre Adventure", "/x", "jojo s") >= 2);
    CHECK(picco_search_match("Tom & Jerry", "/x", "tom&jerry"));
    /* Apostrophe between letters is skippable either side:
     * nobody types it on the Picco keyboard hunt. */
    CHECK(picco_search_match("Don't Look Up", "/x", "dont"));
    CHECK(picco_search_match("Howl's Moving Castle", "/x", "howls"));
    CHECK(picco_search_match("Dont Look Up", "/x", "don't"));
    CHECK(picco_search_match("Howls Moving Castle", "/x", "howl's"));
    CHECK(picco_search_score("Don't Look Up", "/x", "dont") == 3);
    CHECK(!picco_search_match("Donut", "/x", "dont"));
    /* Curly apostrophe (real metadata spelling) skips the same. */
    CHECK(picco_search_match("Don\xe2\x80\x99t Look Up", "/x", "dont"));
    CHECK(picco_search_match("Howl\xe2\x80\x99s Moving Castle", "/x", "howls"));
    CHECK(picco_search_score("Don\xe2\x80\x99t Look Up", "/x", "dont") == 3);
    CHECK(!picco_search_match("Don\xe2\x80\x99t", "/x", "donut"));
    /* Latin Extended-A folds too: macrons/carons in romanized
     * manga titles must find from the ASCII keyboard. */
    CHECK(picco_search_match("Sh\xc5\x8dnen Jump", "/x", "shonen"));
    CHECK(picco_search_match("T\xc5\x8dky\xc5\x8d Ghoul", "/x", "tokyo"));
    CHECK(picco_search_score("T\xc5\x8dky\xc5\x8d Ghoul", "/x", "tokyo") == 3);
    CHECK(picco_search_match("\xc5\xa0" "aman King", "/x", "saman"));
    CHECK(picco_search_match("Caf\xc4\x93", "/x", "cafe"));
    CHECK(!picco_search_match("Sh\xc5\x8dnen", "/x", "shaman"));
    /* NBSP (U+00A0) in a name is a word break like a space, so the
     * spaced query Harry types ranks it as word-start / prefix. */
    CHECK(picco_search_match("One\xc2\xa0Piece", "/x", "one piece"));
    CHECK(picco_search_score("One\xc2\xa0Piece", "/x", "one piece") == 3);
    CHECK(picco_search_score("Vol One\xc2\xa0Piece", "/x", "piece") == 2);
    CHECK(picco_search_score("\xc2\xa0" "Dune", "/x", "dune") == 3);
    CHECK(picco_search_match("Dune", "/x", "dune\xc2\xa0"));
    /* En/em dash and narrow NBSP are word breaks like '-'/space:
     * a hyphen query must find an em-dash title, and the spaced
     * query must rank an en-dash title as a name prefix. */
    CHECK(picco_search_match("Berserk\xe2\x80\x94" "Ch 364", "/x",
                             "berserk-ch"));
    CHECK(picco_search_score("Jane Austen \xe2\x80\x93 Pride", "/x",
                             "jane austen pride") == 3);
    CHECK(picco_search_score("Vol Berserk\xe2\x80\x94" "Ch", "/x",
                             "ch") == 2);
    CHECK(picco_search_match("One\xe2\x80\xaf" "Piece", "/x",
                             "one-piece"));
    CHECK(picco_search_score("One\xe2\x80\xaf" "Piece", "/x",
                             "one piece") == 3);
    CHECK(!picco_search_match("Berserk\xe2\x80\x94" "Ch", "/x",
                              "berserkx"));
    /* Every ASCII punctuation is a word break, not just the common
     * ones: typing "issue #1" / "dune ~" / "one | piece" must not
     * return nothing against the plain spelling. */
    CHECK(picco_search_match("Issue 1", "/x", "issue #1"));
    CHECK(picco_search_match("Issue #1", "/x", "issue 1"));
    CHECK(picco_search_score("Issue #1", "/x", "issue 1") == 3);
    CHECK(picco_search_match("Dune", "/x", "dune ~"));
    CHECK(picco_search_match("One Piece", "/x", "one | piece"));
    CHECK(picco_search_match("Title Subtitle", "/x", "title~subtitle"));
    CHECK(picco_search_score("Title ~Subtitle~", "/x",
                             "title subtitle") == 3);
    CHECK(!picco_search_match("Dune", "/x", "#~|"));
    /* Ideographic space / katakana middle dot (Japanese metadata),
     * curly double quotes, guillemets, middle dot, bullet and
     * ellipsis are word breaks too: the exact title must rank as a
     * prefix, not below substring matches. */
    CHECK(picco_search_score("One\xe3\x80\x80" "Piece", "/x",
                             "one piece") == 3);
    CHECK(picco_search_score("One\xe3\x83\xbb" "Piece", "/x",
                             "one piece") == 3);
    CHECK(picco_search_score("\xe2\x80\x9c" "Dune\xe2\x80\x9d", "/x",
                             "dune") == 3);
    CHECK(picco_search_score("\xc2\xab" "Dune\xc2\xbb", "/x",
                             "dune") == 3);
    CHECK(picco_search_score("Vol Title\xc2\xb7Subtitle", "/x",
                             "subtitle") == 2);
    CHECK(picco_search_score("Vol Title\xe2\x80\xa2Subtitle", "/x",
                             "subtitle") == 2);
    CHECK(picco_search_score("Vol Title\xe2\x80\xa6Subtitle", "/x",
                             "subtitle") == 2);
    CHECK(picco_search_match("Dune", "/x", "dune\xe2\x80\xa6"));
    CHECK(!picco_search_match("Dun\xe3\x80\x80" "e", "/x", "dune"));
    /* Invisible blanks copied metadata carries — zero-width space /
     * joiners (U+200B-U+200D), word joiner (U+2060), BOM (U+FEFF),
     * soft hyphen (U+00AD) — are word breaks too: the spaced query
     * must rank the exact title as a prefix, not a substring. */
    CHECK(picco_search_score("One\xe2\x80\x8b" "Piece", "/x",
                             "one piece") == 3);
    CHECK(picco_search_score("Vol One\xe2\x80\x8c" "Piece", "/x",
                             "piece") == 2);
    CHECK(picco_search_score("\xef\xbb\xbf" "Dune", "/x", "dune") == 3);
    CHECK(picco_search_score("One\xe2\x81\xa0" "Piece", "/x",
                             "one piece") == 3);
    CHECK(picco_search_score("Vol Dune\xc2\xad" "Messiah", "/x",
                             "messiah") == 2);
    CHECK(!picco_search_match("Dun\xe2\x80\x8b" "e", "/x", "dune"));
    /* Fullwidth Latin/digits/punctuation (Japanese-release manga
     * folders: Ｏｎｅ　Ｐｉｅｃｅ Ｖｏｌ．０１) fold to ASCII: the
     * keyboard is ASCII, so the plain query must find and rank it,
     * and Ｖｏｌ．１０ must not rank exact for "vol 1". */
    CHECK(picco_search_score("\xef\xbc\xaf\xef\xbd\x8e\xef\xbd\x85"
                             "\xe3\x80\x80"
                             "\xef\xbc\xb0\xef\xbd\x89\xef\xbd\x85"
                             "\xef\xbd\x83\xef\xbd\x85 "
                             "\xef\xbc\xb6\xef\xbd\x8f\xef\xbd\x8c"
                             "\xef\xbc\x8e\xef\xbc\x90\xef\xbc\x91",
                             "/x", "one piece") == 3);
    CHECK(picco_search_score("\xef\xbc\xb6\xef\xbd\x8f\xef\xbd\x8c"
                             "\xef\xbc\x8e\xef\xbc\x90\xef\xbc\x91",
                             "/x", "vol 1") == 3);
    CHECK(picco_search_score("\xef\xbc\xb6\xef\xbd\x8f\xef\xbd\x8c"
                             "\xef\xbc\x8e\xef\xbc\x91\xef\xbc\x90",
                             "/x", "vol 1") < 3);
    CHECK(picco_search_match("\xef\xbc\xa4\xef\xbd\x8f\xef\xbd\x8e"
                             "\xef\xbc\x87\xef\xbd\x94",
                             "/x", "dont"));   /* Ｄｏｎ＇ｔ */
    CHECK(!picco_search_match("\xef\xbc\xaf\xef\xbd\x8e\xef\xbd\x85",
                              "/x", "two"));
    /* Circled/superscript/subscript digits (Japanese-release
     * folders: "One Piece ①", "Vol ²") fold to the ASCII digit:
     * the keyboard query must find them, exact-numeric ranking
     * must treat ① as volume 1 and ② as not-1, and ⑩ must not
     * fold to its first digit and rank exact for "vol 1". */
    CHECK(picco_search_score("One Piece \xe2\x91\xa0", "/x",
                             "one piece 1") == 3);        /* ① */
    CHECK(picco_search_score("One Piece \xe2\x91\xa1", "/x",
                             "one piece 1") < 3);         /* ② */
    CHECK(picco_search_match("Vol \xc2\xb2", "/x", "vol 2"));   /* ² */
    CHECK(picco_search_match("Vol \xe2\x82\x82", "/x", "vol 2")); /* ₂ */
    CHECK(picco_search_match("Vol \xe2\x81\xb4", "/x", "vol 4")); /* ⁴ */
    CHECK(picco_search_match("Vol \xe2\x92\xaa", "/x", "vol 0")); /* ⓪ */
    CHECK(!picco_search_match("One Piece \xe2\x91\xa9", "/x",
                              "one piece 1"));            /* ⑩ */
    CHECK(!picco_search_match("One Piece \xe2\x91\xa0", "/x",
                              "one piece 2"));
    /* Bidi marks/controls copied metadata carries (LRM/RLM
     * U+200E/U+200F, embeddings U+202A-U+202E, isolates
     * U+2066-U+2069, U+180E) are invisible and carry no word
     * break: inside a word they must not hide it, between words
     * they rank like the spaced spelling, and a leading mark
     * must not demote the exact title. Line/paragraph separators
     * U+2028/U+2029 are real word breaks. */
    CHECK(picco_search_match("Du\xe2\x80\x8e" "ne", "/x", "dune"));
    CHECK(picco_search_match("One Pi\xe2\x80\x8f" "ece", "/x",
                             "one piece"));
    CHECK(picco_search_score("One\xe2\x80\x8e" "Piece", "/x",
                             "one piece") == 3);
    CHECK(picco_search_score("\xe2\x80\x8f" "Dune", "/x", "dune") == 3);
    CHECK(picco_search_score("One\xe2\x80\xaa" "Piece\xe2\x80\xac",
                             "/x", "one piece") == 3);
    CHECK(picco_search_score("One\xe2\x81\xa6" "Piece\xe2\x81\xa9",
                             "/x", "one piece") == 3);
    CHECK(picco_search_match("Dune\xe1\xa0\x8e" " Messiah", "/x",
                             "dune messiah"));
    CHECK(picco_search_score("One\xe2\x80\xa8" "Piece", "/x",
                             "one piece") == 3);
    /* Ogham space U+1680 is a blank too (copied metadata): it
     * must break words and rank like the spaced spelling, not
     * demote the title to a substring hit. */
    CHECK(picco_search_score("One\xe1\x9a\x80" "Piece", "/x",
                             "one piece") == 3);
    CHECK(picco_search_score("\xe1\x9a\x80" "Dune", "/x",
                             "dune") == 3);
    CHECK(!picco_search_match("Du\xe2\x80\x8e" "ne", "/x", "dunex"));
    /* Control chars copied metadata carries: whitespace controls
     * (\n \r \v \f, NEL U+0085) are word breaks, other C0/DEL/C1
     * are invisible junk inside a word, never title text. */
    CHECK(picco_search_match("Du\x7f" "ne", "/x", "dune"));
    CHECK(picco_search_match("Du\x01" "ne", "/x", "dune"));
    CHECK(picco_search_match("Du\xc2\x9b" "ne", "/x", "dune"));
    CHECK(picco_search_score("One\nPiece", "/x", "one piece") == 3);
    CHECK(picco_search_score("One\r\nPiece", "/x", "one piece") == 3);
    CHECK(picco_search_score("One\xc2\x85" "Piece", "/x",
                             "one piece") == 3);
    CHECK(picco_search_score("\x01" "Dune", "/x", "dune") == 3);
    CHECK(picco_search_score("Dune\x7f", "/x", "dune") == 3);
    CHECK(!picco_search_match("Du\x7f" "ne", "/x", "dunex"));
    /* Invisible operators/selectors (Reddit/MangaDex/lock cards/
     * Apps already drop them): U+2061-2064, deprecated
     * U+206A-206F, Arabic mark U+061C, variation selectors
     * U+FE00-FE0F and interlinear anchors U+FFF9-FFFB inside a
     * word made search return nothing, and a leading one demoted
     * the exact title. Like bidi marks they skip inside a word
     * and read as a blank at a word edge. */
    CHECK(picco_search_match("Du\xe2\x81\xa1" "ne", "/x", "dune"));
    CHECK(picco_search_match("Du\xd8\x9c" "ne", "/x", "dune"));
    CHECK(picco_search_match("Du\xef\xb8\x8f" "ne", "/x", "dune"));
    CHECK(picco_search_score("One\xe2\x81\xaa" "Piece\xef\xbf\xb9",
                             "/x", "one piece") == 3);
    CHECK(picco_search_score("\xe2\x81\xa4" "Dune", "/x",
                             "dune") == 3);
    CHECK(picco_search_score("\xd8\x9c" "Dune", "/x", "dune") == 3);
    CHECK(!picco_search_match("Du\xe2\x81\xa1" "ne", "/x", "dunex"));
    /* Local add (MangaDex/Catalog download) the sync index doesn't
     * know: search must card-scan until the index stamp moves. */
    CHECK(picco_search_use_card_scan(true, 42, true, 42));
    CHECK(!picco_search_use_card_scan(true, 42, true, 43)); /* synced */
    CHECK(!picco_search_use_card_scan(false, 42, true, 42));
    CHECK(picco_search_use_card_scan(true, 0, true, 42));  /* stamp unknown at add */
    CHECK(!picco_search_use_card_scan(true, 42, false, 0)); /* no index: scan anyway */
    printf(fails ? "%d FAILURES\n" : "search match tests ok\n", fails);
    return fails != 0;
}
