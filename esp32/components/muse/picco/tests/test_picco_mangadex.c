/* Host tests for picco_mangadex.c. Not built into the firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_mangadex.c \
 *      ../picco_mangadex.c -o /tmp/t && /tmp/t
 */
#include "picco_mangadex.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static picco_md_chapter_t mk(const char *chapter, const char *group,
                             unsigned pages, bool external)
{
    picco_md_chapter_t c;
    memset(&c, 0, sizeof(c));
    snprintf(c.id, sizeof(c.id), "id-%s-%s", chapter, group);
    snprintf(c.chapter, sizeof(c.chapter), "%s", chapter);
    snprintf(c.group, sizeof(c.group), "%s", group);
    c.pages = (uint16_t)pages;
    c.external = external;
    return c;
}

int main(void)
{
    /* Dedupe: most pages wins, external loses, oneshots survive. */
    picco_md_chapter_t ch[6] = {
        mk("1", "A", 20, false), mk("2", "A", 0, true),
        mk("1", "B", 42, false), mk("2", "B", 30, false),
        mk("", "A", 10, false),  mk("", "B", 12, false),
    };
    size_t n = picco_md_dedupe_chapters(ch, 6);
    CHECK(n == 4);
    CHECK(strcmp(ch[0].group, "B") == 0 && ch[0].pages == 42);
    CHECK(strcmp(ch[1].group, "B") == 0 && !ch[1].external);
    CHECK(ch[2].chapter[0] == '\0' && ch[3].chapter[0] == '\0');

    /* Volume-restarted numbering: Vol.1 Ch.1 and Vol.2 Ch.1 are
     * different chapters and must not collapse. A release with no
     * volume collapses into the matching labelled slot, and a losing
     * unlabelled slot adopts the volume so it cannot then swallow
     * another volume's Ch.1. */
    picco_md_chapter_t vol[5] = {
        mk("1", "A", 20, false), mk("1", "B", 30, false),
        mk("1", "C", 10, false), mk("01", "D", 25, false),
        mk("2", "A", 18, false),
    };
    snprintf(vol[0].volume, sizeof(vol[0].volume), "1");
    snprintf(vol[1].volume, sizeof(vol[1].volume), "2");
    /* vol[2] volume "" (unlabelled, fewest pages) */
    snprintf(vol[3].volume, sizeof(vol[3].volume), "01");
    snprintf(vol[4].volume, sizeof(vol[4].volume), "1");
    n = picco_md_dedupe_chapters(vol, 5);
    CHECK(n == 3); /* Vol1 Ch1 (D, 25p), Vol2 Ch1 (B), Vol1 Ch2 */
    picco_md_sort_chapters(vol, n);
    CHECK(strcmp(vol[0].volume, "01") == 0 &&
          strcmp(vol[0].chapter, "01") == 0 && vol[0].pages == 25);
    CHECK(strcmp(vol[1].volume, "1") == 0 &&
          strcmp(vol[1].chapter, "2") == 0);
    CHECK(strcmp(vol[2].volume, "2") == 0 &&
          strcmp(vol[2].chapter, "1") == 0);

    /* Unlabelled slot first, then both volumes: the unlabelled slot
     * adopts Vol.1, Vol.2 Ch.1 still gets its own slot. */
    picco_md_chapter_t adopt[3] = {
        mk("1", "A", 40, false), mk("1", "B", 20, false),
        mk("1", "C", 30, false),
    };
    snprintf(adopt[1].volume, sizeof(adopt[1].volume), "1");
    snprintf(adopt[2].volume, sizeof(adopt[2].volume), "2");
    n = picco_md_dedupe_chapters(adopt, 3);
    CHECK(n == 2);
    CHECK(strcmp(adopt[0].volume, "1") == 0 && adopt[0].pages == 40);
    CHECK(strcmp(adopt[1].volume, "2") == 0 && adopt[1].pages == 30);

    /* Labelled slot first, unlabelled release wins it: the winner
     * must inherit the slot's volume, or the slot goes unlabelled
     * again and a later Vol.2 Ch.1 collapses into it (and the
     * folder loses its Vol.01 prefix). */
    picco_md_chapter_t inherit[3] = {
        mk("1", "A", 10, false), mk("1", "C", 99, false),
        mk("1", "B", 30, false),
    };
    snprintf(inherit[0].volume, sizeof(inherit[0].volume), "1");
    /* inherit[1] volume "" (unlabelled, most pages: wins) */
    snprintf(inherit[2].volume, sizeof(inherit[2].volume), "2");
    n = picco_md_dedupe_chapters(inherit, 3);
    CHECK(n == 2);
    CHECK(strcmp(inherit[0].volume, "1") == 0 &&
          inherit[0].pages == 99);
    CHECK(strcmp(inherit[1].volume, "2") == 0 &&
          inherit[1].pages == 30);

    /* Same release listed twice (feed overlap) after its slot adopted
     * a volume: the better copy must not drop the adopted volume, or
     * the slot goes unlabelled again and a later Vol.2 Ch.1 collapses
     * into it. mk() ids are chapter+group, so adopt[0]/dup[3] share
     * an id only when forced below. */
    picco_md_chapter_t dupvol[4] = {
        mk("1", "A", 21, false), mk("1", "B", 4, false),
        mk("1", "C", 37, false), mk("1", "A", 44, false),
    };
    snprintf(dupvol[1].volume, sizeof(dupvol[1].volume), "1");
    snprintf(dupvol[2].volume, sizeof(dupvol[2].volume), "3");
    /* dupvol[0] and dupvol[3] are the same release (same id, unlabelled);
     * dupvol[3] is the better copy. */
    n = picco_md_dedupe_chapters(dupvol, 4);
    CHECK(n == 2);
    CHECK(strcmp(dupvol[0].volume, "1") == 0 && dupvol[0].pages == 44);
    CHECK(strcmp(dupvol[1].volume, "3") == 0 && dupvol[1].pages == 37);
    /* And dedupvole is idempotent on its own output. */
    CHECK(picco_md_dedupe_chapters(dupvol, n) == 2);

    /* Whitespace-padded chapter/volume: "1 " vol " 1" and " 1" vol
     * "1 " are the same chapter (one folder), and "10 " is numeric
     * so it sorts before 11, not with the oneshots. */
    picco_md_chapter_t ws[4] = {
        mk("1 ", "A", 20, false), mk(" 1", "B", 30, false),
        mk("10 ", "A", 18, false), mk("11", "A", 18, false),
    };
    snprintf(ws[0].volume, sizeof(ws[0].volume), " 1");
    snprintf(ws[1].volume, sizeof(ws[1].volume), "1 ");
    n = picco_md_dedupe_chapters(ws, 4);
    CHECK(n == 3);
    CHECK(strcmp(ws[0].chapter, "1") == 0 &&
          strcmp(ws[0].volume, "1") == 0 && ws[0].pages == 30);
    picco_md_sort_chapters(ws, n);
    CHECK(strcmp(ws[1].chapter, "10") == 0);
    CHECK(strcmp(ws[2].chapter, "11") == 0);

    /* Invisible blanks/controls in chapter/volume themselves (not
     * just titles): an NBSP-padded "1" and a ZWSP-volume twin are
     * the same chapter, a ZWSP-led "10" is numeric (sorts before
     * 11, not with the oneshots), and an invisible-only chapter is
     * a oneshot, not a "Ch.Unknown" extra. Without this they
     * survived dedupe as duplicate rows in duplicate folders. */
    picco_md_chapter_t inv[6] = {
        mk("1\xC2\xA0", "A", 20, false),          /* NBSP after */
        mk("1", "B", 30, false),
        mk("\xE2\x80\x8B" "10", "A", 18, false),  /* ZWSP before */
        mk("11", "A", 18, false),
        mk("2", "A", 20, false),
        mk("2", "B", 30, false),
    };
    snprintf(inv[0].volume, sizeof(inv[0].volume), "1");
    snprintf(inv[1].volume, sizeof(inv[1].volume), "\xE2\x80\x8B" "1");
    snprintf(inv[2].volume, sizeof(inv[2].volume), "1");
    snprintf(inv[3].volume, sizeof(inv[3].volume), "1");
    snprintf(inv[4].volume, sizeof(inv[4].volume), "\xC2\xA0" "1");
    snprintf(inv[5].volume, sizeof(inv[5].volume), "1\xC2\x85");
    n = picco_md_dedupe_chapters(inv, 6);
    CHECK(n == 4);
    CHECK(strcmp(inv[0].chapter, "1") == 0 &&
          strcmp(inv[0].volume, "1") == 0 && inv[0].pages == 30);
    picco_md_sort_chapters(inv, n);
    CHECK(strcmp(inv[2].chapter, "10") == 0);
    CHECK(strcmp(inv[3].chapter, "11") == 0);
    picco_md_chapter_t invone[1] = {
        mk("\xE2\x80\x8B", "A", 10, false),
    };
    snprintf(invone[0].volume, sizeof(invone[0].volume), "\xC2\xA0");
    CHECK(picco_md_dedupe_chapters(invone, 1) == 1);
    CHECK(invone[0].chapter[0] == '\0' && invone[0].volume[0] == '\0');

    /* Non-numeric volume identity must equal folder identity:
     * chapter_folder safe_names the volume, so "Part 1"/"Part  1"
     * and "Unknown"/"?" land in the same folder, and "Extra"/"extra"
     * collide on case-insensitive FAT. Dedupe must collapse those
     * pairs (else the second download overwrites the first), while
     * genuinely different labels stay separate. */
    picco_md_chapter_t vf[8] = {
        mk("1", "A", 20, false), mk("1", "B", 30, false),
        mk("2", "A", 20, false), mk("2", "B", 30, false),
        mk("3", "A", 20, false), mk("3", "B", 30, false),
        mk("4", "A", 20, false), mk("4", "B", 30, false),
    };
    snprintf(vf[0].volume, sizeof(vf[0].volume), "Part 1");
    snprintf(vf[1].volume, sizeof(vf[1].volume), "Part  1");
    snprintf(vf[2].volume, sizeof(vf[2].volume), "Unknown");
    snprintf(vf[3].volume, sizeof(vf[3].volume), "?");
    snprintf(vf[4].volume, sizeof(vf[4].volume), "Extra");
    snprintf(vf[5].volume, sizeof(vf[5].volume), "extra");
    snprintf(vf[6].volume, sizeof(vf[6].volume), "Part 1");
    snprintf(vf[7].volume, sizeof(vf[7].volume), "Part 2");
    CHECK(picco_md_dedupe_chapters(vf, 8) == 5);

    /* Decimal volume spellings are the same volume: "1"/"1.0",
     * "01.50"/"1.5" and "2.0"/"02" must collapse into one chapter
     * (and one folder), while "1.5"/"1.6" stay separate. */
    picco_md_chapter_t dv[8] = {
        mk("1", "A", 20, false), mk("1", "B", 30, false),
        mk("2", "A", 20, false), mk("2", "B", 30, false),
        mk("3", "A", 20, false), mk("3", "B", 30, false),
        mk("4", "A", 20, false), mk("4", "B", 30, false),
    };
    snprintf(dv[0].volume, sizeof(dv[0].volume), "1");
    snprintf(dv[1].volume, sizeof(dv[1].volume), "1.0");
    snprintf(dv[2].volume, sizeof(dv[2].volume), "01.50");
    snprintf(dv[3].volume, sizeof(dv[3].volume), "1.5");
    snprintf(dv[4].volume, sizeof(dv[4].volume), "1.5");
    snprintf(dv[5].volume, sizeof(dv[5].volume), "1.6");
    snprintf(dv[6].volume, sizeof(dv[6].volume), "2.0");
    snprintf(dv[7].volume, sizeof(dv[7].volume), "02");
    CHECK(picco_md_dedupe_chapters(dv, 8) == 5);

    /* External-only chapter is kept (listed, not downloadable). */
    picco_md_chapter_t ext[2] = { mk("5", "A", 0, true),
                                  mk("5", "B", 0, true) };
    CHECK(picco_md_dedupe_chapters(ext, 2) == 1 && ext[0].external);

    /* Sort numeric, fractions, oneshots last. */
    picco_md_chapter_t s[5] = { mk("10", "A", 1, false),
                                mk("2", "A", 1, false),
                                mk("", "A", 1, false),
                                mk("10.5", "A", 1, false),
                                mk("1", "A", 1, false) };
    picco_md_sort_chapters(s, 5);
    CHECK(strcmp(s[0].chapter, "1") == 0);
    CHECK(strcmp(s[1].chapter, "2") == 0);
    CHECK(strcmp(s[2].chapter, "10") == 0);
    CHECK(strcmp(s[3].chapter, "10.5") == 0);
    CHECK(s[4].chapter[0] == '\0');

    /* Safe names. */
    char buf[128];
    picco_md_safe_name("Gantz: E / <Color>", buf, sizeof(buf));
    CHECK(strcmp(buf, "Gantz E Color") == 0);
    picco_md_safe_name("..", buf, sizeof(buf));
    CHECK(strcmp(buf, "Unknown") == 0);
    picco_md_safe_name("  ...Dune...  ", buf, sizeof(buf));
    CHECK(strcmp(buf, "Dune") == 0);
    picco_md_safe_name("", buf, sizeof(buf));
    CHECK(strcmp(buf, "Unknown") == 0);
    /* Reserved Windows device names get a suffix, not a broken folder. */
    picco_md_safe_name("Aux", buf, sizeof(buf));
    CHECK(strcmp(buf, "Aux_") == 0);
    picco_md_safe_name("CON", buf, sizeof(buf));
    CHECK(strcmp(buf, "CON_") == 0);
    /* Reserved base with an extension: the '_' must land on the
     * base, not the end — "con.txt_" still has reserved base "con"
     * and breaks over USB drive mode. */
    picco_md_safe_name("con.txt", buf, sizeof(buf));
    CHECK(strcmp(buf, "con_.txt") == 0);
    picco_md_safe_name("Aux. Tales", buf, sizeof(buf));
    CHECK(strcmp(buf, "Aux_. Tales") == 0);
    picco_md_safe_name("COM1.5", buf, sizeof(buf));
    CHECK(strcmp(buf, "COM1_.5") == 0);
    /* Invisible blanks in API titles: NBSP/narrow NBSP read as a
     * space (same folder as the plain-spaced twin), ZWSP/BOM/word
     * joiner/soft hyphen drop, ZWNJ keeps joining. A ZWSP-only
     * name falls back to "Unknown", not an invisible folder. */
    picco_md_safe_name("Gantz\xc2\xa0" "E", buf, sizeof(buf));
    CHECK(strcmp(buf, "Gantz E") == 0);
    picco_md_safe_name("Part\xe2\x80\xaf" "1", buf, sizeof(buf));
    CHECK(strcmp(buf, "Part 1") == 0);
    picco_md_safe_name("\xe2\x80\x8b", buf, sizeof(buf));
    CHECK(strcmp(buf, "Unknown") == 0);
    picco_md_safe_name("\xef\xbb\xbf" "Dune", buf, sizeof(buf));
    CHECK(strcmp(buf, "Dune") == 0);
    picco_md_safe_name("Ber\xc2\xad" "serk", buf, sizeof(buf));
    CHECK(strcmp(buf, "Berserk") == 0);
    picco_md_safe_name("A\xe2\x81\xa0" "B", buf, sizeof(buf));
    CHECK(strcmp(buf, "AB") == 0);
    picco_md_safe_name("A\xe2\x80\x8c" "B", buf, sizeof(buf));
    CHECK(strcmp(buf, "A\xe2\x80\x8c" "B") == 0);
    /* Typographic/ideographic spaces read as a space too, and bidi
     * marks drop: otherwise the folder splits from its plain twin
     * or is invisible outright. */
    picco_md_safe_name("One\xe3\x80\x80" "Piece", buf, sizeof(buf));
    CHECK(strcmp(buf, "One Piece") == 0);
    picco_md_safe_name("One\xe2\x80\x82" "Piece", buf, sizeof(buf));
    CHECK(strcmp(buf, "One Piece") == 0);
    picco_md_safe_name("\xe2\x80\x8e", buf, sizeof(buf)); /* LRM */
    CHECK(strcmp(buf, "Unknown") == 0);

    /* Chapter folders match the library parser's shape. */
    picco_md_chapter_t f = mk("1", "Box", 42, false);
    snprintf(f.volume, sizeof(f.volume), "1");
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Vol.01 Ch.0001 (en) [Box]") == 0);
    /* Decimal spellings land in the same folder as the plain volume,
     * and an existing Vol.1.5 folder keeps its name. */
    snprintf(f.volume, sizeof(f.volume), "1.0");
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Vol.01 Ch.0001 (en) [Box]") == 0);
    snprintf(f.volume, sizeof(f.volume), "01.50");
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Vol.1.5 Ch.0001 (en) [Box]") == 0);
    f = mk("10.5", "", 3, false);
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Ch.0010.50 (en)") == 0);
    f = mk("", "Box", 3, false);
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Oneshot - id--Box (en) [Box]") == 0);
    /* Named extras keep their name: no folder collision with the
     * oneshot or with each other. */
    f = mk("extra", "Box", 3, false);
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Ch.extra - id-extra (en) [Box]") == 0);
    f = mk("10a", "Box", 3, false);
    snprintf(f.volume, sizeof(f.volume), "2");
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Vol.02 Ch.10a - id-10a-B (en) [Box]") == 0);
    CHECK(!picco_md_chapter_folder(&f, buf, 4) && buf[0] == '\0');

    /* Page URLs: https only, single components only. */
    CHECK(picco_md_page_url("https://node.example/", "abc123", "1.jpg",
                            buf, sizeof(buf)));
    CHECK(strcmp(buf,
          "https://node.example/data-saver/abc123/1.jpg") == 0);
    CHECK(!picco_md_page_url("http://node.example", "abc", "1.jpg",
                             buf, sizeof(buf)));
    CHECK(!picco_md_page_url("https://node.example", "..", "1.jpg",
                             buf, sizeof(buf)));
    CHECK(!picco_md_page_url("https://node.example", "abc", "a/b.jpg",
                             buf, sizeof(buf)));
    /* Quote/space would break the @Home report JSON / request line. */
    CHECK(!picco_md_page_url("https://node.example", "abc", "1\".jpg",
                             buf, sizeof(buf)));
    CHECK(!picco_md_page_url("https://node.example", "a b", "1.jpg",
                             buf, sizeof(buf)));

    /* Chapter path: series component capped at 64, truncation is an
     * error (never a silently clipped folder). */
    char path[192];
    f = mk("1", "Box", 42, false);
    snprintf(f.volume, sizeof(f.volume), "1");
    CHECK(picco_md_chapter_path("Gantz: E", &f, path, sizeof(path)));
    CHECK(strcmp(path,
          "/sdcard/manga/Gantz E/Vol.01 Ch.0001 (en) [Box]") == 0);
    char long_title[128];
    memset(long_title, 'A', 100);
    long_title[100] = '\0';
    CHECK(picco_md_chapter_path(long_title, &f, path, sizeof(path)));
    CHECK(strncmp(path, "/sdcard/manga/", 14) == 0);
    CHECK(path[14 + 64] == '/'); /* exactly 64 series chars */
    CHECK(strlen(path) + strlen("/1024.jpg.part") < 192);
    /* Distinct long series sharing the first 64 safe chars must not
     * share a download folder (the second would resume/open the
     * first series' pages); the same title stays deterministic, and
     * a title that fits keeps its plain folder (checked above). */
    char path2[192];
    const char *arc1 =
        "The Reincarnated Sage Who Mastered Every Spell in the "
        "Kingdom - Arc One";
    const char *arc2 =
        "The Reincarnated Sage Who Mastered Every Spell in the "
        "Kingdom - Arc Two";
    CHECK(picco_md_chapter_path(arc1, &f, path, sizeof(path)));
    CHECK(picco_md_chapter_path(arc2, &f, path2, sizeof(path2)));
    CHECK(strcmp(path, path2) != 0);
    CHECK(picco_md_chapter_path(arc1, &f, path2, sizeof(path2)));
    CHECK(strcmp(path, path2) == 0);
    CHECK(strlen(path) + strlen("/1024.jpg.part") < 192);
    CHECK(!picco_md_chapter_path("Gantz", &f, path, 20) && path[0] == '\0');
    CHECK(picco_md_chapter_path("", &f, path, sizeof(path)));
    CHECK(strncmp(path, "/sdcard/manga/Unknown/", 22) == 0);

    /* Page extensions: real, decodable, lowercased; the rest skip. */
    char pext[8];
    CHECK(picco_md_page_ext("001.jpg", pext, sizeof(pext)) &&
          strcmp(pext, "jpg") == 0);
    CHECK(picco_md_page_ext("x1.PNG", pext, sizeof(pext)) &&
          strcmp(pext, "png") == 0);
    CHECK(picco_md_page_ext("p.JPEG", pext, sizeof(pext)) &&
          strcmp(pext, "jpeg") == 0);
    CHECK(!picco_md_page_ext("p.webp", pext, sizeof(pext)));
    CHECK(picco_md_page_ext("p.GIF", pext, sizeof(pext)) &&
          strcmp(pext, "gif") == 0);
    CHECK(!picco_md_page_ext("noext", pext, sizeof(pext)));
    CHECK(!picco_md_page_ext(".jpg", pext, sizeof(pext)));
    CHECK(!picco_md_page_ext("../p.jpg", pext, sizeof(pext)));
    CHECK(!picco_md_page_ext("a/p.jpg", pext, sizeof(pext)));

    /* Image sniff: baseline vs progressive JPEG, PNG interlace. */
    static const unsigned char jpg_base[] = {
        0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 1, 2,       /* APP0 */
        0xFF, 0xC0, 0x00, 0x08, 8, 0, 100, 0, 100, 1};  /* SOF0 */
    CHECK(picco_md_sniff_image(jpg_base, sizeof(jpg_base)) ==
          PICCO_MD_IMG_JPEG);
    unsigned char jpg_prog[sizeof(jpg_base)];
    memcpy(jpg_prog, jpg_base, sizeof(jpg_base));
    jpg_prog[9] = 0xC2; /* SOF2 progressive */
    CHECK(picco_md_sniff_image(jpg_prog, sizeof(jpg_prog)) ==
          PICCO_MD_IMG_JPEG_OTHER);
    static const unsigned char jpg_sos[] = {0xFF, 0xD8, 0xFF, 0xDA,
                                            0x00, 0x08, 1, 2};
    CHECK(picco_md_sniff_image(jpg_sos, sizeof(jpg_sos)) ==
          PICCO_MD_IMG_UNKNOWN);
    unsigned char png[29] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
                             0, 0, 0, 13, 'I', 'H', 'D', 'R'};
    CHECK(picco_md_sniff_image(png, sizeof(png)) == PICCO_MD_IMG_PNG);
    png[28] = 1; /* Adam7 interlace */
    CHECK(picco_md_sniff_image(png, sizeof(png)) ==
          PICCO_MD_IMG_PNG_INTERLACED);
    CHECK(picco_md_sniff_image(png, 10) == PICCO_MD_IMG_UNKNOWN);
    /* GIF pages render via the Comics decoder (reader dd5f566), so
     * MangaDex must not skip-mark them forever. */
    static const unsigned char gif89[13] = {'G','I','F','8','9','a',
                                            1,0,1,0,0,0,0};
    static const unsigned char gif87[13] = {'G','I','F','8','7','a',
                                            1,0,1,0,0,0,0};
    CHECK(picco_md_sniff_image(gif89, sizeof(gif89)) == PICCO_MD_IMG_GIF);
    CHECK(picco_md_sniff_image(gif87, sizeof(gif87)) == PICCO_MD_IMG_GIF);
    CHECK(picco_md_sniff_image(gif89, 6) == PICCO_MD_IMG_UNKNOWN);
    unsigned char gif_bad[13];
    memcpy(gif_bad, gif89, sizeof(gif_bad)); gif_bad[4] = '8';
    CHECK(picco_md_sniff_image(gif_bad, sizeof(gif_bad)) ==
          PICCO_MD_IMG_UNKNOWN);
    CHECK(picco_md_sniff_image(NULL, 0) == PICCO_MD_IMG_UNKNOWN);

    /* Same release listed twice (incl. oneshots) dedupes by id;
     * distinct oneshots still survive. */
    picco_md_chapter_t dup[3] = { mk("", "A", 10, false),
                                  mk("", "A", 10, false),
                                  mk("", "B", 12, false) };
    CHECK(picco_md_dedupe_chapters(dup, 3) == 2);

    /* Page URL base must be a clean https path prefix. */
    CHECK(!picco_md_page_url("https://", "abc", "1.jpg", buf, sizeof(buf)));
    CHECK(!picco_md_page_url("https://node.example?x=1", "abc", "1.jpg",
                             buf, sizeof(buf)));
    CHECK(!picco_md_page_url("https://no de.example", "abc", "1.jpg",
                             buf, sizeof(buf)));

    /* Bearer token host pin: only https://api.mangadex.org. */
    CHECK(picco_md_api_url_ok("https://api.mangadex.org/manga?x=1"));
    CHECK(picco_md_api_url_ok("https://api.mangadex.org"));
    CHECK(picco_md_api_url_ok("https://api.mangadex.org:443/manga"));
    CHECK(picco_md_api_url_ok("HTTPS://API.MANGADEX.ORG/manga"));
    CHECK(!picco_md_api_url_ok("http://api.mangadex.org/manga"));
    CHECK(!picco_md_api_url_ok("https://api.mangadex.org.evil.com/manga"));
    CHECK(!picco_md_api_url_ok("https://api.mangadex.org@evil.com/manga"));
    CHECK(!picco_md_api_url_ok("https://evil.com/api.mangadex.org"));
    CHECK(!picco_md_api_url_ok("https://auth.mangadex.org/token"));
    CHECK(!picco_md_api_url_ok("https://api.mangadex.org:8443/manga"));
    CHECK(!picco_md_api_url_ok("https://api.mangadex.org /manga"));
    CHECK(!picco_md_api_url_ok("https://api.mangadex.org\\@evil.com"));
    CHECK(!picco_md_api_url_ok(""));
    CHECK(!picco_md_api_url_ok(NULL));

    /* Three-decimal chapters are distinct from the whole chapter:
     * no dedupe collapse, no shared folder, sort between. */
    picco_md_chapter_t milli[3] = { mk("10", "A", 20, false),
                                    mk("10.005", "A", 20, false),
                                    mk("10.5", "A", 20, false) };
    CHECK(picco_md_dedupe_chapters(milli, 3) == 3);
    picco_md_sort_chapters(milli, 3);
    CHECK(strcmp(milli[1].chapter, "10.005") == 0);
    f = mk("10.005", "", 3, false);
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Ch.0010.005 (en)") == 0);
    f = mk("10.", "", 3, false);
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Ch.10 - id-10.- (en)") == 0);

    /* Oneshot/extra identity: title distinguishes folders and
     * dedupe keys; same-label different-title extras both survive. */
    picco_md_chapter_t ex[2] = { mk("extra", "Box", 10, false),
                                 mk("extra", "Box", 12, false) };
    snprintf(ex[0].title, sizeof(ex[0].title), "Beach Day");
    snprintf(ex[1].title, sizeof(ex[1].title), "Pool Day");
    snprintf(ex[1].id, sizeof(ex[1].id), "other-id");
    CHECK(picco_md_dedupe_chapters(ex, 2) == 2);
    CHECK(picco_md_chapter_folder(&ex[0], buf, sizeof(buf)));
    CHECK(strcmp(buf, "Ch.extra - Beach Day - id-extra (en) [Box]") == 0);
    f = mk("", "Box", 3, false);
    snprintf(f.title, sizeof(f.title), "Side Story");
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Oneshot - Side Story - id--Box (en) [Box]") == 0);

    /* Same-title oneshots from one group (anthologies) are distinct
     * chapters dedupe keeps both of: the folder must carry the
     * chapter id too, or the second tap resumes/opens the first
     * one's pages. Same for extras whose titles differ only in
     * punctuation safe_name strips. */
    picco_md_chapter_t os[2] = { mk("", "Box", 20, false),
                                 mk("", "Box", 20, false) };
    snprintf(os[0].id, sizeof(os[0].id), "aaaaaaaa-1111");
    snprintf(os[1].id, sizeof(os[1].id), "bbbbbbbb-2222");
    snprintf(os[0].title, sizeof(os[0].title), "Oneshot");
    snprintf(os[1].title, sizeof(os[1].title), "Oneshot");
    CHECK(picco_md_dedupe_chapters(os, 2) == 2);
    char buf2[128];
    CHECK(picco_md_chapter_folder(&os[0], buf, sizeof(buf)));
    CHECK(picco_md_chapter_folder(&os[1], buf2, sizeof(buf2)));
    CHECK(strcmp(buf, buf2) != 0);

    /* Long group credit + long title + volume must not push the
     * oneshot/extra folder past the 96-char path buffer: the group
     * credit shrinks to fit (the id prefix carries identity), so
     * the download does not fail "Chapter path too long". */
    f = mk("", "", 20, false);
    memset(f.group, 'G', sizeof(f.group) - 1);
    memset(f.title, 'T', sizeof(f.title) - 1);
    memset(f.volume, 'V', sizeof(f.volume) - 1);
    snprintf(f.id, sizeof(f.id), "aaaaaaaa-1111-2222");
    CHECK(picco_md_chapter_path("Series", &f, path, sizeof(path)));
    CHECK(strstr(path, "aaaaaaaa") != NULL);
    CHECK(path[0] && path[strlen(path) - 1] == ']');
    CHECK(strlen(path) + strlen("/1024.jpg.part") < 192);
    f = mk("extra-long-name", "", 20, false);
    memset(f.group, 'G', sizeof(f.group) - 1);
    memset(f.title, 'T', sizeof(f.title) - 1);
    memset(f.volume, 'V', sizeof(f.volume) - 1);
    snprintf(f.id, sizeof(f.id), "bbbbbbbb-1111-2222");
    CHECK(picco_md_chapter_path("Series", &f, path, sizeof(path)));
    CHECK(strstr(path, "bbbbbbbb") != NULL);
    CHECK(strlen(path) + strlen("/1024.jpg.part") < 192);

    /* Continuous numbering with mixed volume labels: no chapter
     * number repeats, so chapter order wins — an unlabelled later
     * chapter must not jump to the front (missing volume used to
     * sort as volume 0, before Vol.1). */
    picco_md_chapter_t cyc[3] = { mk("1", "A", 1, false),
                                  mk("2", "A", 1, false),
                                  mk("3", "A", 1, false) };
    snprintf(cyc[0].volume, sizeof(cyc[0].volume), "2");
    snprintf(cyc[2].volume, sizeof(cyc[2].volume), "1");
    picco_md_sort_chapters(cyc, 3);
    CHECK(strcmp(cyc[0].chapter, "1") == 0);
    CHECK(strcmp(cyc[1].chapter, "2") == 0 && !cyc[1].volume[0]);
    CHECK(strcmp(cyc[2].chapter, "3") == 0);

    /* Volume-restarted numbering with non-numeric volume labels:
     * Ch.1 under both "A" and "B" means volume order wins, so the
     * list reads A1 A2 B1 B2, not intermixed A1 B1 A2 B2. */
    picco_md_chapter_t restart[4] = { mk("1", "A", 1, false),
                                      mk("2", "A", 1, false),
                                      mk("1", "B", 1, false),
                                      mk("2", "B", 1, false) };
    snprintf(restart[0].volume, sizeof(restart[0].volume), "B");
    snprintf(restart[1].volume, sizeof(restart[1].volume), "B");
    snprintf(restart[2].volume, sizeof(restart[2].volume), "A");
    snprintf(restart[3].volume, sizeof(restart[3].volume), "A");
    picco_md_sort_chapters(restart, 4);
    CHECK(strcmp(restart[0].volume, "A") == 0 &&
          strcmp(restart[0].chapter, "1") == 0);
    CHECK(strcmp(restart[1].volume, "A") == 0 &&
          strcmp(restart[1].chapter, "2") == 0);
    CHECK(strcmp(restart[2].volume, "B") == 0 &&
          strcmp(restart[2].chapter, "1") == 0);
    CHECK(strcmp(restart[3].volume, "B") == 0 &&
          strcmp(restart[3].chapter, "2") == 0);

    /* Guest label: creds present but last login fell back to guest
     * (malformed file / encode failure set the note with NO retry
     * window — the header must still not claim "signed in"). A valid
     * cached token or no creds file clears the label. Guest-first
     * public browsing sets no note (no login attempted), so a
     * credentialed user with no cached token is not labelled guest:
     * that is the (false, true, false) case below. */
    CHECK(picco_md_guest_label(true, true, false));
    CHECK(!picco_md_guest_label(true, true, true));
    CHECK(!picco_md_guest_label(true, false, false));
    CHECK(!picco_md_guest_label(false, true, false));
    CHECK(!picco_md_guest_label(false, false, false));

    /* Follows paging: the feed is chapters, not series, so one
     * mass-uploaded series can fill a whole 50-chapter page and hide
     * every other followed series. Keep paging while the series list
     * is unfilled and pages come back full, up to a scan cap. */
    CHECK(picco_md_follows_more(1, 24, 50, 50, 50, 400));
    CHECK(picco_md_follows_more(23, 24, 50, 50, 450, -1));
    CHECK(!picco_md_follows_more(24, 24, 50, 50, 50, 400)); /* full */
    CHECK(!picco_md_follows_more(3, 24, 49, 50, 99, 99));   /* last page */
    CHECK(!picco_md_follows_more(3, 24, 50, 50, 500, 900)); /* scan cap */
    CHECK(!picco_md_follows_more(3, 24, 50, 50, 400, 400)); /* total hit */
    CHECK(!picco_md_follows_more(0, 24, 0, 50, 0, 0));      /* empty feed */

    /* Chapters truncation: cap hit mid-page still reaches offset ==
     * total, so dropped releases must flag it on their own. */
    CHECK(picco_md_chapters_truncated(550, 550, 512, 512, 50, 38));
    CHECK(picco_md_chapters_truncated(900, 600, 512, 512, 100, 0));
    CHECK(picco_md_chapters_truncated(-1, 600, 512, 512, 100, 0));
    CHECK(picco_md_chapters_truncated(-1, 550, 512, 512, 50, 38));
    CHECK(!picco_md_chapters_truncated(512, 512, 512, 512, 12, 0));
    CHECK(!picco_md_chapters_truncated(300, 300, 300, 512, 100, 0));
    CHECK(!picco_md_chapters_truncated(-1, 300, 300, 512, 100, 0));
    CHECK(!picco_md_chapters_truncated(0, 0, 0, 512, 0, 0));

    /* Guest-first (Harry 2026-12-20, MangaDex unreachable as guest):
     * public browsing must not wait on / fail with the login POST;
     * only /user/ endpoints (Follows) need a login attempt, and a
     * valid cached token is always used. */
    CHECK(!picco_md_login_needed(false, false));
    CHECK(!picco_md_login_needed(false, true));
    CHECK(picco_md_login_needed(true, false));
    CHECK(!picco_md_login_needed(true, true));

    /* Invisible blanks in API display strings: NBSP/narrow NBSP read
     * as a space, ZWSP/BOM/word-joiner/soft-hyphen drop, ZWNJ/ZWJ
     * keep. A title of only invisible blanks is not usable, so it
     * cannot shadow the real localized/alt title. */
    {
        char t1[] = "Foo\xC2\xA0" "Bar";          /* NBSP */
        char t2[] = "Foo\xE2\x80\xAF" "Bar";      /* narrow NBSP */
        char t3[] = "\xEF\xBB\xBF" "Foo\xE2\x80\x8B" "Bar\xE2\x81\xA0";
        char t4[] = "Foo\xC2\xAD" "Bar";          /* soft hyphen */
        char t5[] = "a\xE2\x80\x8C" "b\xE2\x80\x8D" "c"; /* ZWNJ/ZWJ */
        picco_md_clean_str(t1); CHECK(strcmp(t1, "Foo Bar") == 0);
        picco_md_clean_str(t2); CHECK(strcmp(t2, "Foo Bar") == 0);
        picco_md_clean_str(t3); CHECK(strcmp(t3, "FooBar") == 0);
        picco_md_clean_str(t4); CHECK(strcmp(t4, "FooBar") == 0);
        picco_md_clean_str(t5);
        CHECK(strcmp(t5, "a\xE2\x80\x8C" "b\xE2\x80\x8D" "c") == 0);
        CHECK(!picco_md_str_usable("\xE2\x80\x8B"));       /* ZWSP only */
        CHECK(!picco_md_str_usable("\xC2\xA0 \t"));        /* NBSP+space */
        CHECK(!picco_md_str_usable("\xEF\xBB\xBF"));       /* BOM only */
        CHECK(!picco_md_str_usable("\xE3\x80\x80"));       /* ideographic */
        CHECK(!picco_md_str_usable("\xE2\x80\x8E"));       /* LRM only */
        char t6[] = "Foo\xE3\x80\x80" "Bar\xE2\x80\x8F";   /* ideo+RLM */
        picco_md_clean_str(t6); CHECK(strcmp(t6, "Foo Bar") == 0);
        /* Ogham space and LS/PS were the blanks this table missed
         * (comics/Reddit/lock cards already fold them): they drew
         * tofu, an Ogham/LS-only title counted usable and shadowed
         * the real one, and the folder differed from its twin. */
        char t6a[] = "Foo\xE1\x9A\x80" "Bar";             /* Ogham */
        char t6b[] = "Foo\xE2\x80\xA8" "Bar\xE2\x80\xA9" "Baz";
        picco_md_clean_str(t6a); CHECK(strcmp(t6a, "Foo Bar") == 0);
        picco_md_clean_str(t6b); CHECK(strcmp(t6b, "Foo Bar Baz") == 0);
        CHECK(!picco_md_str_usable("\xE1\x9A\x80"));      /* Ogham only */
        CHECK(!picco_md_str_usable("\xE2\x80\xA8\xE2\x80\xA9"));
        char nm6[32];
        picco_md_safe_name("Foo\xE1\x9A\x80" "Bar", nm6, sizeof(nm6));
        CHECK(strcmp(nm6, "Foo Bar") == 0);
        CHECK(!picco_md_str_usable(""));
        CHECK(!picco_md_str_usable(NULL));
        CHECK(picco_md_str_usable("\xE2\x80\x8B" "x"));
        CHECK(picco_md_str_usable("x"));
        /* ASCII/C1 controls are the same class: a control-only en
         * title counted usable and shadowed the real localized
         * title with a blank row, and an embedded newline/tab in a
         * title reached the display (and glued the folder name). */
        char t7[] = "Foo\nBar\tBaz\rQux";
        picco_md_clean_str(t7);
        CHECK(strcmp(t7, "Foo Bar Baz Qux") == 0);
        char t8[] = "\x01" "Foo\x7f" "Bar\xC2\x85" "Baz\xC2\x9b" "Qux";
        picco_md_clean_str(t8);
        CHECK(strcmp(t8, "FooBar BazQux") == 0);
        CHECK(!picco_md_str_usable("\x01\x02\x7f"));
        CHECK(!picco_md_str_usable("\xC2\x85\xC2\x9b"));
        CHECK(picco_md_str_usable("\x01" "x"));
        char nm[32];
        picco_md_safe_name("Foo\nBar", nm, sizeof(nm));
        CHECK(strcmp(nm, "Foo Bar") == 0);
        /* Invisible operators/format controls the Reddit/Dash News
         * tables already drop: U+2061-2064, U+206A-206F, Arabic
         * mark U+061C, variation selectors U+FE00-FE0F and
         * interlinear anchors U+FFF9-FFFB drew tofu in titles,
         * an operator-only en title counted usable and shadowed
         * the real one, and the folder differed from its twin. */
        char t9[] = "Foo\xE2\x81\xA1" "Bar\xE2\x81\xA4" "Baz"
                    "\xE2\x81\xAA" "Qux\xE2\x81\xAF";
        picco_md_clean_str(t9); CHECK(strcmp(t9, "FooBarBazQux") == 0);
        char t10[] = "\xD8\x9C" "Foo\xEF\xB8\x80" "Bar\xEF\xB8\x8F"
                     "Baz\xEF\xBF\xB9" "Qux\xEF\xBF\xBB";
        picco_md_clean_str(t10);
        CHECK(strcmp(t10, "FooBarBazQux") == 0);
        CHECK(!picco_md_str_usable("\xE2\x81\xA2"));     /* inv. times */
        CHECK(!picco_md_str_usable("\xD8\x9C"));         /* Arabic mark */
        CHECK(!picco_md_str_usable("\xEF\xB8\x8F"));     /* VS16 only */
        CHECK(!picco_md_str_usable("\xEF\xBF\xBA"));     /* anchor only */
        picco_md_safe_name("Foo\xE2\x81\xA3" "Bar", nm, sizeof(nm));
        CHECK(strcmp(nm, "FooBar") == 0);
        picco_md_safe_name("\xEF\xB8\x8F", nm, sizeof(nm));
        CHECK(strcmp(nm, "Unknown") == 0);
    }

    /* A group credit with nothing safe_name keeps ("???", spaces,
     * dots, invisible blanks) must not invent an "[Unknown]" credit:
     * that folder differs from the same chapter's no-group folder,
     * so a later download duplicates the chapter instead of
     * resuming it. A group literally named "Unknown" keeps its
     * credit. */
    {
        char buf[96];
        picco_md_chapter_t g = mk("1", "???", 10, false);
        CHECK(picco_md_chapter_folder(&g, buf, sizeof(buf)));
        CHECK(strcmp(buf, "Ch.0001 (en)") == 0);
        g = mk("1", "   ", 10, false);
        CHECK(picco_md_chapter_folder(&g, buf, sizeof(buf)));
        CHECK(strcmp(buf, "Ch.0001 (en)") == 0);
        g = mk("1", "...", 10, false);
        CHECK(picco_md_chapter_folder(&g, buf, sizeof(buf)));
        CHECK(strcmp(buf, "Ch.0001 (en)") == 0);
        g = mk("1", "\xE2\x80\x8B", 10, false); /* ZWSP only */
        CHECK(picco_md_chapter_folder(&g, buf, sizeof(buf)));
        CHECK(strcmp(buf, "Ch.0001 (en)") == 0);
        g = mk("1", "\xE2\x80\x8E", 10, false); /* LRM only */
        CHECK(picco_md_chapter_folder(&g, buf, sizeof(buf)));
        CHECK(strcmp(buf, "Ch.0001 (en)") == 0);
        g = mk("1", "Unknown", 10, false);
        CHECK(picco_md_chapter_folder(&g, buf, sizeof(buf)));
        CHECK(strcmp(buf, "Ch.0001 (en) [Unknown]") == 0);
        g = mk("1", "Box", 10, false);
        CHECK(picco_md_chapter_folder(&g, buf, sizeof(buf)));
        CHECK(strcmp(buf, "Ch.0001 (en) [Box]") == 0);
    }

    printf(failures ? "%d FAILURES\n" : "all ok\n", failures);
    return failures ? 1 : 0;
}
