/* Host tests for picco_reddit.c parser.
 *   cc -Wall -Wextra -Werror -I.. \
 *      -I../../../../managed_components/espressif__cjson/cJSON \
 *      test_picco_reddit.c ../picco_reddit.c ../picco_comics.c \
 *      ../../../../managed_components/espressif__cjson/cJSON/cJSON.c \
 *      -lm -o /tmp/t && /tmp/t
 */
#include "picco_reddit.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static const char *JSON =
    "{\"posts\":["
    "{\"post\":{\"id\":42,\"name\":\"What is  your\\nbest story?\","
    "\"body\":\"Mine is long.\\n\\nTell yours.\",\"nsfw\":false},"
    "\"counts\":{\"score\":123,\"upvotes\":130,\"downvotes\":7,"
    "\"comments\":45}},"
    "{\"post\":{\"name\":\"A cat\",\"url\":\"https://i.example/cat.jpg\","
    "\"nsfw\":false},\"counts\":{\"score\":9,\"comments\":2}},"
    "{\"post\":{\"name\":\"Spicy\",\"url\":\"https://i.example/x.png\","
    "\"nsfw\":true},\"counts\":{\"score\":1,\"comments\":1}},"
    "{\"post\":{\"name\":\"Link post\",\"url\":\"https://example.com/a\","
    "\"thumbnail_url\":\"https://i.example/t.jpeg\"},"
    "\"counts\":{\"score\":3,\"comments\":0}},"
    "{\"post\":{\"name\":\"Gone\",\"deleted\":true},"
    "\"counts\":{\"score\":0,\"comments\":0}},"
    "{\"post\":{\"name\":\"Modded\",\"removed\":true},"
    "\"counts\":{\"score\":0,\"comments\":0}}"
    "]}";

int main(void)
{
    picco_reddit_post_t posts[PICCO_REDDIT_MAX_POSTS];
    int n = picco_reddit_parse(JSON, false, posts, PICCO_REDDIT_MAX_POSTS);
    CHECK(n == 3);   /* NSFW + deleted + removed skipped */
    CHECK(strcmp(posts[0].title, "What is your best story?") == 0);
    CHECK(strcmp(posts[0].body, "Mine is long. Tell yours.") == 0);
    CHECK(posts[0].score == 123 && posts[0].comments == 45);
    CHECK(posts[0].id == 42);
    CHECK(posts[0].upvotes == 130 && posts[0].downvotes == 7);
    CHECK(posts[0].img[0] == '\0');
    CHECK(strcmp(posts[1].img, "https://i.example/cat.jpg") == 0);
    CHECK(strcmp(posts[2].img, "https://i.example/t.jpeg") == 0);

    n = picco_reddit_parse(JSON, true, posts, PICCO_REDDIT_MAX_POSTS);
    CHECK(n == 2);   /* images only */
    CHECK(strcmp(posts[0].title, "A cat") == 0);

    CHECK(picco_reddit_parse("not json", false, posts, 20) == 0);
    CHECK(picco_reddit_parse(NULL, false, posts, 20) == 0);
    CHECK(picco_reddit_parse(JSON, false, posts, 1) == 1);

    /* Exact top comments: wording/newlines kept, votes parsed,
     * deleted skipped. */
    static const char *CJSON =
        "{\"comments\":["
        "{\"comment\":{\"content\":\"Exact words here.\\n\\n"
        "Second paragraph,  untouched.\"},"
        "\"creator\":{\"name\":\"alice\"},"
        "\"counts\":{\"score\":88,\"upvotes\":90,\"downvotes\":2}},"
        "{\"comment\":{\"content\":\"gone\",\"deleted\":true},"
        "\"creator\":{\"name\":\"bob\"},\"counts\":{\"score\":1}},"
        "{\"comment\":{\"content\":\"Short one\"},"
        "\"creator\":{\"name\":\"carol\"},"
        "\"counts\":{\"score\":12,\"upvotes\":12,\"downvotes\":0}}"
        "]}";
    picco_reddit_comment_t top[PICCO_REDDIT_MAX_COMMENTS];
    int cn = picco_reddit_parse_comments(CJSON, top,
                                         PICCO_REDDIT_MAX_COMMENTS);
    CHECK(cn == 2);
    CHECK(strcmp(top[0].text,
                 "Exact words here.\n\nSecond paragraph,  untouched.")
          == 0);
    CHECK(strcmp(top[0].author, "alice") == 0);
    CHECK(top[0].score == 88 && top[0].upvotes == 90 &&
          top[0].downvotes == 2);
    CHECK(strcmp(top[1].text, "Short one") == 0);
    CHECK(picco_reddit_parse_comments("nope", top, 3) == 0);
    CHECK(picco_reddit_parse_comments(NULL, top, 3) == 0);

    /* Code.gs Reddit shapes */
    static const char *GAS =
        "{\"ok\":true,\"source\":\"reddit\",\"posts\":[{"
        "\"id\":\"abc123\",\"title\":\"Real AskReddit?\","
        "\"body\":\"Body text\",\"score\":500,\"upvotes\":520,"
        "\"downvotes\":20,\"comments\":99}]}";
    n = picco_reddit_parse_gas(GAS, posts, PICCO_REDDIT_MAX_POSTS);
    CHECK(n == 1);
    CHECK(strcmp(posts[0].rid, "abc123") == 0);
    CHECK(posts[0].upvotes == 520 && posts[0].downvotes == 20);
    CHECK(picco_reddit_parse_gas(
              "{\"ok\":false,\"error\":\"reddit_not_configured\"}",
              posts, 20) == 0);
    static const char *GASC =
        "{\"ok\":true,\"comments\":[{\"text\":\"Exact\\nwords\","
        "\"author\":\"dana\",\"score\":77,\"upvotes\":80,"
        "\"downvotes\":3}]}";
    cn = picco_reddit_parse_gas_comments(GASC, top,
                                         PICCO_REDDIT_MAX_COMMENTS);
    CHECK(cn == 1);
    CHECK(strcmp(top[0].text, "Exact\nwords") == 0);
    CHECK(top[0].upvotes == 80 && top[0].downvotes == 3);

    static const char *GASS =
        "{\"ok\":true,\"subs\":[{\"name\":\"manga\","
        "\"subscribers\":2500000,\"desc\":\"All manga\"},"
        "{\"name\":\"manhwa\",\"subscribers\":900000,"
        "\"desc\":\"Korean comics\"}]}";
    picco_reddit_sub_t subs[PICCO_REDDIT_MAX_SUBS];
    int sn = picco_reddit_parse_gas_subs(GASS, subs,
                                         PICCO_REDDIT_MAX_SUBS);
    CHECK(sn == 2);
    CHECK(strcmp(subs[0].name, "manga") == 0);
    CHECK(subs[0].subscribers == 2500000);
    CHECK(strcmp(subs[1].desc, "Korean comics") == 0);
    CHECK(picco_reddit_parse_gas_subs(
              "{\"ok\":false,\"error\":\"unknown_action\"}",
              subs, 12) == 0);

    /* Comment packing: short ones share a page to fill the screen,
     * a long one gets its own page, never zero progress. */
    {
        int h[5] = {80, 90, 400, 70, 60};
        CHECK(picco_reddit_comment_page_end(h, 5, 0, 500) == 2);
        CHECK(picco_reddit_comment_page_end(h, 5, 2, 500) == 4); /* long + short fills */
        CHECK(picco_reddit_comment_page_end(h, 5, 4, 500) == 5);
        int big[2] = {900, 50};
        CHECK(picco_reddit_comment_page_end(big, 2, 0, 500) == 1);
        CHECK(picco_reddit_comment_page_end(big, 2, 1, 500) == 2);
        CHECK(picco_reddit_comment_page_end(NULL, 0, 0, 500) == 0);
        CHECK(picco_reddit_comment_page_end(h, 5, 5, 500) == 5);
    }

    if (failures) printf("%d failures\n", failures);
    else printf("all reddit tests passed\n");
    return failures ? 1 : 0;
}
