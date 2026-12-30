/* Host tests for picco_journal.c. Not built into the firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_journal.c \
 *      ../picco_journal.c ../picco_libindex.c ../picco_library.c \
 *      -o /tmp/t && /tmp/t
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "picco_journal.h"

int main(void)
{
    /* Parse: lines accumulate, junk skipped, pct clamped, flags masked. */
    const char *text =
        "deadbeef 256 40 3 1000\n"
        "not a journal line\n"
        "00000000 256 100 9 9\n"          /* zero hash skipped */
        "cafef00d 768 250 5 2000\n"
        "deadbeef 256 100 7 3000\n"       /* finished, newer */
        "12345678 4294967295 10 1 1\n";  /* flags masked to fin|fav */
    picco_journal_entry_t entries[8];
    size_t n = picco_journal_parse(text, strlen(text), entries, 8);
    assert(n == 3);
    assert(entries[0].path_hash == 0xdeadbeefu);
    assert(entries[0].progress_pct == 100 && entries[0].open_seq == 7);
    assert(entries[1].flags == (PICCO_LIBIDX_F_FINISHED | PICCO_LIBIDX_F_FAV));
    assert(entries[1].progress_pct == 100);
    assert(entries[2].flags == (PICCO_LIBIDX_F_FINISHED | PICCO_LIBIDX_F_FAV));

    /* Cap respected. */
    assert(picco_journal_parse(text, strlen(text), entries, 1) == 1);

    /* Format round-trips through parse. */
    picco_journal_entry_t e = {0xabc12345u, PICCO_LIBIDX_F_FAV, 55, 42, 777};
    char line[96];
    size_t w = picco_journal_format(&e, line, sizeof(line));
    assert(w > 0 && line[w - 1] == '\n');
    picco_journal_entry_t back[1];
    assert(picco_journal_parse(line, w, back, 1) == 1);
    assert(back[0].path_hash == e.path_hash && back[0].flags == e.flags);
    assert(back[0].progress_pct == 55 && back[0].open_seq == 42);
    assert(picco_journal_format(&e, line, 8) == 0);

    /* Merge: finished sticks, tombstone clears, unknown ignored. */
    picco_libidx_rec_t recs[3];
    memset(recs, 0, sizeof(recs));
    recs[0].path_hash = 0xdeadbeefu;
    recs[1].path_hash = 0xcafef00du;
    recs[1].flags = PICCO_LIBIDX_F_FINISHED | PICCO_LIBIDX_F_FAV;
    recs[1].progress_pct = 100;
    recs[2].path_hash = 0x99999999u;
    picco_journal_entry_t merge_in[3] = {
        {0xdeadbeefu, PICCO_LIBIDX_F_FINISHED, 100, 7, 3000},
        {0xcafef00du, 0, 0, 8, 4000},          /* tombstone */
        {0x11111111u, PICCO_LIBIDX_F_FAV, 0, 1, 1}, /* no record */
    };
    assert(picco_journal_merge(recs, 3, merge_in, 3, NULL, NULL) == 2);
    assert(recs[0].flags & PICCO_LIBIDX_F_FINISHED);
    assert(recs[0].progress_pct == 100 && recs[0].open_seq == 7);
    assert(!(recs[1].flags & (PICCO_LIBIDX_F_FINISHED | PICCO_LIBIDX_F_FAV)));
    assert(recs[1].progress_pct == 0 && recs[1].open_seq == 8);
    assert(recs[2].flags == 0);

    size_t fin = 9, unread = 9, fav = 9;
    picco_journal_counts(recs, 3, &fin, &unread, &fav);
    assert(fin == 1 && unread == 2 && fav == 0);

    /* Append + re-read via a temp file. */
    const char *tmp = "/tmp/picco_journal_test.txt";
    remove(tmp);
    assert(picco_journal_append(tmp, &e));
    assert(!picco_journal_append(tmp, &(picco_journal_entry_t){0}));
    FILE *f = fopen(tmp, "rb");
    assert(f);
    char buf[256];
    size_t rd = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    assert(picco_journal_parse(buf, rd, back, 1) == 1);
    remove(tmp);
    /* .bak-only journal: append restores history first. */
    remove("/tmp/picco_journal_test.txt.bak");
    f = fopen("/tmp/picco_journal_test.txt.bak", "wb");
    assert(f); fputs("aaaa0009 256 100 1 1000\n", f); fclose(f);
    assert(picco_journal_append(tmp, &e));
    f = fopen(tmp, "rb"); assert(f);
    rd = fread(buf, 1, sizeof(buf) - 1, f); fclose(f); buf[rd] = 0;
    assert(strstr(buf, "aaaa0009") && strstr(buf, "abc12345"));
    remove(tmp); remove("/tmp/picco_journal_test.txt.bak");

/* Accumulation: finish then reopen keeps finished; open then
     * finish keeps open_seq; clear line tombstones; '-' rejected. */
    const char *acc =
        "aaaa0001 256 100 0 5000\n"   /* finish */
        "aaaa0001 0 1 9 6000\n"       /* reopen */
        "aaaa0002 0 1 4 1000\n"       /* open */
        "aaaa0002 256 100 0 2000\n"   /* finish */
        "aaaa0003 768 100 3 1000\n"
        "aaaa0003 0 0 3 2000\n"       /* clear */
        "aaaa0004 256 100 -1 1000\n"  /* corrupt: rejected */
        "aaaa0005 256 100 3 1000 junk\n";
    assert(picco_journal_parse(acc, strlen(acc), entries, 8) == 3);
    assert(entries[0].flags & PICCO_LIBIDX_F_FINISHED);
    assert(entries[0].progress_pct == 100 && entries[0].open_seq == 9);
    assert(entries[1].flags & PICCO_LIBIDX_F_FINISHED);
    assert(entries[1].open_seq == 4 && entries[1].opened_ts == 2000);
    assert(entries[2].flags == PICCO_JOURNAL_F_CLEARED &&
           entries[2].progress_pct == 0);

    /* Strict fields: overflow/shifted/CRLF handling. */
    const char *strict =
        "bbbb0001 256 100 99999999999999999999 1000\n" /* seq overflow */
        "bbbb0002 256 100 3 4294967296\n"              /* ts > u32 */
        "1bbbb0003 256 100 3 1000\n"                   /* 9-digit hash */
        "bbbb0004 256 100 3 1000\r\n"                 /* CRLF ok */
        "bbbb0005  256 100 3 1000\n"                   /* double space */
        "bbbb0006 256 100 3\n";                        /* missing field */
    assert(picco_journal_parse(strict, strlen(strict), entries, 8) == 1);
    assert(entries[0].path_hash == 0xbbbb0004u);

    /* Append after a torn tail starts a fresh line: the new entry
     * must survive parse instead of gluing onto the partial line. */
    const char *tmp2 = "/tmp/picco_journal_test.txt";
    FILE *tf = fopen(tmp2, "wb");
    assert(tf);
    fputs("cccc0001 256 10", tf);   /* crash mid-append: no newline */
    assert(fclose(tf) == 0);
    picco_journal_entry_t app = {0xcccc0002u, PICCO_LIBIDX_F_FAV, 55, 3, 9000};
    assert(picco_journal_append(tmp2, &app));
    assert(picco_journal_append(tmp2, &app));   /* clean tail: no blank line */
    tf = fopen(tmp2, "rb");
    assert(tf);
    char buf2[256];
    size_t got = fread(buf2, 1, sizeof(buf2) - 1, tf);
    fclose(tf);
    buf2[got] = '\0';
    assert(strstr(buf2, "\n\n") == NULL);
    assert(picco_journal_parse(buf2, got, entries, 8) == 1);
    assert(entries[0].path_hash == 0xcccc0002u);
    assert(entries[0].flags & PICCO_LIBIDX_F_FAV);
    remove(tmp2);

    /* Tombstone then reopen: clear must survive the partial open
     * line (grown chapter leaves the read lane for good), and a
     * later finish reinstates it. */
    {
        const char *txt =
            "aaaa0001 256 100 5 100\n"   /* finished */
            "aaaa0001 0 0 0 0\n"         /* tombstone */
            "aaaa0001 0 1 9 200\n";      /* reopen */
        size_t n = picco_journal_parse(txt, strlen(txt), entries, 8);
        assert(n == 1);
        assert(entries[0].flags & PICCO_JOURNAL_F_CLEARED);
        picco_libidx_rec_t rec;
        memset(&rec, 0, sizeof(rec));
        rec.path_hash = 0xaaaa0001u;
        rec.flags = PICCO_LIBIDX_F_FINISHED;
        rec.progress_pct = 100;
        assert(picco_journal_merge(&rec, 1, entries, n, NULL, NULL) == 1);
        assert(!(rec.flags & PICCO_LIBIDX_F_FINISHED));
        const char *txt2 =
            "aaaa0001 0 0 0 0\n"
            "aaaa0001 256 100 0 300\n";
        n = picco_journal_parse(txt2, strlen(txt2), entries, 8);
        assert(n == 1 && (entries[0].flags & PICCO_LIBIDX_F_FINISHED));
        assert(!(entries[0].flags & PICCO_JOURNAL_F_CLEARED));
    }

    /* Hash collision: finished entry must finish NEITHER record. */
    {
        const char *txt = "deadbeef 256 100 5 100\n";
        size_t n = picco_journal_parse(txt, strlen(txt), entries, 8);
        picco_libidx_rec_t recs[2];
        memset(recs, 0, sizeof(recs));
        recs[0].path_hash = recs[1].path_hash = 0xdeadbeefu;
        assert(picco_journal_merge(recs, 2, entries, n, NULL, NULL) == 0);
        assert(!(recs[0].flags & PICCO_LIBIDX_F_FINISHED));
        assert(!(recs[1].flags & PICCO_LIBIDX_F_FINISHED));
    }

    /* Streaming fold for one hash matches whole-file parse:
     * finish survives a later open line, tombstone clears it, a
     * later finish revives it; other hashes never fold in. */
    {
        const char *lines[] = {
            "deadbeef 0 1 10 100\n",      /* open */
            "cafef00d 256 100 10 100\n",  /* other item finished */
            "deadbeef 256 100 0 200\n",   /* finish */
            "deadbeef 0 1 300 300\n",     /* reopen: keep finish */
        };
        picco_journal_entry_t acc = {0};
        for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
            picco_journal_entry_t e;
            assert(picco_journal_parse(lines[i], strlen(lines[i]),
                                       &e, 1) == 1);
            if (e.path_hash == 0xdeadbeefu) picco_journal_fold(&acc, &e);
        }
        assert(acc.flags & PICCO_LIBIDX_F_FINISHED);
        assert(acc.open_seq == 300 && acc.progress_pct == 100);
        picco_journal_entry_t e;
        const char *tomb = "deadbeef 0 0 0 400\n";
        assert(picco_journal_parse(tomb, strlen(tomb), &e, 1) == 1);
        picco_journal_fold(&acc, &e);
        assert(!(acc.flags & PICCO_LIBIDX_F_FINISHED));
        assert(acc.flags & PICCO_JOURNAL_F_CLEARED);
        const char *fin = "deadbeef 256 100 0 500\n";
        assert(picco_journal_parse(fin, strlen(fin), &e, 1) == 1);
        picco_journal_fold(&acc, &e);
        assert(acc.flags & PICCO_LIBIDX_F_FINISHED);
        assert(!(acc.flags & PICCO_JOURNAL_F_CLEARED));
    }

    /* Dual-key merge (case fold): a legacy exact-case entry and a
     * folded entry both land on the same record; folded clear
     * supersedes legacy finish, folded partial open does not. */
    {
        const char *rel = "Manga/Gantz E/Vol.01";
        uint32_t folded = picco_libidx_path_hash(rel);
        uint32_t exact = picco_libidx_path_hash_legacy(rel);
        assert(folded != exact);
        assert(folded == picco_libidx_path_hash("manga/gantz e/vol.01"));
        uint32_t folded_arr[1] = {folded};
        uint32_t exact_arr[1] = {exact};
        picco_libidx_rec_t rec;
        /* Legacy finish + folded open: finish survives, seq lands. */
        memset(&rec, 0, sizeof(rec));
        rec.path_hash = folded;
        picco_journal_entry_t dual[2] = {
            {exact, PICCO_LIBIDX_F_FINISHED, 100, 5, 1000},
            {folded, 0, 1, 9, 2000},
        };
        assert(picco_journal_merge(&rec, 1, dual, 2, folded_arr,
                                   exact_arr) == 2);
        assert(rec.flags & PICCO_LIBIDX_F_FINISHED);
        assert(rec.open_seq == 9 && rec.progress_pct == 100);
        /* Legacy finish + folded tombstone: newer clear wins. */
        memset(&rec, 0, sizeof(rec));
        rec.path_hash = folded;
        dual[1].flags = PICCO_JOURNAL_F_CLEARED;
        dual[1].progress_pct = 0;
        assert(picco_journal_merge(&rec, 1, dual, 2, folded_arr,
                                   exact_arr) == 2);
        assert(!(rec.flags & PICCO_LIBIDX_F_FINISHED));
        /* Legacy tombstone + folded finish: finish wins. */
        memset(&rec, 0, sizeof(rec));
        rec.path_hash = exact;   /* pre-upgrade index record */
        dual[0].flags = PICCO_JOURNAL_F_CLEARED;
        dual[0].progress_pct = 0;
        dual[1].flags = PICCO_LIBIDX_F_FINISHED;
        dual[1].progress_pct = 100;
        assert(picco_journal_merge(&rec, 1, dual, 2, folded_arr,
                                   exact_arr) == 2);
        assert(rec.flags & PICCO_LIBIDX_F_FINISHED);
        /* Stored hash matching neither pool key never matches. */
        memset(&rec, 0, sizeof(rec));
        rec.path_hash = 0x0badf00du;
        picco_journal_entry_t stray[1] = {
            {0x0badf00du, PICCO_LIBIDX_F_FINISHED, 100, 1, 1},
        };
        assert(picco_journal_merge(&rec, 1, stray, 1, folded_arr,
                                   exact_arr) == 0);
        assert(!(rec.flags & PICCO_LIBIDX_F_FINISHED));
    }

    /* Dual-key collision stays fail-closed: an entry hash that
     * matches two records (one folded, one exact) finishes
     * neither; same for two records sharing the folded key. */
    {
        picco_libidx_rec_t recs[2];
        memset(recs, 0, sizeof(recs));
        uint32_t folded_arr[2] = {0xaaaa0001u, 0xbbbb0002u};
        uint32_t exact_arr[2] = {0xcccc0003u, 0xaaaa0001u};
        picco_journal_entry_t e[1] = {
            {0xaaaa0001u, PICCO_LIBIDX_F_FINISHED, 100, 5, 100},
        };
        assert(picco_journal_merge(recs, 2, e, 1, folded_arr,
                                   exact_arr) == 0);
        assert(!(recs[0].flags & PICCO_LIBIDX_F_FINISHED));
        assert(!(recs[1].flags & PICCO_LIBIDX_F_FINISHED));
        folded_arr[1] = 0xaaaa0001u;
        exact_arr[1] = 0xdddd0004u;
        assert(picco_journal_merge(recs, 2, e, 1, folded_arr,
                                   exact_arr) == 0);
        assert(!(recs[0].flags & PICCO_LIBIDX_F_FINISHED));
        assert(!(recs[1].flags & PICCO_LIBIDX_F_FINISHED));
    }

    /* Finish combine table (journal_finish_state's verdict). */
    assert(picco_journal_finish_combine(
        true, PICCO_LIBIDX_F_FINISHED, false, 0));
    assert(picco_journal_finish_combine(
        true, PICCO_LIBIDX_F_FINISHED, true, 0));   /* folded open */
    assert(!picco_journal_finish_combine(
        true, PICCO_LIBIDX_F_FINISHED, true, PICCO_JOURNAL_F_CLEARED));
    assert(picco_journal_finish_combine(
        true, PICCO_JOURNAL_F_CLEARED, true, PICCO_LIBIDX_F_FINISHED));
    assert(!picco_journal_finish_combine(false, 0, false, 0));
    assert(!picco_journal_finish_combine(
        true, PICCO_JOURNAL_F_CLEARED, false, 0));

    printf("all picco_journal tests passed\n");
    return 0;
}

