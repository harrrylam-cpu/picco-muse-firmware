/* Host simulation of crash-quarantine (Harry via Boss 2026-12-25:
 * "crash-quarantine after one crash").
 * cc -Wall -Wextra -Werror -fsanitize=address,undefined \
 *    test_picco_quarantine.c -o /tmp/test_picco_quarantine */
#include "../picco_quarantine.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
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

/* Source-order layout check: the mark->forgive->open ordering
 * lives in picco_ui.cpp call sites no host binary can run, so
 * pin it textually. Forgiving before the suspect mark landed
 * erased the quarantine when the mark then failed or the open
 * crashed, and the crasher auto-resumed next boot. */
static char *read_ui_source(void)
{
    const char *paths[] = {
        "../picco_ui.cpp",
        "esp32/components/muse/picco/picco_ui.cpp",
    };
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        FILE *f = fopen(paths[i], "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        char *buf = malloc((size_t)n + 1);
        assert(buf);
        assert(fread(buf, 1, (size_t)n, f) == (size_t)n);
        buf[n] = '\0';
        fclose(f);
        return buf;
    }
    assert(!"picco_ui.cpp not found (run from tests/ or repo root)");
    return NULL;
}
/* First occurrence of needle at/after start, bounded by end. */
static const char *find_in(const char *start, const char *end,
                           const char *needle)
{
    const char *p = strstr(start, needle);
    return (p && (!end || p < end)) ? p : NULL;
}
static void assert_order(const char *src, const char *fn_start,
                         const char *fn_end, const char *a,
                         const char *b, const char *c)
{
    const char *s = strstr(src, fn_start);
    assert(s);
    const char *e = fn_end ? strstr(s, fn_end) : NULL;
    assert(!fn_end || e);
    const char *pa = find_in(s, e, a);
    const char *pb = pa ? find_in(pa, e, b) : NULL;
    const char *pc = pb ? find_in(pb, e, c) : NULL;
    if (!pa || !pb || !pc)
        fprintf(stderr, "order fail in %s: %s -> %s -> %s\n",
                fn_start, a, b, c);
    assert(pa && pb && pc);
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

    /* Manual-retry plan: mark first, forgive second, open third.
     * Forgive only on a proven YES lookup — UNKNOWN (SD error)
     * must not rewrite the list, and auto-open stays blocked
     * for YES and UNKNOWN alike. */
    {
        picco_q_retry_t p;
        p = picco_q_retry_plan(PICCO_Q_LOOKUP_YES, true);
        assert(p.allowed && p.forgive_after_mark);
        p = picco_q_retry_plan(PICCO_Q_LOOKUP_YES, false);
        assert(!p.allowed && !p.forgive_after_mark);
        p = picco_q_retry_plan(PICCO_Q_LOOKUP_UNKNOWN, true);
        assert(p.allowed && !p.forgive_after_mark);
        p = picco_q_retry_plan(PICCO_Q_LOOKUP_UNKNOWN, false);
        assert(!p.allowed && !p.forgive_after_mark);
        p = picco_q_retry_plan(PICCO_Q_LOOKUP_NO, true);
        assert(p.allowed && !p.forgive_after_mark);
        p = picco_q_retry_plan(PICCO_Q_LOOKUP_NO, false);
        assert(p.allowed && !p.forgive_after_mark);
    }

    /* Layout: every manual-retry call site marks the suspect
     * before forgiving, and forgives before the risky open. */
    {
        char *src = read_ui_source();
        /* Async document open: worker marks, then forgives the
         * queued flag, then decodes/opens. */
        assert_order(src, "static void open_job_run",
                     "static void open_worker",
                     "suspect_mark(job->manga",
                     "quarantine_forgive(",
                     "manga_open_and_decode(job");
        /* Sync document open: same order inline. */
        assert_order(src, "static bool open_document_ex",
                     "static bool open_document(",
                     "suspect_mark(qkind, path)",
                     "quarantine_forgive(qkind, path)",
                     "open_document_inner(path");
        /* The async job carries the forgive flag (PSRAM job). */
        assert_order(src, "static bool open_document_ex",
                     "static bool open_document(",
                     "job->forgive_q", "start_open_job(job)",
                     "suspect_mark(qkind, path)");
        /* Apps: guard arm (mark) inside inner, then forgive,
         * then dispatch; open_app itself never forgives. */
        assert_order(src, "static bool open_app_inner(int i, bool forgive_q)\n{",
                     "static void row_box",
                     "app_guard_arm(app_identity_hash",
                     "quarantine_forgive(",
                     "open_tetris()");
        {
            const char *s = strstr(src, "static bool open_app(int i, bool count_use)\n{");
            const char *e = strstr(s, "static bool open_app_inner(int i, bool forgive_q)\n{");
            assert(s && e && !find_in(s, e, "quarantine_forgive("));
        }
        /* Hub children: lookup, arm, forgive, dispatch. */
        assert_order(src, "static bool hub_open_child(const char *type, bool manual)\n{",
                     "static void play_action(int row, bool pager)\n{",
                     "quarantine_lookup(\"app\", type)",
                     "app_guard_arm(hub_type_hash(type), type)",
                     "quarantine_forgive(\"app\", type)");
        /* Home tiles: lookup, arm with the canonical qid (never
         * the display label), forgive qid + legacy label, then
         * dispatch. */
        assert_order(src, "static void activate_tile(int idx)\n{",
                     "static void tile_long_press",
                     "quarantine_lookup(\"app\", qid)",
                     "app_guard_arm(home_tile_hash(idx), qid)",
                     "quarantine_forgive(\"app\", qid)");
        {
            const char *s = strstr(src,
                                   "static void activate_tile(int idx)\n{");
            const char *e = strstr(s, "static void tile_long_press");
            assert(s && e);
            assert(!find_in(s, e,
                            "app_guard_arm(home_tile_hash(idx), "
                            "HOME_LABELS"));
            const char *legacy =
                find_in(s, e, "quarantine_forgive(\"app\", "
                              "HOME_LABELS[idx])");
            const char *dispatch = find_in(s, e, "switch (idx) {");
            assert(legacy && dispatch && legacy < dispatch);
        }
        /* Stats forgive toast only when the rewrite landed. */
        assert_order(src, "forgive quarantined: explicit tap only",
                     "static void open_stats(void)",
                     "if (quarantine_forgive(nullptr, nullptr))",
                     "toast(\"Quarantine forgiven",
                     "request_draw()");
        /* Boot resume of plain pages quarantine-checks first. */
        assert_order(src, "static void load_ui_state(void)",
                     "static void keep_built_in_muse_token",
                     "picco_home_resume_tile(",
                     "quarantined_id(\"app\"",
                     "open_comics()");
        free(src);
    }

    printf("test_picco_quarantine OK\n");
    return 0;
}
