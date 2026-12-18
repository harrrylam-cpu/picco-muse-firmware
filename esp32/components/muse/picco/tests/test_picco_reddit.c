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
    "{\"post\":{\"name\":\"What is  your\\nbest story?\","
    "\"body\":\"Mine is long.\\n\\nTell yours.\",\"nsfw\":false},"
    "\"counts\":{\"score\":123,\"comments\":45}},"
    "{\"post\":{\"name\":\"A cat\",\"url\":\"https://i.example/cat.jpg\","
    "\"nsfw\":false},\"counts\":{\"score\":9,\"comments\":2}},"
    "{\"post\":{\"name\":\"Spicy\",\"url\":\"https://i.example/x.png\","
    "\"nsfw\":true},\"counts\":{\"score\":1,\"comments\":1}},"
    "{\"post\":{\"name\":\"Link post\",\"url\":\"https://example.com/a\","
    "\"thumbnail_url\":\"https://i.example/t.jpeg\"},"
    "\"counts\":{\"score\":3,\"comments\":0}}"
    "]}";

int main(void)
{
    picco_reddit_post_t posts[PICCO_REDDIT_MAX_POSTS];
    int n = picco_reddit_parse(JSON, false, posts, PICCO_REDDIT_MAX_POSTS);
    CHECK(n == 3);   /* NSFW skipped */
    CHECK(strcmp(posts[0].title, "What is your best story?") == 0);
    CHECK(strcmp(posts[0].body, "Mine is long. Tell yours.") == 0);
    CHECK(posts[0].score == 123 && posts[0].comments == 45);
    CHECK(posts[0].img[0] == '\0');
    CHECK(strcmp(posts[1].img, "https://i.example/cat.jpg") == 0);
    CHECK(strcmp(posts[2].img, "https://i.example/t.jpeg") == 0);

    n = picco_reddit_parse(JSON, true, posts, PICCO_REDDIT_MAX_POSTS);
    CHECK(n == 2);   /* images only */
    CHECK(strcmp(posts[0].title, "A cat") == 0);

    CHECK(picco_reddit_parse("not json", false, posts, 20) == 0);
    CHECK(picco_reddit_parse(NULL, false, posts, 20) == 0);
    CHECK(picco_reddit_parse(JSON, false, posts, 1) == 1);

    if (failures) printf("%d failures\n", failures);
    else printf("all reddit tests passed\n");
    return failures ? 1 : 0;
}
