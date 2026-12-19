/* Host tests: Home-screen helpers.
 * cc -Wall -Wextra -Werror test_picco_home.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_home.h"

int main(void)
{
    char buf[16];
    picco_home_badge(buf, sizeof(buf), 0);
    assert(strcmp(buf, "0") == 0);
    picco_home_badge(buf, sizeof(buf), 3079);
    assert(strcmp(buf, "3079") == 0);
    picco_home_badge(buf, sizeof(buf), 9999);
    assert(strcmp(buf, "9999") == 0);
    picco_home_badge(buf, sizeof(buf), 10000);
    assert(strcmp(buf, "9999+") == 0);
    picco_home_badge(buf, sizeof(buf), 123456);
    assert(strcmp(buf, "9999+") == 0);
    picco_home_badge(buf, sizeof(buf), -5);
    assert(strcmp(buf, "0") == 0);
    picco_home_badge(NULL, 0, 5);          /* no crash */
    buf[0] = 'x';
    picco_home_badge(buf, 0, 5);
    assert(buf[0] == 'x');

    assert(picco_home_continue_mins(-1) == 0);
    assert(picco_home_continue_mins(0) == 0);
    assert(picco_home_continue_mins(1) == 1);
    assert(picco_home_continue_mins(900) == 1);
    assert(picco_home_continue_mins(901) == 2);
    assert(picco_home_continue_mins(900 * 60) == 60);
    assert(picco_home_continue_mins(2000000000) == (100000000 + 899) / 900);

    assert(picco_home_doc_gone(true, true, false));
    assert(!picco_home_doc_gone(true, true, true));
    assert(!picco_home_doc_gone(true, false, false));  /* SD out: keep */
    assert(!picco_home_doc_gone(false, true, false));

    printf("all home tests passed\n");
    return 0;
}
