/* Host test: cc -Wall -Wextra -Werror -I.. test_picco_pair.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include "picco_pair_parse.h"

int main(void)
{
    assert(picco_pair_code_ok("ABC234"));
    assert(picco_pair_code_ok("ab12"));
    assert(!picco_pair_code_ok("AB1"));          /* too short */
    assert(!picco_pair_code_ok("ABCDEFGH"));     /* too long for code[8] */
    assert(!picco_pair_code_ok("AB&x=1"));       /* query smuggling */
    assert(!picco_pair_code_ok("AB 234"));
    assert(!picco_pair_code_ok(""));
    assert(!picco_pair_code_ok(NULL));

    assert(picco_pair_url_ok("https://script.google.com/macros/s/abc/exec?page=approve&code=ABC234"));
    assert(!picco_pair_url_ok("http://script.google.com/exec"));   /* downgrade */
    assert(!picco_pair_url_ok("https:///exec"));                   /* no host */
    assert(!picco_pair_url_ok("https://x.test/a b"));
    assert(!picco_pair_url_ok("https://x.test/a\"b"));
    assert(!picco_pair_url_ok("javascript:alert(1)"));
    assert(!picco_pair_url_ok(NULL));

    assert(picco_pair_token_ok("0123456789abcdef0123456789abcdef"));
    assert(!picco_pair_token_ok("short"));
    assert(!picco_pair_token_ok("has space in the token"));
    assert(!picco_pair_token_ok("tok&en=smuggled-value"));
    assert(!picco_pair_token_ok(NULL));

    assert(picco_pair_sep("https://x.test/exec") == '?');
    assert(picco_pair_sep("https://x.test/exec?x=1") == '&');
    assert(picco_pair_sep(NULL) == '?');

    puts("pair parse tests ok");
    return 0;
}
