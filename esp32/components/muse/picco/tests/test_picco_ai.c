/* Host tests for picco_ai_parse.h. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_ai.c -o /tmp/t && /tmp/t
 */
#include "picco_ai_parse.h"

#include <stdio.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    CHECK(picco_ai_task_valid("ask"));
    CHECK(picco_ai_task_valid("follow"));
    CHECK(!picco_ai_task_valid(""));
    CHECK(!picco_ai_task_valid(NULL));
    CHECK(!picco_ai_task_valid("ask&token=x"));
    CHECK(!picco_ai_task_valid("Ask"));
    CHECK(!picco_ai_task_valid("ask me"));
    CHECK(picco_ai_task_valid("translate-yue"));   /* reader Ask modes */
    CHECK(picco_ai_task_valid("translate-en"));
    CHECK(!picco_ai_task_valid("-ask"));
    CHECK(!picco_ai_task_valid("ask-"));
    CHECK(!picco_ai_task_valid("ask--me"));
    CHECK(picco_ai_task_valid("abcdefghijklmno"));    /* 15 fits task[16] */
    CHECK(!picco_ai_task_valid("abcdefghijklmnop"));  /* 16: no room for NUL */

    char buf[16];
    picco_ai_copy_utf8(buf, sizeof(buf), "hello");
    CHECK(strcmp(buf, "hello") == 0);
    /* Complete 3-byte char ending exactly at the cut is kept. */
    picco_ai_copy_utf8(buf, 6, "ab\xE2\x98\x83zz");   /* cap-1 = 5 bytes */
    CHECK(strcmp(buf, "ab\xE2\x98\x83") == 0);
    /* Split sequence at the cut is dropped whole. */
    picco_ai_copy_utf8(buf, 5, "ab\xE2\x98\x83zz");
    CHECK(strcmp(buf, "ab") == 0);
    picco_ai_copy_utf8(buf, 4, "ab\xE2\x98\x83zz");
    CHECK(strcmp(buf, "ab") == 0);
    /* Lone lead / orphan continuations / NULL. */
    picco_ai_copy_utf8(buf, 4, "abc\xE2");
    CHECK(strcmp(buf, "abc") == 0);
    picco_ai_copy_utf8(buf, 3, "\x98\x83x");
    CHECK(buf[0] == '\0');
    picco_ai_copy_utf8(buf, sizeof(buf), NULL);
    CHECK(buf[0] == '\0');
    picco_ai_copy_utf8(buf, 0, "x");   /* no crash */

    picco_ai_copy_status(buf, sizeof(buf), "bad\nnews\t\x01here");
    CHECK(strcmp(buf, "bad news  here") == 0);
    picco_ai_copy_status(NULL, 0, "x");   /* no crash */
    picco_ai_copy_answer(NULL, 0, "x");

    /* Token-bearing URL must be https with a host. */
    CHECK(picco_ai_url_https("https://script.google.com/macros/s/x/exec"));
    CHECK(picco_ai_url_https("HTTPS://script.google.com/exec"));
    CHECK(!picco_ai_url_https("http://script.google.com/exec"));
    CHECK(!picco_ai_url_https("script.google.com/exec"));
    CHECK(!picco_ai_url_https("https://"));
    CHECK(!picco_ai_url_https("https:///exec"));
    CHECK(!picco_ai_url_https("https://exa mple.com/exec"));
    CHECK(!picco_ai_url_https("https://example.com\\@evil.example/"));
    CHECK(!picco_ai_url_https(NULL));
    CHECK(!picco_ai_url_https("https:/\x01/example.com"));

    /* Answer: CRLF collapses, controls blank, newline/tab stay. */
    char ans[32];
    picco_ai_copy_answer(ans, sizeof(ans), "one\r\ntwo\x01\x7f\tthree\n");
    CHECK(strcmp(ans, "one\ntwo  \tthree\n") == 0);
    picco_ai_copy_answer(ans, 6, "ab\xE2\x98\x83zz");
    CHECK(strcmp(ans, "ab\xE2\x98\x83") == 0);

    /* Torn status copy: forced NULs, controls blanked. */
    char task[12], status[64];
    memset(task, 'a', sizeof(task));
    memset(status, 'b', sizeof(status));
    task[3] = '\n'; status[5] = '\x01'; status[63] = 'x';
    picco_ai_status_sane(task, sizeof(task), status, sizeof(status));
    CHECK(task[11] == '\0' && task[3] == ' ');
    CHECK(status[63] == '\0' && status[5] == ' ');
    picco_ai_status_sane(NULL, 0, NULL, 0);   /* no crash */

    /* HTTP failures name the code, not just Wi-Fi. */
    char m[64];
    picco_ai_http_message(0, m, sizeof(m));
    CHECK(strstr(m, "Wi-Fi") != NULL);
    picco_ai_http_message(403, m, sizeof(m));
    CHECK(strstr(m, "403") != NULL && strstr(m, "Connect") != NULL);
    picco_ai_http_message(404, m, sizeof(m));
    CHECK(strstr(m, "404") != NULL);
    picco_ai_http_message(500, m, sizeof(m));
    CHECK(strstr(m, "500") != NULL);
    picco_ai_http_message(500, NULL, 0);   /* no crash */

    /* Whitespace-only ok reply is not an answer. */
    CHECK(!picco_ai_has_content(NULL));
    CHECK(!picco_ai_has_content(""));
    CHECK(!picco_ai_has_content("  \n\t\r\x7f "));
    CHECK(picco_ai_has_content(" x "));
    CHECK(picco_ai_has_content("\xe4\xb8\xad"));

    /* URL encoding: an exactly-full buffer keeps the last byte
     * (the old loop dropped it, splitting trailing UTF-8). */
    char enc[16];
    picco_ai_url_encode("ab cd", enc, 9);        /* "ab%20cd" + NUL */
    CHECK(strcmp(enc, "ab%20cd") == 0);
    picco_ai_url_encode("\xe4\xb8\xad", enc, 10);  /* 3 bytes -> 9 chars + NUL */
    CHECK(strcmp(enc, "%E4%B8%AD") == 0);
    picco_ai_url_encode("abcdef", enc, 4);       /* truncates whole bytes */
    CHECK(strcmp(enc, "abc") == 0);
    picco_ai_url_encode("%ab", enc, 5);          /* "%25ab" needs 6: no split escape */
    CHECK(strcmp(enc, "%25a") == 0);
    picco_ai_url_encode(NULL, enc, sizeof(enc));
    CHECK(enc[0] == '\0');
    picco_ai_url_encode("x", NULL, 0);           /* no crash */

    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("picco_ai: all ok\n");
    return 0;
}
