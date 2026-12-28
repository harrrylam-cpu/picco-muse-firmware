/* Host simulation of crash-quarantine (Harry via Boss 2026-12-25:
 * "crash-quarantine after one crash").
 * cc -Wall -Wextra -Werror -fsanitize=address,undefined \
 *    test_picco_quarantine.c -o /tmp/test_picco_quarantine */
#include "../picco_quarantine.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* In-memory stand-in for opening_bad.txt lines. */
static char s_bad[8][256];
static int s_nbad;

static bool bad_contains(const char *kind, const char *id)
{
    for (int i = 0; i < s_nbad; i++)
        if (picco_q_line_matches(s_bad[i], kind, id)) return true;
    return false;
}
static void bad_add(const char *kind, const char *reason, const char *id)
{
    if (bad_contains(kind, id)) return;   /* dedupe */
    assert(s_nbad < 8);
    assert(picco_q_format_line(s_bad[s_nbad], sizeof(s_bad[0]),
                               kind, reason, id) > 0);
    s_nbad++;
}
static void bad_forgive(const char *kind, const char *id)  /* manual tap */
{
    int w = 0;
    for (int i = 0; i < s_nbad; i++)
        if (!picco_q_line_matches(s_bad[i], kind, id))
            memmove(s_bad[w++], s_bad[i], sizeof(s_bad[0]));
    s_nbad = w;
}

/* One boot: suspect recorded before the risky open (kind/id, or
 * NULL when unknown), guard armed, crash or clean reset. */
static picco_q_boot_t boot(bool crash, const char *kind, const char *id,
                           bool guard_armed)
{
    picco_q_boot_t act =
        picco_q_boot_decide(crash, kind != NULL, guard_armed);
    if (act == PICCO_Q_QUARANTINE) bad_add(kind, "crash", id);
    return act;
}

int main(void)
{
    const char *book = "/sdcard/books/Pride.epub";
    const char *manga = "/sdcard/manga/Gantz E/Vol.01 Ch.0001";

    /* Bad boot -> quarantine after ONE crash, persisted entry. */
    assert(boot(true, "book", book, true) == PICCO_Q_QUARANTINE);
    assert(bad_contains("book", book));
    /* Auto-resume blocked, manual tap allowed (and forgives). */
    assert(!picco_q_open_allowed(bad_contains("book", book), false));
    assert(picco_q_open_allowed(bad_contains("book", book), true));
    bad_forgive("book", book);
    assert(!bad_contains("book", book));
    assert(picco_q_open_allowed(false, false));

    /* Repeat crash after manual retry -> re-quarantine. */
    assert(boot(true, "book", book, true) == PICCO_Q_QUARANTINE);
    assert(bad_contains("book", book));
    /* Clean boots / sleep never auto-clear the quarantine. */
    assert(boot(false, NULL, NULL, false) == PICCO_Q_CLEAR_SUSPECT);
    assert(bad_contains("book", book));
    bad_forgive("book", book);

    /* Clean boot with a suspect (OTA/sleep reboot mid-open):
     * never quarantine a good book. */
    assert(boot(false, "book", book, true) == PICCO_Q_CLEAR_SUSPECT);
    assert(!bad_contains("book", book));

    /* Manga chapter suspect quarantines the same way. */
    assert(boot(true, "manga", manga, true) == PICCO_Q_QUARANTINE);
    assert(bad_contains("manga", manga));
    assert(!bad_contains("book", manga));   /* kind-scoped */

    /* Unknown suspect + guard: quarantine resume state only,
     * no content entry invented. */
    int before = s_nbad;
    assert(boot(true, NULL, NULL, true) == PICCO_Q_RESUME_ONLY);
    assert(s_nbad == before);

    /* Crash with nothing armed/recorded: nothing to quarantine. */
    assert(boot(true, NULL, NULL, false) == PICCO_Q_NONE);
    assert(s_nbad == before);

    /* App suspect. */
    assert(boot(true, "app", "tetris", true) == PICCO_Q_QUARANTINE);
    assert(bad_contains("app", "tetris"));

    /* Legacy bare-path lines (pre-existing opening_bad.txt) parse
     * as book/open and still match + forgive. */
    char kind[16], reason[24], id[224];
    assert(picco_q_parse_line(book, kind, sizeof(kind), reason,
                              sizeof(reason), id, sizeof(id)));
    assert(strcmp(kind, "book") == 0 && strcmp(id, book) == 0);
    assert(picco_q_line_matches(book, "book", book));

    /* Round-trip + torn/blank lines rejected, truncation refused. */
    char line[256];
    assert(picco_q_format_line(line, sizeof(line), "manga", "crash",
                               manga) > 0);
    assert(picco_q_parse_line(line, kind, sizeof(kind), reason,
                              sizeof(reason), id, sizeof(id)));
    assert(strcmp(kind, "manga") == 0 && strcmp(reason, "crash") == 0 &&
           strcmp(id, manga) == 0);
    assert(!picco_q_parse_line("", kind, sizeof(kind), reason,
                               sizeof(reason), id, sizeof(id)));
    assert(!picco_q_parse_line("manga\tcrash\t", kind, sizeof(kind),
                               reason, sizeof(reason), id, sizeof(id)));
    assert(picco_q_format_line(line, 8, "manga", "crash", manga) < 0);

    /* Diagnostics payload: count + name/kind/reason per item. */
    char diag[512];
    picco_q_diag_t d;
    picco_q_diag_init(&d, diag, sizeof(diag));
    picco_q_diag_add(&d, "book\tcrash\t/sdcard/books/Pride.epub\n");
    picco_q_diag_add(&d, "manga\tcrash\t/sdcard/manga/Gantz E/Ch.0001\n");
    picco_q_diag_add(&d, "\n");            /* blank: not counted */
    picco_q_diag_add(&d, "app\tcrash\t\n"); /* torn: not counted */
    assert(picco_q_diag_finish(&d) == 2);
    assert(strstr(diag, "quarantine: 2") != NULL);
    assert(strstr(diag, "- Pride.epub (book, crash)") != NULL);
    assert(strstr(diag, "- Ch.0001 (manga, crash)") != NULL);
    assert(strstr(diag, "truncated") == NULL);

    /* Absent/empty list parses as zero, stated explicitly. */
    picco_q_diag_init(&d, diag, sizeof(diag));
    assert(picco_q_diag_finish(&d) == 0);
    assert(strcmp(diag, "quarantine: 0") == 0);

    /* Byte cap: overflow items counted, truncation stated,
     * output never exceeds the cap. */
    char small[96];
    picco_q_diag_init(&d, small, sizeof(small));
    for (int i = 0; i < 10; i++) {
        char l[256];
        snprintf(l, sizeof(l), "book\tcrash\t/sdcard/books/Book-%d.epub", i);
        picco_q_diag_add(&d, l);
    }
    assert(picco_q_diag_finish(&d) == 10);
    assert(strlen(small) < sizeof(small));
    assert(strstr(small, "quarantine: 10") != NULL);
    assert(strstr(small, "more, truncated") != NULL);
    assert(strstr(small, "Book-9") == NULL);

    /* Forgive rewrite filter: forgiving one of 40 entries keeps
     * the other 39 — the old 32-entry keep buffer in the UI
     * silently un-quarantined entries past the cap. */
    int kept = 0;
    bool kept_last = false;
    for (int i = 0; i < 40; i++) {
        char l[256], idb[64];
        snprintf(idb, sizeof(idb), "/sdcard/books/b%d.epub", i);
        assert(picco_q_format_line(l, sizeof(l), "book", "crash",
                                   idb) > 0);
        if (picco_q_forgive_keep(l, "book", "/sdcard/books/b0.epub")) {
            kept++;
            if (i == 39) kept_last = true;
        }
    }
    assert(kept == 39 && kept_last);
    /* Kind-scoped: same id under another kind keeps. */
    assert(picco_q_forgive_keep("manga\tcrash\t/sdcard/books/b0.epub",
                                "book", "/sdcard/books/b0.epub"));
    /* Forgive-all (Stats button) keeps nothing; blanks drop;
     * torn lines keep (never delete what we cannot parse). */
    assert(!picco_q_forgive_keep("book\tcrash\t/sdcard/books/b1.epub",
                                 NULL, NULL));
    assert(!picco_q_forgive_keep("", "book", book));
    assert(!picco_q_forgive_keep("\n", "book", book));
    assert(picco_q_forgive_keep("app\tcrash\t", "book", book));

    /* Lookup: only ENOENT proves not-quarantined. */
    assert(picco_q_lookup_decide(true, false, false) ==
           PICCO_Q_LOOKUP_YES);
    assert(picco_q_lookup_decide(false, true, false) ==
           PICCO_Q_LOOKUP_NO);
    assert(picco_q_lookup_decide(false, false, false) ==
           PICCO_Q_LOOKUP_UNKNOWN);
    assert(picco_q_lookup_decide(false, true, true) ==
           PICCO_Q_LOOKUP_UNKNOWN);

    printf("test_picco_quarantine OK\n");
    return 0;
}
