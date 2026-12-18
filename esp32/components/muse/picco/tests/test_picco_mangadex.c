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

    /* Chapter folders match the library parser's shape. */
    picco_md_chapter_t f = mk("1", "Box", 42, false);
    snprintf(f.volume, sizeof(f.volume), "1");
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Vol.01 Ch.0001 (en) [Box]") == 0);
    f = mk("10.5", "", 3, false);
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Ch.0010.50 (en)") == 0);
    f = mk("", "Box", 3, false);
    CHECK(picco_md_chapter_folder(&f, buf, sizeof(buf)));
    CHECK(strcmp(buf, "Oneshot (en) [Box]") == 0);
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

    printf(failures ? "%d FAILURES\n" : "all ok\n", failures);
    return failures ? 1 : 0;
}
