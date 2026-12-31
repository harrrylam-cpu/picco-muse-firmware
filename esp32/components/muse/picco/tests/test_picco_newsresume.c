#include "../picco_newsresume.c"  /* out-of-line span/date (2b) */
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    /* Batch identity */
    assert(picco_news_hash(NULL) == 0);
    assert(picco_news_hash("") == 0);
    uint32_t a = picco_news_hash("Headline\n- bullet\n");
    uint32_t b = picco_news_hash("Other\n- bullet\n");
    assert(a != 0 && b != 0 && a != b);
    assert(a == picco_news_hash("Headline\n- bullet\n"));

    /* Resume: same batch returns to the article left off at */
    assert(picco_news_resume_page(a, 12, a, 25) == 12);
    assert(picco_news_resume_page(a, 0, a, 25) == 0);
    /* New batch clears the position */
    assert(picco_news_resume_page(a, 12, b, 25) == 0);
    assert(picco_news_resume_page(0, 12, a, 25) == 0);
    assert(picco_news_resume_page(a, 12, 0, 25) == 0);
    /* Clamp torn/out-of-range saves */
    assert(picco_news_resume_page(a, 99, a, 25) == 24);
    assert(picco_news_resume_page(a, -3, a, 25) == 0);
    assert(picco_news_resume_page(a, 12, a, 0) == 12);

    /* Saved theme only for the archive it was saved with */
    assert(picco_news_saved_theme_ok(true, a, a));
    assert(!picco_news_saved_theme_ok(true, a, b));
    assert(!picco_news_saved_theme_ok(false, a, a));
    assert(!picco_news_saved_theme_ok(true, 0, 0));

    /* Themed-ness sampled across the state load inside open:
     * a persisted themed archive restored by that load counts. */
    assert(picco_news_open_themed(false, true));
    assert(picco_news_open_themed(true, false));
    assert(picco_news_open_themed(true, true));
    assert(!picco_news_open_themed(false, false));

    /* Keep loading toward 200 ready (Harry), then near-end roll */
    assert(picco_news_should_prefetch(0, 25, false, false));
    assert(picco_news_should_prefetch(14, 50, false, false));
    assert(picco_news_should_prefetch(0, 99, false, false));
    assert(picco_news_should_prefetch(0, 10, false, false));
    assert(picco_news_should_prefetch(0, 199, false, false));
    assert(!picco_news_should_prefetch(0, 200, false, false));
    assert(picco_news_should_prefetch(189, 200, false, false));
    assert(picco_news_should_prefetch(0, 100, false, false));
    assert(picco_news_should_prefetch(89, 100, false, false));
    assert(!picco_news_should_prefetch(14, 25, true, false));  /* pending */
    assert(!picco_news_should_prefetch(14, 25, false, true));  /* busy */
    assert(!picco_news_should_prefetch(14, 6, false, false));  /* follow-up */
    assert(picco_news_topup_needed(25, false, false));
    assert(picco_news_topup_needed(100, false, false));
    assert(!picco_news_topup_needed(200, false, false));
    assert(!picco_news_topup_needed(6, false, false));
    /* Preload staleness: unknown epoch stale, unset clock keeps */
    /* Purge-to-zero on open: no batch, fetch/offline path runs. */
    assert(picco_news_batch_ready(true, false));
    assert(!picco_news_batch_ready(false, false));
    assert(!picco_news_batch_ready(true, true));
    /* Sleep flush before any load this boot (battery-preservation
     * quiet wake, safe mode, failed first load): an empty in-RAM
     * archive/history must not delete the stored offline cache.
     * Non-empty RAM that never probed the stored file must not
     * overwrite it either (seed/adopt after a failed load). */
    assert(picco_news_flush_action(true, false) ==
           PICCO_NEWS_FLUSH_SKIP);
    assert(picco_news_flush_action(true, true) ==
           PICCO_NEWS_FLUSH_WRITE);
    assert(picco_news_flush_action(false, true) ==
           PICCO_NEWS_FLUSH_REMOVE);
    assert(picco_news_flush_action(false, false) ==
           PICCO_NEWS_FLUSH_SKIP);
    /* Split loaded flags: a live archive in RAM latches the
     * archive loaded without reading history files, so empty
     * history slots must skip (not remove) until history itself
     * was loaded, and the pos file (which carries hist_count)
     * must not be rewritten either -- hist_count 0 would orphan
     * the stored Back batches. */
    assert(picco_news_hist_flush_action(true, true, false) ==
           PICCO_NEWS_FLUSH_SKIP);
    assert(picco_news_hist_flush_action(false, true, false) ==
           PICCO_NEWS_FLUSH_SKIP);
    assert(picco_news_hist_flush_action(false, false, false) ==
           PICCO_NEWS_FLUSH_SKIP);
    assert(picco_news_hist_flush_action(false, true, true) ==
           PICCO_NEWS_FLUSH_REMOVE);
    assert(picco_news_hist_flush_action(false, false, true) ==
           PICCO_NEWS_FLUSH_REMOVE);
    assert(!picco_news_pos_flush_ok(false));
    assert(picco_news_pos_flush_ok(true));
    /* Briefing seed: the once-only seeded mark may only be
     * persisted after the seeded archive itself is on the card.
     * Marking first (archive save deferred) let a crash/reboot
     * in the window consume the seed with no archive saved, so
     * offline Dash News stayed empty until a newer briefing. */
    assert(picco_news_seed_mark_ok(true, true));
    assert(!picco_news_seed_mark_ok(false, true));
    assert(!picco_news_seed_mark_ok(true, false));
    assert(!picco_news_seed_mark_ok(false, false));
    /* Hist adoption: first pass adopts up to the bound; a
     * re-entry pass (count already > 0) probes only, so the
     * readable slots are never appended a second time past
     * the fixed array. */
    assert(picco_news_hist_adopt_ok(0, 0, 4));
    assert(picco_news_hist_adopt_ok(0, 3, 4));
    assert(!picco_news_hist_adopt_ok(0, 4, 4));
    assert(!picco_news_hist_adopt_ok(3, 3, 4));
    assert(!picco_news_hist_adopt_ok(1, 1, 4));
    assert(!picco_news_hist_adopt_ok(0, -1, 4));
    /* Probe-only pass discarding a readable slot never latches:
     * flush would delete that unadopted Back batch. */
    assert(picco_news_hist_latch_ok(true, false));
    assert(!picco_news_hist_latch_ok(true, true));
    assert(!picco_news_hist_latch_ok(false, false));
    assert(!picco_news_hist_latch_ok(false, true));
    /* Jump only first merge with new articles included. */
    assert(picco_news_prepend_jump(true, 3, true));
    assert(!picco_news_prepend_jump(true, 3, false));
    assert(!picco_news_prepend_jump(true, 0, true));
    assert(!picco_news_prepend_jump(false, 3, true));
    bool jumped = false;
    jumped = picco_news_jump_next(jumped, true, 0);   /* dup first */
    assert(!jumped);
    jumped = picco_news_jump_next(jumped, true, 2);   /* new later */
    assert(jumped);
    assert(picco_news_jump_next(jumped, true, 2));    /* stays latched */
    assert(!picco_news_jump_next(false, false, 2));
    /* Zero-added backoff: dup-only batch blocks automatic
     * re-prompt for 30 min; landed articles clear it. */
    assert(picco_news_zero_added_backoff_until(1000000LL, 0) ==
           1000000LL + 1800000000LL);
    assert(picco_news_zero_added_backoff_until(1000000LL, -1) ==
           1000000LL + 1800000000LL);
    assert(picco_news_zero_added_backoff_until(1000000LL, 3) == 0);
    assert(picco_news_auto_fetch_blocked(1000000LL, 2000000LL));
    assert(!picco_news_auto_fetch_blocked(2000000LL, 2000000LL));
    assert(!picco_news_auto_fetch_blocked(2000000LL, 0));
    /* Automatic prepend gate: due + backoff both required;
     * manual taps never consult it. */
    assert(picco_news_auto_prepend_allowed(2000000LL, 0, true));
    assert(!picco_news_auto_prepend_allowed(1000000LL, 2000000LL, true));
    assert(picco_news_auto_prepend_allowed(2000000LL, 2000000LL, true));
    assert(!picco_news_auto_prepend_allowed(2000000LL, 0, false));
    assert(picco_news_stale(1800000000LL, 0, 3600));
    assert(!picco_news_stale(0, 1800000000LL, 3600));
    assert(!picco_news_stale(1800000000LL, 1800000000LL - 1800, 3600));
    assert(picco_news_stale(1800000000LL, 1800000000LL - 7200, 3600));
    assert(picco_news_stale(1800000000LL, 1800000000LL + 7200, 3600));

    /* Append fits whole or replaces: never a silent drop */
    assert(picco_news_append_fits(8000, 8000, 32768));
    assert(!picco_news_append_fits(26000, 8000, 32768));
    assert(!picco_news_append_fits(32765, 1, 32768));

    /* Finish line (all read): Next stays only when a fetch really
     * started or there is no next article. Offline, the fetch
     * cannot start and Next must still page through the read
     * articles instead of dead-ending on the same one. */
    assert(picco_news_finish_stays(true, true));
    assert(picco_news_finish_stays(true, false));
    assert(picco_news_finish_stays(false, false));
    assert(!picco_news_finish_stays(false, true));

    /* Orphan rescue: finished ok reply, unseen, not the archive */
    assert(picco_news_orphan_rescue(false, true, b, a, a));
    assert(!picco_news_orphan_rescue(true, true, b, a, a));   /* in flight */
    assert(!picco_news_orphan_rescue(false, false, b, a, a)); /* failed */
    assert(!picco_news_orphan_rescue(false, true, a, a, 0));  /* on screen */
    assert(!picco_news_orphan_rescue(false, true, b, a, b));  /* consumed */
    assert(!picco_news_orphan_rescue(false, true, 0, a, 0));  /* no body */

    /* Thumbs preference clamp */
    assert(picco_news_pref_apply(0, 1) == 1);
    assert(picco_news_pref_apply(5, 1) == 5);
    assert(picco_news_pref_apply(-5, -1) == -5);
    assert(picco_news_pref_apply(2, -1) == 1);

    /* Thumb topic: SUGGESTIONS[0] is always "Top story" by format,
     * so the thumb must land on the first real category, never on
     * the marker itself. */
    {
        const char *s1[] = {"Top story", "Canada", "Housing"};
        const char *s2[] = {"top story"};
        const char *s3[] = {"Local", "Transit"};
        const char *s4[] = {"Top story", "TOP STORY", "World"};
        assert(picco_news_thumb_topic_idx(s1, 3) == 1);
        assert(picco_news_thumb_topic_idx(s2, 1) == -1);
        assert(picco_news_thumb_topic_idx(s3, 2) == 0);
        assert(picco_news_thumb_topic_idx(s4, 3) == 2);
        assert(picco_news_thumb_topic_idx(NULL, 0) == -1);
        assert(picco_news_thumb_topic_idx(s1, 0) == -1);
    }

    /* Append-fit overflow cannot wrap into a fit */
    assert(!picco_news_append_fits((size_t)-1, 1, 32768));
    assert(!picco_news_append_fits(0, (size_t)-1, 32768));

    /* UTF-8 cut never splits a sequence (e-acute 2B, CJK 3B) */
    assert(picco_news_utf8_fit("abc", 10) == 3);
    assert(picco_news_utf8_fit("abc", 2) == 2);
    assert(picco_news_utf8_fit("caf\xc3\xa9x", 4) == 3);
    assert(picco_news_utf8_fit("caf\xc3\xa9x", 5) == 5);
    assert(picco_news_utf8_fit("a\xe4\xb8\xadx", 3) == 1);
    assert(picco_news_utf8_fit("a\xe4\xb8\xadx", 4) == 4);
    assert(picco_news_utf8_fit("caf\xc3", 10) == 3);   /* already split */
    assert(picco_news_utf8_fit("a\xe4\xb8", 10) == 1);
    assert(picco_news_utf8_fit(NULL, 4) == 0);
    assert(picco_news_utf8_fit("", 4) == 0);

    /* Seen-tail fit keeps the newest whole headlines: room for
     * two of three lines drops the oldest, never the newest. */
    {
        const char *seen = "Oldest headline here\n"
                           "Middle headline here\n"
                           "Newest headline here\n";
        size_t sl = strlen(seen);
        assert(picco_news_seen_tail_offset(seen, sl) == 0);
        assert(picco_news_seen_tail_offset(seen, sl + 10) == 0);
        size_t off = picco_news_seen_tail_offset(seen, 44);
        assert(strcmp(seen + off,
                      "Middle headline here\n"
                      "Newest headline here\n") == 0);
        /* Room landing mid-line still starts at a whole line. */
        off = picco_news_seen_tail_offset(seen, 50);
        assert(seen[off - 1] == '\n' && sl - off <= 50);
        assert(strstr(seen + off, "Newest headline here") != NULL);
        /* No whole line fits / degenerate inputs. */
        assert(picco_news_seen_tail_offset(seen, 5) == sl);
        assert(picco_news_seen_tail_offset(seen, 0) == sl);
        assert(picco_news_seen_tail_offset(NULL, 10) == 0);
        assert(picco_news_seen_tail_offset("", 10) == 0);
        /* Last line without newline (torn append) is kept whole. */
        const char *torn = "Oldest headline here\nNewest headline";
        off = picco_news_seen_tail_offset(torn, 20);
        assert(strcmp(torn + off, "Newest headline") == 0);
    }

    /* Corrupt pref scores/deltas clamp instead of overflowing */
    assert(picco_news_pref_apply(2147483647, 1) == 5);
    assert(picco_news_pref_apply(-2147483647, -1) == -5);

    /* Whitespace-only body is no batch (zero-article crash) */
    assert(!picco_news_has_text(NULL));
    assert(!picco_news_has_text(""));
    assert(!picco_news_has_text(" \t\r\n  \n"));
    /* Unicode-blank-only bodies are no batch either (zero
     * articles, but every byte > ' '): NBSP, BOM, ZWSP,
     * ideographic/em spaces. Real text after them still counts. */
    assert(!picco_news_has_text("\u00a0\n\u00a0\n"));
    assert(!picco_news_has_text("\ufeff\u200b\n"));
    assert(!picco_news_has_text("\u3000\u2003\u2009\n"));
    assert(picco_news_has_text("\u00a0Headline\n- bullet"));
    assert(picco_news_has_text(" \nHeadline\n- bullet"));
    /* Ogham space, bidi marks and C1 controls are blank too */
    assert(!picco_news_has_text("\u1680\u200e\xc2\x85\n"));
    /* The generator varies its blanks beyond NBSP: an en-space
     * separator line and "-\u2002" bullets used to merge/drop
     * whole articles (count 0), and Date:/SUGGESTIONS lines
     * spaced with Unicode blanks went unrecognized. */
    assert(picco_news_blank_line("\u2002", 3));
    assert(picco_news_blank_line("\u3000\u200b", 6));
    /* Seen-headline recording must treat every separator shape the
     * archive/pager accept as "headline may follow": empty, CR,
     * whitespace/NBSP-only and "---" divider lines. It used to
     * accept only empty/bare-CR, so headlines after the first in
     * a divider- or NBSP-separated batch were never recorded
     * seen and could be served to Harry again. */
    assert(picco_news_seen_separator("", 0));
    assert(picco_news_seen_separator("\r", 1));
    assert(picco_news_seen_separator("  \t", 3));
    assert(picco_news_seen_separator("\xc2\xa0", 2));
    assert(picco_news_seen_separator("---", 3));
    assert(picco_news_seen_separator("- - -", 5));
    assert(picco_news_seen_separator("***\r", 4));
    assert(!picco_news_seen_separator("- a bullet point", 16));
    assert(!picco_news_seen_separator("--", 2));
    assert(!picco_news_seen_separator("Headline here", 13));
    assert(picco_news_bullet_line("-\u2002" "bullet text", 14));
    assert(picco_news_bullet_line("-\u3000" "bullet text", 14));
    assert(picco_news_article_count(
               "Headline one here\n-\u2002" "bullet one\n"
               "\u2002\n"
               "Headline two here\n-\u2002" "bullet two\n") == 2);
    assert(picco_news_marker_len("SUGGESTIONS\u2002: Canada",
                                 "SUGGESTIONS") == 15);
    {
        char dv[32];
        const char *en = "Date:\u2002" "Sat\u2002" "Dec 26";
        assert(picco_news_date_value(en, strlen(en), dv, sizeof(dv)));
        assert(strcmp(dv, "Sat Dec 26") == 0);
        const char *trail = "Date: Sat Dec 26\u2002";
        assert(picco_news_date_value(trail, strlen(trail),
                                     dv, sizeof(dv)));
        assert(strcmp(dv, "Sat Dec 26") == 0);
    }

    /* Seen-headline extraction */
    char head[96];
    assert(picco_news_seen_headline("Orcas return to Richmond",
                                    25, head, sizeof(head)));
    assert(strcmp(head, "Orcas return to Richmond") == 0);
    assert(picco_news_seen_headline("**Orcas return**\r", 17,
                                    head, sizeof(head)));
    assert(strcmp(head, "Orcas return") == 0);
    assert(picco_news_seen_headline("## Canada wins gold", 19,
                                    head, sizeof(head)));
    assert(strcmp(head, "Canada wins gold") == 0);
    /* Bold headline, colon either side of the closing **: both
     * clean to the plain form, or dedupe/read-lane identity
     * splits one article in two. */
    assert(picco_news_seen_headline("**Foo bar baz:**", 16,
                                    head, sizeof(head)));
    assert(strcmp(head, "Foo bar baz:") == 0);
    assert(picco_news_seen_headline("**Foo bar baz**:", 16,
                                    head, sizeof(head)));
    assert(strcmp(head, "Foo bar baz:") == 0);
    assert(!picco_news_seen_headline("**OPTIONS**:", 12,
                                     head, sizeof(head)));
    assert(!picco_news_seen_headline("- a bullet point here", 21,
                                     head, sizeof(head)));
    assert(!picco_news_seen_headline("OPTIONS:", 8, head, sizeof(head)));
    /* Blanks before the marker colon are still the marker, not a
     * seen headline; NBSP around a headline cleans off. */
    assert(!picco_news_seen_headline("OPTIONS :", 9, head, sizeof(head)));
    assert(!picco_news_seen_headline("SUGGESTIONS\xc2\xa0:", 14,
                                     head, sizeof(head)));
    assert(picco_news_seen_headline("\xc2\xa0" "Orcas return\xc2\xa0", 16,
                                    head, sizeof(head)));
    assert(strcmp(head, "Orcas return") == 0);
    /* Unicode blanks inside a headline clean to plain spaces
     * (identity matches the plain spelling), invisibles drop */
    assert(picco_news_seen_headline("Orcas\u2002return\u200b home",
                                    22, head, sizeof(head)));
    assert(strcmp(head, "Orcas return home") == 0);
    assert(!picco_news_seen_headline("Options: 1. New items", 21,
                                     head, sizeof(head)));
    assert(!picco_news_seen_headline("SUGGESTIONS: Canada | BC", 24,
                                     head, sizeof(head)));
    assert(!picco_news_seen_headline("**SUGGESTIONS:** Canada", 23,
                                     head, sizeof(head)));
    assert(!picco_news_seen_headline("Short", 5, head, sizeof(head)));
    assert(!picco_news_seen_headline(NULL, 0, head, sizeof(head)));
    /* "Options trading" is a headline, not the marker */
    assert(picco_news_seen_headline("Options trading surges today",
                                    28, head, sizeof(head)));
    /* Long headline truncates whole-UTF-8 instead of skipping */
    char longs[160];
    memset(longs, 'a', sizeof(longs));
    memcpy(longs + 90, "\xc3\xa9", 2);   /* e-acute straddles cap 92 */
    assert(picco_news_seen_headline(longs, 140, head, 92));
    assert(strlen(head) == 90);
    /* Tab inside cannot split the seen file record */
    assert(picco_news_seen_headline("Canada\twins gold medal", 22,
                                    head, sizeof(head)));
    assert(strchr(head, '\t') == NULL);

    /* Seen dedupe vs the file: whole lines only, case/CRLF tolerant */
    const char *seen = "Orcas return to Richmond\r\n"
                       "Canada wins gold\n"
                       "Partial torn headl";
    assert(picco_news_seen_contains(seen, "Orcas return to Richmond"));
    assert(picco_news_seen_contains(seen, "canada WINS gold"));
    assert(!picco_news_seen_contains(seen, "Canada wins"));
    assert(!picco_news_seen_contains(seen, "wins gold"));
    assert(!picco_news_seen_contains(seen, "New headline here"));
    assert(picco_news_seen_contains(seen, "Partial torn headl"));
    assert(!picco_news_seen_contains(NULL, "x headline"));
    assert(!picco_news_seen_contains(seen, ""));
    assert(!picco_news_seen_contains("", "x headline"));

    /* Latest-first merge: prepend dedupes, cap drops oldest */
    {
        const char *fresh =
            "Intro line with no bullets\n\n"
            "Newest story headline\n- a\n- b\n"
            "SUGGESTIONS: Canada | BC\n"
            "Second newest headline\n- a\n\n"
            "OPTIONS:\n1. New items\n";
        const char *cached =
            "Second newest headline\n- dup copy\n\n"
            "Older cached headline\n- a\n\n"
            "Oldest cached headline\n- a\n";
        char out[4096];
        int fi = -1;
        assert(picco_news_article_count(fresh) == 2);
        assert(picco_news_article_count(cached) == 3);
        assert(picco_news_article_count(NULL) == 0);
        assert(picco_news_article_count("no bullets here\n") == 0);
        /* "Options/Suggestions ..." headlines are not markers. */
        assert(picco_news_article_count(
            "Options trading surges today\n- a\n"
            "SUGGESTIONS: Canada\n\n"
            "Suggestions for winter driving\n- b\n\n"
            "Third story here\n- c\n"
            "OPTIONS:\n1. New items\n") == 3);
        /* Marker blanks: trailing space / space-or-NBSP before
         * the colon must not turn the OPTIONS tail into a fake
         * article or glue the next article past SUGGESTIONS. */
        assert(picco_news_article_count(
            "Ferry sailings cancelled today\n- a\n\n"
            "OPTIONS \n- More local\n") == 1);
        assert(picco_news_article_count(
            "Ferry sailings cancelled today\n- a\n\n"
            "OPTIONS\xc2\xa0:\n- More local\n") == 1);
        assert(picco_news_article_count(
            "First story headline here\n- a\n"
            "SUGGESTIONS\xc2\xa0: Canada\n"
            "Second story headline\n- b\n") == 2);
        /* The UI marker scan must agree with the span counter:
         * it had its own copy that rejected blank-before-colon,
         * so "OPTIONS :" rendered as article text and a
         * "SUGGESTIONS :" line neither split the article nor
         * supplied its tiles. Consumed length runs through the
         * colon so suggestion tokens start clean. */
        assert(picco_news_marker_len("OPTIONS :\n1. New", "OPTIONS") == 9);
        assert(picco_news_marker_len("OPTIONS \n1. New", "OPTIONS") == 8);
        assert(picco_news_marker_len("SUGGESTIONS\xc2\xa0: Canada",
                                     "SUGGESTIONS") == 14);
        assert(picco_news_marker_len("**SUGGESTIONS** : Canada",
                                     "SUGGESTIONS") == 17);
        assert(picco_news_marker_len("\xc2\xa0OPTIONS:", "OPTIONS") == 10);
        assert(picco_news_marker_len("Options trading surges",
                                     "OPTIONS") == 0);
        assert(picco_news_marker_len("Suggestions for winter",
                                     "SUGGESTIONS") == 0);
        /* A headline starting "Options: ..." is not the OPTIONS
         * block (the prompt asks for a line that is exactly
         * "OPTIONS:"): it truncated the body there and the span
         * counter dropped every later article in the batch. */
        assert(picco_news_marker_len(
                   "Options: three paths for the BC budget:",
                   "OPTIONS") == 0);
        assert(picco_news_marker_len("**Options** for savers",
                                     "OPTIONS") == 0);
        assert(picco_news_seen_headline(
                   "Options: three paths for the BC budget:", 40,
                   head, sizeof(head)));
        assert(picco_news_article_count(
                   "First headline here:\n- a\n- b\n- c\n\n"
                   "Options: three paths for the BC budget:\n"
                   "- a\n- b\n- c\n\n"
                   "Third headline here:\n- a\n- b\n- c\n\n"
                   "OPTIONS:\n1. New items\n") == 3);
        int n = picco_news_merge(out, sizeof(out), fresh, cached, 100, &fi);
        assert(n == 4 && fi == 2);
        assert(strstr(out, "Newest story headline") == out);
        assert(strstr(out, "dup copy") == NULL);
        assert(strstr(out, "Oldest cached headline") != NULL);
        /* Cap 3: oldest tail drops, newest stay */
        n = picco_news_merge(out, sizeof(out), fresh, cached, 3, &fi);
        assert(n == 3 && fi == 2);
        assert(strstr(out, "Oldest cached headline") == NULL);
        /* Append top-up: cached first, new behind, deduped */
        n = picco_news_merge(out, sizeof(out), cached, fresh, 100, &fi);
        assert(n == 4 && fi == 3);
        assert(strstr(out, "Second newest headline") == out);
        /* Zero-added append (2026-12-29): a dup-only top-up batch
         * lands nothing new -- n - fi == 0 is how the UI knows not
         * to refresh the fresh epoch or chain another fetch. Same
         * when the archive is byte-full before the count cap. */
        n = picco_news_merge(out, sizeof(out), cached, cached, 100, &fi);
        assert(n == 3 && fi == 3 && n - fi == 0);
        {
            char full[64];
            n = picco_news_merge(full, sizeof(full), cached, fresh,
                                 100, &fi);
            assert(n == fi && n - fi == 0);
        }
        /* Byte cap: whole articles only, never a torn tail */
        char small[80];
        n = picco_news_merge(small, sizeof(small), fresh, cached, 100, &fi);
        assert(n >= 1 && strlen(small) < sizeof(small));
        assert(strstr(small, "Newest story headline") == small);
        /* Roll-append at cap: front drops, new lands behind */
        int dropped = -1, added = -1;
        n = picco_news_merge_roll_append(out, sizeof(out), cached, fresh,
                                         3, &dropped, &added);
        /* Second repeats a front article: refreshed to the end. */
        assert(n == 3 && added == 2 && dropped == 2);
        assert(strstr(out, "Oldest cached headline") == out);
        assert(strstr(out, "Newest story headline") != NULL);
        /* Scratch variant (device PSRAM path): identical result,
         * NULL scratch fails closed with zeroed counters. */
        {
            static picco_news_roll_scratch_t scratch;
            static char out2[sizeof(out)];
            int d2 = -1, a2 = -1;
            int n2 = picco_news_merge_roll_append_scratch(
                out2, sizeof(out2), cached, fresh, 3, &d2, &a2,
                &scratch);
            assert(n2 == n && d2 == dropped && a2 == added);
            assert(strcmp(out2, out) == 0);
            d2 = a2 = -1;
            assert(picco_news_merge_roll_append_scratch(
                       out2, sizeof(out2), cached, fresh, 3, &d2, &a2,
                       NULL) == 0);
            assert(d2 == 0 && a2 == 0);
        }
        /* Repeat of a front article at cap refreshes, not vanishes. */
        n = picco_news_merge_roll_append(out, sizeof(out),
            "Alpha story headline\n- old\n\n"
            "Bravo story headline\n- b\n\n"
            "Charlie story headline\n- c\n",
            "Alpha story headline\n- refreshed\n\n"
            "Delta story headline\n- d\n",
            3, &dropped, &added);
        assert(n == 3 && added == 2);
        assert(strstr(out, "refreshed") != NULL);
        assert(strstr(out, "Delta story") != NULL);
        /* Short headline (<8 chars) bold vs plain: same identity,
         * so a repeat batch dedupes instead of doubling. */
        n = picco_news_merge(out, sizeof(out),
                             "**AI boom**\n- fresh copy\n\n"
                             "Other story headline\n- a\n",
                             "AI boom\n- stale copy\n", 100, &fi);
        assert(n == 2);
        assert(strstr(out, "stale copy") == NULL);
        /* Background prepend while reading: streaming merges the
         * growing prefix one article at a time, then the settled
         * merge runs the whole batch again. Shifting the page by
         * first_included each time counted already-merged prefix
         * articles again, so Harry's article drifted down the
         * archive on every streamed article. Anchor by headline
         * hash instead: the page must stay on the same article. */
        {
            static char arch[4096];
            const char *prefix1 = "New One story here\n- x\n";
            const char *prefix2 = "New One story here\n- x\n\n"
                                  "New Two story here\n- y\n";
            strcpy(arch,
                   "Old Alpha story here\n- a\n\n"
                   "Old Bravo story here\n- b\n\n"
                   "Old Charlie story\n- c\n");
            uint32_t cur = 0;
            assert(picco_news_head_hash_at(arch, 1, &cur));
            n = picco_news_merge(out, sizeof(out), prefix1, arch,
                                 200, &fi);
            assert(n == 4 && fi == 1);
            assert(picco_news_index_of_head_hash(out, cur) == 2);
            strcpy(arch, out);
            n = picco_news_merge(out, sizeof(out), prefix2, arch,
                                 200, &fi);
            assert(n == 5 && fi == 2);
            assert(picco_news_index_of_head_hash(out, cur) == 3);
            strcpy(arch, out);
            /* Settled merge of the same batch: nothing new lands,
             * the anchor must not move at all. */
            n = picco_news_merge(out, sizeof(out), prefix2, arch,
                                 200, &fi);
            assert(n == 5 && fi == 2);
            assert(picco_news_index_of_head_hash(out, cur) == 3);
            assert(!picco_news_head_hash_at(arch, 99, &cur));
            assert(picco_news_index_of_head_hash(arch, 0xdeadbeefu) == -1);
        }
        /* 100 cap with generated batches: 60 + 60 -> 100, latest first */
        static char big1[32768], big2[32768], merged[65536];
        size_t u1 = 0, u2 = 0;
        for (int i = 0; i < 60; i++) {
            u1 += (size_t)snprintf(big1 + u1, sizeof(big1) - u1,
                                   "Fresh headline number %d\n- a\n- b\n\n", i);
            u2 += (size_t)snprintf(big2 + u2, sizeof(big2) - u2,
                                   "Cached headline number %d\n- a\n- b\n\n", i);
        }
        n = picco_news_merge(merged, sizeof(merged), big1, big2, 100, &fi);
        assert(n == 100 && fi == 60);
        assert(picco_news_article_count(merged) == 100);
        assert(strstr(merged, "Fresh headline number 0") == merged);
        assert(strstr(merged, "Cached headline number 39") != NULL);
        assert(strstr(merged, "Cached headline number 40") == NULL);
        /* Regression (loop 2026-12-21): merge clamp was 160 while
         * PICCO_NEWS_MAX_ARTICLES is 200, so top-up was permanently
         * due and roll-append unreachable. 120 + 120 -> 200. */
        {
            static char b1[32768], b2[32768], mg[65536], rolled[65536];
            size_t v1 = 0, v2 = 0;
            for (int i = 0; i < 120; i++) {
                v1 += (size_t)snprintf(b1 + v1, sizeof(b1) - v1,
                                       "Topup fresh headline %d\n- a\n\n", i);
                v2 += (size_t)snprintf(b2 + v2, sizeof(b2) - v2,
                                       "Topup cached headline %d\n- a\n\n", i);
            }
            n = picco_news_merge(mg, sizeof(mg), b1, b2,
                                 PICCO_NEWS_MAX_ARTICLES, &fi);
            assert(n == 200 && fi == 120);
            assert(picco_news_article_count(mg) == 200);
            /* Roll-append at the real cap: 200 old + 10 new drops
             * the 10 oldest front articles, lands at 200. */
            static char nb[8192];
            size_t vn = 0;
            for (int i = 0; i < 10; i++)
                vn += (size_t)snprintf(nb + vn, sizeof(nb) - vn,
                                       "Roll new headline %d\n- a\n\n", i);
            n = picco_news_merge_roll_append(rolled, sizeof(rolled),
                                             mg, nb,
                                             PICCO_NEWS_MAX_ARTICLES,
                                             &dropped, &added);
            assert(n == 200 && added == 10 && dropped == 10);
            assert(strstr(rolled, "Topup fresh headline 0\n") == NULL);
            assert(strstr(rolled, "Topup fresh headline 10\n") == rolled);
            assert(strstr(rolled, "Roll new headline 9") != NULL);
        }
        /* Roll-append over a >160-article raw archive: keep the
         * last 99 + 1 new, dropped counts every front article */
        static char huge[65536];
        size_t uh = 0;
        for (int i = 0; i < 200; i++)
            uh += (size_t)snprintf(huge + uh, sizeof(huge) - uh,
                                   "Archive headline number %d\n- a\n\n", i);
        n = picco_news_merge_roll_append(merged, sizeof(merged), huge,
                                         "Brand new headline here\n- a\n",
                                         100, &dropped, &added);
        assert(n == 100 && added == 1 && dropped == 101);
        assert(strstr(merged, "Archive headline number 101") == merged);
        assert(strstr(merged, "Archive headline number 100\n") == NULL);
        assert(strstr(merged, "Brand new headline here") != NULL);
        assert(picco_news_article_count(merged) == 100);
        /* Roll-append over an archive already carrying repeats
         * (raw-adopted / SD-loaded): the kept old window must
         * dedupe old-vs-old too, not preserve the repeat through
         * every top-up (Harry: no repeats). First copy stays. */
        n = picco_news_merge_roll_append(out, sizeof(out),
            "Alpha story headline\n- first copy\n\n"
            "Bravo story headline\n- b\n\n"
            "Alpha story headline\n- repeat copy\n\n"
            "Charlie story headline\n- c\n",
            "Delta story headline\n- d\n",
            100, &dropped, &added);
        assert(n == 4 && added == 1 && dropped == 1);
        assert(strstr(out, "first copy") != NULL);
        assert(strstr(out, "repeat copy") == NULL);
        assert(picco_news_article_count(out) == 4);
        /* Same at the cap: repeat inside the kept window drops,
         * freeing its slot instead of pushing a real article off
         * the front. */
        n = picco_news_merge_roll_append(out, sizeof(out),
            "Alpha story headline\n- first copy\n\n"
            "Bravo story headline\n- b\n\n"
            "Alpha story headline\n- repeat copy\n",
            "Delta story headline\n- d\n",
            3, &dropped, &added);
        assert(n == 3 && added == 1 && dropped == 1);
        assert(strstr(out, "Alpha story headline") == out);
        assert(strstr(out, "repeat copy") == NULL);
        assert(strstr(out, "Delta story headline") != NULL);
    }

    /* Two-lane read state: hashes, unread count, first unread,
     * drop (delete-all-read / trim) preserving order. */
    {
        const char *arch =
            "Alpha headline here\n- a\n- b\n\n"
            "Beta headline here\n- a\n- b\n\n"
            "Gamma headline here\n- a\n- b\n";
        uint32_t hashes[8];
        int nh = picco_news_article_hashes(arch, hashes, 8);
        assert(nh == 3 && hashes[0] != hashes[1]);
        uint32_t read1[1] = {hashes[0]};
        assert(picco_news_unread_count(arch, read1, 1) == 2);
        assert(picco_news_first_unread(arch, read1, 1) == 1);
        assert(picco_news_first_unread(arch, hashes, 3) == -1);
        assert(picco_news_unread_count(arch, hashes, 3) == 0);
        assert(picco_news_unread_count(NULL, read1, 1) == 0);
        char out[1024];
        int kept = picco_news_drop_articles(out, sizeof(out), arch,
                                            read1, 1);
        assert(kept == 2);
        assert(strstr(out, "Alpha") == NULL);
        assert(strstr(out, "Beta headline") == out);
        assert(strstr(out, "Gamma headline") != NULL);
        kept = picco_news_drop_articles(out, sizeof(out), arch,
                                        hashes, 3);
        assert(kept == 0 && out[0] == '\0');
        /* Harry 2026-12-27: "Remove those i already read / Im not
         * reading something twice" -- purge read articles from the
         * archive on merge/open, unread keep their order, and a
         * read headline repeated by a later batch is purged from
         * the merged archive too (read hashes are retained). */
        uint32_t read02[2] = {hashes[0], hashes[2]};
        kept = picco_news_purge_read(out, sizeof(out), arch,
                                     read02, 2);
        assert(kept == 1);
        assert(strstr(out, "Alpha") == NULL);
        assert(strstr(out, "Beta headline") == out);
        assert(strstr(out, "Gamma") == NULL);
        char merged[1024];
        int mn = picco_news_merge(merged, sizeof(merged),
            "Alpha headline here\n- repeat\n- b\n\n"
            "Delta headline here\n- a\n- b\n", arch, 100, NULL);
        assert(mn == 4);
        kept = picco_news_purge_read(out, sizeof(out), merged,
                                     read02, 2);
        assert(kept == 2);
        assert(strstr(out, "Alpha") == NULL);
        assert(strstr(out, "Delta headline") == out);
        assert(strstr(out, "Beta headline") != NULL);
        assert(picco_news_purge_read(out, sizeof(out), arch,
                                     NULL, 0) == 3);
        assert(picco_news_purge_read(out, sizeof(out), arch,
                                     hashes, 3) == 0);
        assert(out[0] == '\0');
        /* Net kept-new (2026-12-29): filtering read repeats from
         * the incoming batch BEFORE merge means an all-read
         * batch counts zero landed (backoff arms, no fresh
         * stamp) and cannot evict unread tail articles at the
         * cap; a mixed batch counts only its unread articles. */
        char batch[1024], filtered[1024];
        snprintf(batch, sizeof(batch), "%s", arch);
        kept = picco_news_batch_without_read(filtered,
                                             sizeof(filtered),
                                             batch, hashes, 3);
        assert(kept == 0 && filtered[0] == '\0');
        int first_inc = -1;
        mn = picco_news_merge(merged, sizeof(merged), filtered,
                              arch, 3, &first_inc);
        assert(mn == 3 && first_inc == 0);
        assert(picco_news_zero_added_backoff_until(1000, first_inc)
               > 1000);
        assert(strstr(merged, "Gamma headline") != NULL);
        kept = picco_news_batch_without_read(filtered,
                                             sizeof(filtered),
                                             batch, read02, 2);
        assert(kept == 1);
        assert(strstr(filtered, "Beta headline") == filtered);
        /* Filter buffer sizing (2026-12-30): a bullet-first
         * unstamped batch separated by blank lines grows by
         * 4 B/article when rewritten with divider joiners, so
         * a strlen+1 filter buffer silently dropped the last
         * article (10 kept 9). The sized cap keeps all 10. */
        {
            char bf[4096] = "";
            for (int i = 0; i < 10; i++) {
                char one[128];
                snprintf(one, sizeof(one),
                         "- Story %d headline\n- bullet two\n"
                         "- bullet three%s",
                         i, i < 9 ? "\n\n" : "\n");
                strcat(bf, one);
            }
            assert(picco_news_article_count(bf) == 10);
            uint32_t no_match[1] = {0xdeadbeefu};
            char tight[4096];
            kept = picco_news_batch_without_read(
                tight, strlen(bf) + 1, bf, no_match, 1);
            assert(kept == 9);   /* the bug, pinned */
            assert(strstr(tight, "Story 9") == NULL);
            size_t cap = picco_news_batch_filtered_cap(bf);
            assert(cap == strlen(bf) + 1 + 4 * 10);
            char roomy[4096];
            assert(cap <= sizeof(roomy));
            kept = picco_news_batch_without_read(
                roomy, cap, bf, no_match, 1);
            assert(kept == 10);
            assert(strstr(roomy, "Story 9") != NULL);
            assert(picco_news_article_count(roomy) == 10);
            assert(picco_news_batch_filtered_cap(NULL) == 1);
            assert(picco_news_batch_filtered_cap("") == 1);
        }
        /* Dup-of-unread sibling: a batch repeating unread
         * archive articles counts zero genuinely-new (no jump,
         * epoch stamp, toast, or backoff clear), while a batch
         * with a new headline counts it once. Settle re-merge
         * after a streaming prefix landed must not re-arm. */
        uint32_t pre[3], fin[4], in_dup[2], in_mix[3];
        int npre = picco_news_article_hashes(arch, pre, 3);
        assert(npre == 3);
        mn = picco_news_merge(merged, sizeof(merged),
            "Alpha headline here\n- repeat\n- b\n\n"
            "Beta headline here\n- repeat\n- b\n",
            arch, 100, &first_inc);
        assert(first_inc == 2);   /* merge counts repeats... */
        int nfin = picco_news_article_hashes(merged, fin, 4);
        int nin = picco_news_article_hashes(
            "Alpha headline here\n- repeat\n- b\n\n"
            "Beta headline here\n- repeat\n- b\n", in_dup, 2);
        assert(picco_news_genuinely_new(in_dup, nin, fin, nfin,
                                        pre, npre) == 0);
        mn = picco_news_merge(merged, sizeof(merged),
            "Delta headline here\n- a\n- b\n\n"
            "Delta headline here\n- a\n- b\n\n"
            "Alpha headline here\n- repeat\n- b\n",
            arch, 100, &first_inc);
        nfin = picco_news_article_hashes(merged, fin, 4);
        nin = picco_news_article_hashes(
            "Delta headline here\n- a\n- b\n\n"
            "Delta headline here\n- a\n- b\n\n"
            "Alpha headline here\n- repeat\n- b\n", in_mix, 3);
        assert(picco_news_genuinely_new(in_mix, nin, fin, nfin,
                                        pre, npre) == 1);
        assert(picco_news_should_arm_zero_backoff(0, 0));
        assert(!picco_news_should_arm_zero_backoff(0, 5));
        assert(!picco_news_should_arm_zero_backoff(1, 0));
        assert(PICCO_NEWS_READ_KEEP == 25);
        char head[64];
        assert(picco_news_headline_at(arch, 1, head, sizeof(head)));
        assert(strcmp(head, "Beta headline here") == 0);
        assert(!picco_news_headline_at(arch, 3, head, sizeof(head)));
    }

    /* Topic chips: SUGGESTIONS categories win, then keywords,
     * World is the rest; 2-minute next-unread honours filter. */
    {
        const char *arch =
            "Richmond council approves housing\n- a\n- b\n"
            "SUGGESTIONS: Richmond | Housing | BC | Council | x\n\n"
            "Kagurabachi anime premieres April\n- a\n- b\n"
            "SUGGESTIONS: Manga | Anime | Jump Festa | 2027 | x\n\n"
            "Peru landslide kills twenty one\n- a\n- b\n"
            "SUGGESTIONS: World | Peru | Floods | Climate | Canada\n\n"
            "Vancouver police hunt suspect\n- a\n- b\n\n"
            "New chapter drops Friday night\n- a\n- b\n"
            "SUGGESTIONS: Tech | Stocks | Markets | AI | Manga\n\n"
            "Stocks rally third straight day\n- a\n- b\n";
        assert(picco_news_topic_at(arch, 0) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch, 1) == PICCO_NEWS_TOPIC_MANGA);
        /* Related topic "Canada" (5th) must not steal World. */
        assert(picco_news_topic_at(arch, 2) == PICCO_NEWS_TOPIC_WORLD);
        /* No SUGGESTIONS: keyword fallback. */
        assert(picco_news_topic_at(arch, 3) == PICCO_NEWS_TOPIC_CANADA);
        /* Related "Manga" (5th) ignored; no keyword: World. */
        assert(picco_news_topic_at(arch, 4) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch, 5) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch, 99) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(NULL, 0) == PICCO_NEWS_TOPIC_WORLD);
        /* Comma-separated SUGGESTIONS (dash drops the pipes):
         * same first-4 rule, or the whole line is one token and
         * a related 5th topic steals the lane; the UI tile split
         * shares the separator choice. A pipe anywhere wins, so
         * a topic may still contain a comma. */
        const char *comma =
            "Peru landslide kills twenty one\n- a\n- b\n"
            "SUGGESTIONS: World, Peru, Floods, Climate, Canada\n\n"
            "Richmond council approves housing\n- a\n- b\n"
            "SUGGESTIONS: Top story, Richmond, Housing, BC, x\n";
        assert(picco_news_topic_at(comma, 0) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(comma, 1) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_sugg_separator("World, Peru", 11) == ',');
        assert(picco_news_sugg_separator("World | Peru, BC", 16) == '|');
        assert(picco_news_sugg_separator("World", 5) == '|');
        assert(picco_news_sugg_separator(NULL, 0) == '|');
        /* Semicolon-separated SUGGESTIONS: same glue bug as
         * commas (one tile, 5th topic steals the lane). A
         * semicolon outranks a comma inside a topic; a pipe
         * still wins over both. */
        const char *semi =
            "Peru landslide kills twenty one\n- a\n- b\n"
            "SUGGESTIONS: World; Peru; Floods; Climate; Canada\n\n"
            "Richmond council approves housing\n- a\n- b\n"
            "SUGGESTIONS: Top story; Richmond, explained; BC; x\n";
        assert(picco_news_topic_at(semi, 0) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(semi, 1) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_sugg_separator("World; Peru, explained", 22)
               == ';');
        assert(picco_news_sugg_separator("World | Peru; BC", 16) == '|');
        /* Empty/blank tokens (leading or doubled pipes) are not
         * topics: the UI tile split skips them, so they must not
         * eat the topic scan's first-4 slots either. */
        const char *gaps =
            "Peru landslide kills twenty one\n- a\n- b\n"
            "SUGGESTIONS: | World | Peru |  | Floods | Canada | Manga\n";
        assert(picco_news_topic_at(gaps, 0) == PICCO_NEWS_TOPIC_CANADA);
        uint32_t hashes[8];
        int nh = picco_news_article_hashes(arch, hashes, 8);
        assert(nh == 6);
        uint32_t read2[2] = {hashes[0], hashes[3]};
        assert(picco_news_next_unread_topic(arch, read2, 2, -1,
                   PICCO_NEWS_TOPIC_ALL) == 1);
        assert(picco_news_next_unread_topic(arch, read2, 2, -1,
                   PICCO_NEWS_TOPIC_CANADA) == -1);
        assert(picco_news_next_unread_topic(arch, NULL, 0, -1,
                   PICCO_NEWS_TOPIC_CANADA) == 0);
        assert(picco_news_next_unread_topic(arch, NULL, 0, 0,
                   PICCO_NEWS_TOPIC_CANADA) == 3);
        assert(picco_news_next_unread_topic(arch, NULL, 0, 1,
                   PICCO_NEWS_TOPIC_MANGA) == -1);
        assert(picco_news_next_unread_topic(NULL, NULL, 0, -1,
                   PICCO_NEWS_TOPIC_ALL) == -1);
        /* Short keyword "bc" needs a right boundary too: BCE is
         * not British Columbia, but BC / B.C / B.C. ferry are. */
        const char *arch2 =
            "Ancient tomb dated 400 BCE found\n- a\n- b\n\n"
            "BC ferry sailings cancelled today\n- a\n- b\n\n"
            "B.C ferry sailings cancelled today\n- a\n- b\n\n"
            "B.C. ferry sailings cancelled today\n- a\n- b\n";
        assert(picco_news_topic_at(arch2, 0) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch2, 1) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch2, 2) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch2, 3) == PICCO_NEWS_TOPIC_CANADA);
        /* Accented spellings lane Canada too, not World. */
        const char *arch3 =
            "Montr\xc3\xa9" "al metro line shut today\n- a\n- b\n\n"
            "Qu\xc3\xa9" "bec passes new language law\n- a\n- b\n\n"
            "MONTR\xc3\x89" "AL CANADIENS WIN IN OT\n- a\n- b\n";
        assert(picco_news_topic_at(arch3, 0) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch3, 1) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch3, 2) == PICCO_NEWS_TOPIC_CANADA);
        /* Phrase false positives hid World articles from the
         * World chip: era BC, the berserk verb, lowercase
         * "one piece of...", Victoria Beckham. The real senses
         * (BC ferry / year+BC noun, Berserk chapter, One Piece,
         * Victoria council) still lane Canada/Manga. */
        const char *arch4 =
            "Ancient tomb dated 400 BC found in Egypt\n- a\n- b\n\n"
            "Man goes berserk at airport terminal\n- a\n- b\n\n"
            "One piece of evidence changed the trial\n- a\n- b\n\n"
            "Victoria Beckham launches new fashion line\n- a\n- b\n\n"
            "Queen Victoria letters auctioned in London\n- a\n- b\n\n"
            "BC ferry sailings cancelled today\n- a\n- b\n\n"
            "2026 BC budget tabled in legislature\n- a\n- b\n\n"
            "Berserk chapter returns after long hiatus\n- a\n- b\n\n"
            "One Piece finale breaks streaming records\n- a\n- b\n\n"
            "Victoria council approves new housing plan\n- a\n- b\n";
        assert(picco_news_topic_at(arch4, 0) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch4, 1) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch4, 2) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch4, 3) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch4, 4) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch4, 5) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch4, 6) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch4, 7) == PICCO_NEWS_TOPIC_MANGA);
        assert(picco_news_topic_at(arch4, 8) == PICCO_NEWS_TOPIC_MANGA);
        assert(picco_news_topic_at(arch4, 9) == PICCO_NEWS_TOPIC_CANADA);

        /* Same-name foreign places must not lane Canada when
         * SUGGESTIONS has no World token; the local places do. */
        const char *arch5 =
            "Richmond, Virginia mayor unveils transit plan\n- a\n"
            "SUGGESTIONS: Top story | Local\n\n"
            "Surrey, England village floods after storm\n- a\n"
            "SUGGESTIONS: Top story | Local\n\n"
            "Victoria, Australia bushfire warnings issued\n- a\n"
            "SUGGESTIONS: Top story | Local\n\n"
            "CIA headquarters in Langley expands campus\n- a\n"
            "SUGGESTIONS: Top story | Local\n\n"
            "Richmond council approves new library branch\n- a\n"
            "SUGGESTIONS: Top story | Local\n\n"
            "Surrey in England and Surrey council both react\n- a\n"
            "SUGGESTIONS: Top story | Local\n";
        assert(picco_news_topic_at(arch5, 0) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch5, 1) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch5, 2) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch5, 3) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch5, 4) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch5, 5) == PICCO_NEWS_TOPIC_CANADA);

        /* Suffix/prefix lookalikes and more same-name places:
         * Victorian (not Victoria), Mangaluru (not manga),
         * Halifax England, Ontario California, GMC Yukon (the
         * SUV) must not lane Canada/Manga; the real senses do. */
        const char *arch6 =
            "Victorian terrace prices surge in London\n- a\n- b\n\n"
            "Victorian-era shipwreck found off the coast\n- a\n- b\n\n"
            "Mangaluru port expansion approved by cabinet\n- a\n- b\n\n"
            "Halifax, England, mill fire evacuates street\n- a\n- b\n\n"
            "Ontario, California, warehouse fire contained\n- a\n- b\n\n"
            "GMC Yukon recall covers brake fault\n- a\n- b\n\n"
            "Victoria council approves new housing plan\n- a\n- b\n\n"
            "New manga volume tops sales chart\n- a\n- b\n\n"
            "Halifax council approves harbour plan\n- a\n- b\n\n"
            "Ontario budget tabled at legislature\n- a\n- b\n\n"
            "Yukon wildfire smoke drifts south\n- a\n- b\n\n"
            "Mangaka interview draws huge crowd\n- a\n- b\n";
        assert(picco_news_topic_at(arch6, 0) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch6, 1) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch6, 2) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch6, 3) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch6, 4) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch6, 5) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch6, 6) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch6, 7) == PICCO_NEWS_TOPIC_MANGA);
        assert(picco_news_topic_at(arch6, 8) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch6, 9) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch6, 10) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch6, 11) == PICCO_NEWS_TOPIC_MANGA);

        /* Bare "vinland" laned Norse history Manga (the manga
         * is Vinland Saga); Atlantic/territory capitals laned
         * World with no Canada token in SUGGESTIONS. */
        const char *arch7 =
            "Vinland settlement older than thought\n"
            "- Norse timber dated at dig site\n- b\n\n"
            "Vinland Saga chapter returns Friday\n- a\n- b\n\n"
            "Yellowknife wildfire smoke drifts south\n- a\n- b\n\n"
            "Charlottetown harbour festival draws crowds\n- a\n- b\n\n"
            "Newfoundland ferry sailings cancelled today\n- a\n- b\n\n"
            "Saskatoon council approves arena plan\n- a\n- b\n";
        assert(picco_news_topic_at(arch7, 0) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch7, 1) == PICCO_NEWS_TOPIC_MANGA);
        assert(picco_news_topic_at(arch7, 2) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch7, 3) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch7, 4) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch7, 5) == PICCO_NEWS_TOPIC_CANADA);

        /* The capitals added above brought lookalikes: Regina
         * King/Hall (people) and a Newfoundland dog laned
         * Canada; the city and province still do. */
        const char *arch8 =
            "Regina King joins new thriller cast\n- a\n- b\n\n"
            "Regina Hall hosts awards show Sunday\n- a\n- b\n\n"
            "Newfoundland dog wins rescue award\n- a\n- b\n\n"
            "Newfoundland puppies stolen from shelter\n- a\n- b\n\n"
            "Regina council approves arena repairs\n- a\n- b\n\n"
            "Newfoundland and Labrador budget tabled\n- a\n- b\n";
        assert(picco_news_topic_at(arch8, 0) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch8, 1) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch8, 2) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch8, 3) == PICCO_NEWS_TOPIC_WORLD);
        assert(picco_news_topic_at(arch8, 4) == PICCO_NEWS_TOPIC_CANADA);
        assert(picco_news_topic_at(arch8, 5) == PICCO_NEWS_TOPIC_CANADA);
    }

    /* OPTIONS lines: single-letter quiz choices count,
     * punctuation-only lines do not. */
    assert(picco_news_option_ok("A", 1));
    assert(picco_news_option_ok("7", 1));
    assert(picco_news_option_ok("AI", 2));
    assert(!picco_news_option_ok(".", 1));
    assert(!picco_news_option_ok("-", 1));
    /* Punctuation-only at any length: a "---" divider under
     * OPTIONS: became a dead tappable button and suppressed
     * the default choices. */
    assert(!picco_news_option_ok("---", 3));
    assert(!picco_news_option_ok("**", 2));
    assert(!picco_news_option_ok("||", 2));
    assert(!picco_news_option_ok("...", 3));
    assert(picco_news_option_ok("C++", 3));
    assert(picco_news_option_ok("$5", 2));
    assert(!picco_news_option_ok("", 0));
    assert(!picco_news_option_ok(NULL, 1));

    /* Article dates (Harry): device stamp on arrival, dash-supplied
     * Date: kept, old articles never re-dated, OPTIONS tail kept. */
    {
        const char *batch =
            "Newest story headline\n- a\n- b\n"
            "SUGGESTIONS: Canada | BC\n\n"
            "Dated by dash headline\nDate: Fri Dec 18\n- a\n\n"
            "OPTIONS:\n1. New items\n2. Categories\n";
        char out[2048], dv[32], head[64];
        int n = picco_news_stamp_dates(out, sizeof(out), batch,
                                       "Sat Dec 19");
        assert(n == 2);
        assert(strstr(out, "Newest story headline\nDate: Sat Dec 19\n"
                           "- a") == out);
        assert(strstr(out, "Date: Fri Dec 18") != NULL);
        assert(strstr(out, "OPTIONS:\n1. New items") != NULL);
        assert(picco_news_article_count(out) == 2);
        assert(picco_news_date_at(out, 0, dv, sizeof(dv)) &&
               strcmp(dv, "Sat Dec 19") == 0);
        assert(picco_news_date_at(out, 1, dv, sizeof(dv)) &&
               strcmp(dv, "Fri Dec 18") == 0);
        assert(!picco_news_date_at(out, 2, dv, sizeof(dv)));
        /* Headline identity unchanged by the stamp (dedupe/read). */
        assert(picco_news_headline_at(out, 0, head, sizeof(head)) &&
               strcmp(head, "Newest story headline") == 0);
        uint32_t h1[4], h2[4];
        assert(picco_news_article_hashes(batch, h1, 4) == 2);
        assert(picco_news_article_hashes(out, h2, 4) == 2);
        assert(h1[0] == h2[0] && h1[1] == h2[1]);
        /* Re-stamp a day later: existing dates win, byte-identical. */
        char out2[2048];
        assert(picco_news_stamp_dates(out2, sizeof(out2), out,
                                      "Sun Dec 20") == 2);
        assert(strcmp(out, out2) == 0);
        /* Merge prepend keeps each batch's own dates. */
        char merged[4096];
        int fi = 0;
        assert(picco_news_merge(merged, sizeof(merged),
                                "Sunday story headline\nDate: Sun Dec 20\n"
                                "- a\n", out, 100, &fi) == 3);
        assert(picco_news_date_at(merged, 0, dv, sizeof(dv)) &&
               strcmp(dv, "Sun Dec 20") == 0);
        assert(picco_news_date_at(merged, 1, dv, sizeof(dv)) &&
               strcmp(dv, "Sat Dec 19") == 0);
        /* Date: lines are not seen-headlines; lookalikes rejected. */
        assert(!picco_news_seen_headline("Date: Sat Dec 19", 16,
                                         head, sizeof(head)));
        assert(picco_news_date_value("**Date:** Sat Dec 19", 20,
                                     dv, sizeof(dv)) &&
               strcmp(dv, "Sat Dec 19") == 0);
        assert(!picco_news_date_value("Date: the movie", 15,
                                      dv, sizeof(dv)));
        assert(!picco_news_date_value("Dateline: Dec 19", 16,
                                      dv, sizeof(dv)));
        assert(!picco_news_date_value("- Date: Dec 19", 14,
                                      dv, sizeof(dv)));
        /* A long dash-supplied value (>= the 32-byte caller cap,
         * e.g. weekday + year + source) is still a date line:
         * recognition must not depend on buffer size, or stamp
         * inserts a second wrong date above it and the original
         * renders as body text. Value truncates to cap-1. */
        const char *longdate =
            "Date: Wednesday, Dec 23, 2026 - Global News";
        assert(picco_news_date_value(longdate, strlen(longdate),
                                     dv, sizeof(dv)));
        assert(strcmp(dv, "Wednesday, Dec 23, 2026 - Globa") == 0);
        const char *longbatch =
            "Big story headline here\n"
            "Date: Wednesday, Dec 23, 2026 - Global News\n"
            "- a bullet\n";
        assert(picco_news_stamp_dates(out, sizeof(out), longbatch,
                                      "Thu Dec 24") == 1);
        assert(strstr(out, "Wednesday, Dec 23, 2026 - Global News"));
        assert(!strstr(out, "Thu Dec 24"));
        assert(picco_news_date_at(longbatch, 0, dv, sizeof(dv)) &&
               strcmp(dv, "Wednesday, Dec 23, 2026 - Globa") == 0);
        assert(!picco_news_seen_headline(longdate, strlen(longdate),
                                         head, sizeof(head)));
        /* Truncation never splits a UTF-8 sequence at the cap. */
        char utfdate[64];
        strcpy(utfdate, "Date: Dec 23 - ");
        memset(utfdate + 15, 'x', 21);
        memcpy(utfdate + 36, "\xc3\xa9 tail", 7);
        assert(picco_news_date_value(utfdate, strlen(utfdate),
                                     dv, sizeof(dv)));
        assert(strlen(dv) == 30);
        /* Long lookalikes still rejected: no digit, or a pipe. */
        const char *nodigit =
            "Date: Wednesday, December twenty-third - Global";
        assert(!picco_news_date_value(nodigit, strlen(nodigit),
                                      dv, sizeof(dv)));
        const char *piped =
            "Date: Wednesday, Dec 23, 2026 | Global News";
        assert(!picco_news_date_value(piped, strlen(piped),
                                      dv, sizeof(dv)));
        /* A headline that merely starts "Date:" and contains a
         * digit is not a date line: it vanished from the article
         * and the lane row showed the first bullet instead, and
         * stamp_dates never stamped the article. A real date
         * value carries a month name or a numeric date. */
        const char *datehead =
            "Date: 2027 tour dates announced for the band";
        assert(!picco_news_date_value(datehead, strlen(datehead),
                                      dv, sizeof(dv)));
        const char *datehead2 = "Date: the movie opens Friday 12";
        assert(!picco_news_date_value(datehead2, strlen(datehead2),
                                      dv, sizeof(dv)));
        assert(picco_news_date_value("Date: 2026-12-23 - Global", 25,
                                     dv, sizeof(dv)));
        assert(picco_news_date_value(
                   "Date: December 23, 2026 - Global", 32,
                   dv, sizeof(dv)));
        /* Anchored shape: a month word or digit-dash-digit
         * anywhere in a headline is not a date line. */
        const char *datehead3 =
            "Date: May 2027 tour dates announced for the band";
        assert(!picco_news_date_value(datehead3, strlen(datehead3),
                                      dv, sizeof(dv)));
        const char *datehead4 =
            "Date: 5-3 win seals series for the home team";
        assert(!picco_news_date_value(datehead4, strlen(datehead4),
                                      dv, sizeof(dv)));
        const char *datehead5 =
            "Date: March 5 rally draws thousands downtown";
        assert(!picco_news_date_value(datehead5, strlen(datehead5),
                                      dv, sizeof(dv)));
        const char *datehead6 =
            "Date: June 12-14 festival lineup revealed";
        assert(!picco_news_date_value(datehead6, strlen(datehead6),
                                      dv, sizeof(dv)));
        /* Real shapes still accepted. */
        assert(picco_news_date_value("Date: 23 Dec 2026", 17,
                                     dv, sizeof(dv)));
        assert(picco_news_date_value(
                   "Date: Dec 23rd, 2026 - Canada", 29,
                   dv, sizeof(dv)));
        assert(picco_news_date_value(
                   "Date: 12/23/2026 - Global", 25,
                   dv, sizeof(dv)));
        assert(picco_news_date_value(
                   "Date: Sat, Dec 19 - Global", 26,
                   dv, sizeof(dv)));
        /* Abbreviated months map to their real month: the
         * abbrev list omits "may" and adds "sept", so an
         * index-derived month shifted Jun-Sep one early —
         * Jul 31 was rejected (second date stamped) while
         * Jun 31 / Sep 31 passed. */
        assert(picco_news_date_value("Date: Thu Jul 31", 16,
                                     dv, sizeof(dv)));
        assert(picco_news_date_value("Date: 31 Jul", 12,
                                     dv, sizeof(dv)));
        assert(picco_news_date_value("Date: Aug 31", 12,
                                     dv, sizeof(dv)));
        assert(picco_news_date_value("Date: Sept 30", 13,
                                     dv, sizeof(dv)));
        assert(!picco_news_date_value("Date: Jun 31", 12,
                                      dv, sizeof(dv)));
        assert(!picco_news_date_value("Date: Sep 31", 12,
                                      dv, sizeof(dv)));
        assert(!picco_news_date_value("Date: 31 Sept", 13,
                                      dv, sizeof(dv)));
        /* Parenthesized source instead of the prompted dash
         * form is still the date line: unrecognized, stamp
         * inserted a second date and a Date-first article
         * hashed the date line as its identity. */
        const char *parendate = "Date: Thu Dec 24 (CBC)";
        assert(picco_news_date_value(parendate, strlen(parendate),
                                     dv, sizeof(dv)) &&
               strcmp(dv, "Thu Dec 24 (CBC)") == 0);
        const char *parendate2 =
            "Date: Wednesday, Dec 23, 2026 (Global News)";
        assert(picco_news_date_value(parendate2,
                                     strlen(parendate2),
                                     dv, sizeof(dv)));
        const char *parenbatch =
            "Date: Thu Dec 24 (CBC)\n"
            "Orcas return to Richmond waters\n"
            "- a bullet\n\n"
            "Date: Thu Dec 24 (CBC)\n"
            "Canucks win in overtime thriller\n"
            "- a bullet\n";
        assert(picco_news_article_count(parenbatch) == 2);
        {
            uint32_t ph[2];
            assert(picco_news_article_hashes(parenbatch, ph, 2)
                   == 2 && ph[0] != ph[1]);
        }
        assert(picco_news_stamp_dates(out, sizeof(out),
                                      parenbatch,
                                      "Fri Dec 25") == 2);
        assert(!strstr(out, "Fri Dec 25"));
        assert(picco_news_headline_at(parenbatch, 1, head,
                                      sizeof(head)) &&
               strcmp(head,
                      "Canucks win in overtime thriller") == 0);
        /* Paren lookalikes stay headlines. */
        const char *parenhead =
            "Date: Dec 23 (rally draws thousands downtown)";
        assert(!picco_news_date_value(parenhead,
                                      strlen(parenhead),
                                      dv, sizeof(dv)));
        const char *parenhead2 = "Date: Dec 23 (CBC";
        assert(!picco_news_date_value(parenhead2,
                                      strlen(parenhead2),
                                      dv, sizeof(dv)));
        const char *parenhead3 = "Date: Dec 23 ()";
        assert(!picco_news_date_value(parenhead3,
                                      strlen(parenhead3),
                                      dv, sizeof(dv)));
        const char *datebatch =
            "Date: 2027 tour dates announced for the band\n"
            "- First bullet here.\n";
        assert(picco_news_stamp_dates(out, sizeof(out), datebatch,
                                      "Wed Dec 23") == 1);
        assert(strstr(out, "\nDate: Wed Dec 23\n") != NULL);
        assert(picco_news_headline_at(out, 0, head, sizeof(head)) &&
               strcmp(head,
                      "Date: 2027 tour dates announced for the band")
                   == 0);
        /* No articles / overflow are distinct, never a torn write. */
        assert(picco_news_stamp_dates(out, sizeof(out),
                                      "no bullets\n", "Sat Dec 19") == 0);
        char tiny[48];
        assert(picco_news_stamp_dates(tiny, sizeof(tiny), batch,
                                      "Sat Dec 19") == -1);
        assert(strlen(tiny) < sizeof(tiny));
    }

    /* Lane/lock headlines: a leading Date: line is not the
     * headline (render + date_at already allow Date first), bold/
     * markdown markers do not show, and truncation at the lane
     * buffer never splits a UTF-8 sequence (tofu row). */
    {
        const char *arch =
            "Date: Sun Dec 20\n**Orcas return to Richmond**\n- a\n\n"
            "## Canada wins gold medal\nDate: Sun Dec 20\n- a\n";
        char head[72];
        assert(picco_news_headline_at(arch, 0, head, sizeof(head)));
        assert(strcmp(head, "Orcas return to Richmond") == 0);
        assert(picco_news_headline_at(arch, 1, head, sizeof(head)));
        assert(strcmp(head, "Canada wins gold medal") == 0);
        /* e-acute straddling the cap: cut before it, whole UTF-8 */
        char longs[160];
        memset(longs, 'a', sizeof(longs));
        memcpy(longs + 70, "\xc3\xa9", 2);
        memcpy(longs + 72, " tail headline\n- a\n", 19);
        longs[91] = '\0';   /* headline_at takes a C string */
        assert(picco_news_headline_at(longs, 0, head, sizeof(head)));
        assert(strlen(head) == 70);
        /* Date-first identity: articles sharing a date must not
         * hash alike, or merge dedupe keeps only the first. */
        uint32_t hh[4];
        assert(picco_news_article_hashes(arch, hh, 4) == 2);
        assert(hh[0] != hh[1]);
        char merged[1024];
        int fi = 0;
        assert(picco_news_merge(merged, sizeof(merged), arch, NULL,
                                100, &fi) == 2);
        /* Bold-colon forms: lane text has no ** left, and plain /
         * **Foo:** / **Foo**: are one article to merge dedupe
         * (also short headlines, via the head_hash fallback). */
        const char *colon =
            "**Foo bar baz**:\n- a\n\n"
            "Foo bar baz:\n- a\n\n"
            "**Foo bar baz:**\n- a\n\n"
            "**Hi**:\n- a\n\n"
            "Hi:\n- a\n";
        assert(picco_news_headline_at(colon, 0, head, sizeof(head)));
        assert(strcmp(head, "Foo bar baz:") == 0);
        uint32_t ch[8];
        assert(picco_news_article_hashes(colon, ch, 8) == 5);
        assert(ch[0] == ch[1] && ch[1] == ch[2]);
        assert(ch[3] == ch[4]);
        assert(picco_news_merge(merged, sizeof(merged), colon, NULL,
                                100, &fi) == 2);
    }

    /* Badge cache fingerprint: read hashes cap at 128 with
     * shift+append, so count alone cannot key the unread badge —
     * the fingerprint must change on that shift+append. */
    {
        uint32_t full[128], shifted[128];
        for (int i = 0; i < 128; i++) full[i] = 1000u + (uint32_t)i;
        memcpy(shifted, full + 1, 127 * sizeof(uint32_t));
        shifted[127] = 9999u;
        assert(picco_news_read_fingerprint(full, 128) ==
               picco_news_read_fingerprint(full, 128));
        assert(picco_news_read_fingerprint(full, 128) !=
               picco_news_read_fingerprint(shifted, 128));
        assert(picco_news_read_fingerprint(full, 127) !=
               picco_news_read_fingerprint(full, 128));
        assert(picco_news_read_fingerprint(NULL, 0) ==
               picco_news_read_fingerprint(full, 0));
    }

    /* Bullet glyphs: a batch bulleted with •, * or "-\t" must
     * still count/adopt as articles, not vanish as intro text. */
    {
        const char *glyphs =
            "Headline one here\n\xe2\x80\xa2 first point\n"
            "\xe2\x80\xa2 second point\n\n"
            "Headline two here\n* first point\n* second point\n\n"
            "Headline three here\n-\tfirst point\n-\tsecond point\n";
        assert(picco_news_article_count(glyphs) == 3);
        char head[72];
        assert(picco_news_headline_at(glyphs, 0, head, sizeof(head)));
        assert(strcmp(head, "Headline one here") == 0);
        assert(picco_news_headline_at(glyphs, 2, head, sizeof(head)));
        assert(strcmp(head, "Headline three here") == 0);
        char merged[1024]; int fi = 0;
        assert(picco_news_merge(merged, sizeof(merged), glyphs, NULL,
                                100, &fi) == 3);
        /* *italic* at line start is not a bullet. */
        assert(!picco_news_bullet_line("*italic* words here", 19));
        assert(picco_news_bullet_line("\xe2\x80\xa2 point", 9));
        assert(picco_news_bullet_prefix("\xe2\x80\xa2 point", 9) == 4);
        assert(picco_news_bullet_prefix("-  point", 8) == 3);
        /* A • bullet is not a seen-headline either. */
        assert(!picco_news_seen_headline("\xe2\x80\xa2 some long bullet text",
                                         25, head, sizeof(head)));
    }

    /* More bullet glyphs: "+" (markdown), en/em dash, ‣ and ·
     * batches counted zero articles and vanished as intro text.
     * The tap prompt asks for bullets without naming a glyph. */
    {
        const char *glyphs2 =
            "Headline one here\nDate: Sat Dec 26 - Global\n"
            "+ first point\n+ second point\n+ third point\n"
            "SUGGESTIONS: Top story | World\n\n"
            "Headline two here\nDate: Sat Dec 26 - Canada\n"
            "\xe2\x80\x93 first point\n\xe2\x80\x93 second point\n"
            "\xe2\x80\x93 third point\n"
            "SUGGESTIONS: Top story | Canada\n\n"
            "Headline three here\n\xe2\x80\x94 first point\n"
            "\xe2\x80\x94 second point\n\n"
            "Headline four here\n\xe2\x80\xa3 first point\n"
            "\xc2\xb7 second point\n\n"
            "OPTIONS:\n1. Top story\n2. New items\n";
        assert(picco_news_article_count(glyphs2) == 4);
        char head[72];
        assert(picco_news_headline_at(glyphs2, 1, head, sizeof(head)));
        assert(strcmp(head, "Headline two here") == 0);
        char merged[2048]; int fi = 0;
        assert(picco_news_merge(merged, sizeof(merged), glyphs2, NULL,
                                100, &fi) == 4);
        assert(picco_news_article_count(merged) == 4);
        assert(picco_news_bullet_prefix("+ point", 7) == 2);
        assert(picco_news_bullet_prefix("\xe2\x80\x93 point", 9) == 4);
        assert(picco_news_bullet_prefix("\xc2\xb7 point", 8) == 3);
        /* No blank after the marker: not a bullet. */
        assert(!picco_news_bullet_line("+5 degrees and rising",
                                       strlen("+5 degrees and rising")));
        assert(!picco_news_bullet_line("\xe2\x80\x93" "5 degrees today",
                                       strlen("\xe2\x80\x93"
                                              "5 degrees today")));
        /* Such bullets are not seen-headlines either. */
        assert(!picco_news_seen_headline(
            "+ some long bullet text here",
            strlen("+ some long bullet text here"),
            head, sizeof(head)));
        assert(!picco_news_seen_headline(
            "\xe2\x80\x93 some long bullet text",
            strlen("\xe2\x80\x93 some long bullet text"),
            head, sizeof(head)));
        /* Bullet-form headline identity/lane match the plain form
         * whatever the glyph, or dedupe splits the article. */
        const char *plain =
            "Same headline here\n- first point\n- second point\n";
        const char *plus =
            "+ Same headline here\n+ first point\n+ second point\n";
        const char *endash =
            "\xe2\x80\x93 Same headline here\n"
            "\xe2\x80\x93 first point\n\xe2\x80\x93 second point\n";
        uint32_t hp[1], hq[1], hr[1];
        assert(picco_news_article_hashes(plain, hp, 1) == 1);
        assert(picco_news_article_hashes(plus, hq, 1) == 1);
        assert(picco_news_article_hashes(endash, hr, 1) == 1);
        assert(hp[0] == hq[0] && hp[0] == hr[0]);
        assert(picco_news_headline_at(plus, 0, head, sizeof(head)));
        assert(strcmp(head, "Same headline here") == 0);
        assert(picco_news_headline_at(endash, 0, head, sizeof(head)));
        assert(strcmp(head, "Same headline here") == 0);
        /* Loose list with "+" bullets stays one article. */
        const char *loose =
            "Loose headline here\n\nDate: Sat Dec 26 - Global\n\n"
            "+ first point\n\n+ second point\n\n"
            "SUGGESTIONS: Top story | World\n";
        assert(picco_news_article_count(loose) == 1);
    }

    /* NBSP (U+00A0) typography: "-\u00a0" bullets and a blank
     * separator line holding only NBSP/spaces must still split
     * and count articles, not drop/merge the whole batch. */
    {
        const char *nbsp =
            "Headline one here\n-\xc2\xa0" "first point\n"
            "\xc2\xa0\n"
            "Headline two here\n- second point\n"
            "   \n"
            "Headline three here\n\xe2\x80\xa2\xc2\xa0" "third point\n";
        assert(picco_news_article_count(nbsp) == 3);
        char head[72];
        assert(picco_news_headline_at(nbsp, 1, head, sizeof(head)));
        assert(strcmp(head, "Headline two here") == 0);
        assert(picco_news_bullet_prefix("-\xc2\xa0point", 8) == 3);
        assert(picco_news_blank_sep("\n\xc2\xa0\nNext") == 4);
        assert(picco_news_blank_sep("\n   \nNext") == 5);
        assert(picco_news_blank_sep("\n\nNext") == 2);
        assert(picco_news_blank_sep("\nNext line\n") == 0);
        assert(picco_news_blank_sep("x\n\nNext") == 0);
        /* NBSP inside a Date: line is still that article's date:
         * unrecognized, stamp_dates inserted a second (wrong,
         * today) date above it and the lane row lost the date. */
        char dv[32];
        const char *nbsp_date = "Date:\xc2\xa0Thu Dec 24";
        assert(picco_news_date_value(nbsp_date, strlen(nbsp_date),
                                     dv, sizeof(dv)));
        assert(strcmp(dv, "Thu Dec 24") == 0);
        const char *nbsp_date2 = "\xc2\xa0" "Date: Thu\xc2\xa0" "Dec\xc2\xa0"
                                 "24\xc2\xa0-\xc2\xa0" "CBC";
        assert(picco_news_date_value(nbsp_date2, strlen(nbsp_date2),
                                     dv, sizeof(dv)));
        assert(strcmp(dv, "Thu Dec 24 - CBC") == 0);
        const char *dated =
            "Big headline here\nDate:\xc2\xa0Thu Dec 24\n"
            "- bullet one\n\nSecond headline\n- b\n";
        char stamped[512];
        assert(picco_news_stamp_dates(stamped, sizeof(stamped),
                                      dated, "Fri Dec 25") == 2);
        assert(strstr(stamped, "Date: Fri Dec 25\nDate:") == NULL);
        assert(picco_news_date_at(dated, 0, dv, sizeof(dv)));
        assert(strcmp(dv, "Thu Dec 24") == 0);
        /* A headline merely starting "Date:" with NBSP spacing
         * is still a headline, not a date. */
        const char *not_date = "Date:\xc2\xa0May\xc2\xa0" "2027 tour"
                               " dates announced for the band";
        assert(!picco_news_date_value(not_date, strlen(not_date),
                                      dv, sizeof(dv)));
    }

    /* Enumerated / bold-space-colon headlines: a batch numbered
     * "1. Foo" / "2) Bar" or headed "**Foo** :" is the same
     * article as the plain headline — lane rows must not show
     * the number or literal **, and dedupe/read/seen identity
     * must not split it in two (repeats Harry already read). */
    {
        const char *num =
            "1. Foo bar baz qux\n- a\n\n"
            "Foo bar baz qux\n- a\n\n"
            "2) **Bar baz qux foo** :\n- b\n\n"
            "Bar baz qux foo:\n- b\n\n"
            "3. Hi\n- c\n\n"
            "Hi\n- c\n\n"
            "3.5 magnitude quake hits coast\n- d\n";
        char head[72];
        assert(picco_news_headline_at(num, 0, head, sizeof(head)));
        assert(strcmp(head, "Foo bar baz qux") == 0);
        assert(picco_news_headline_at(num, 2, head, sizeof(head)));
        assert(strcmp(head, "Bar baz qux foo:") == 0);
        assert(picco_news_headline_at(num, 4, head, sizeof(head)));
        assert(strcmp(head, "Hi") == 0);
        /* A decimal is not an enumeration. */
        assert(picco_news_headline_at(num, 6, head, sizeof(head)));
        assert(strcmp(head, "3.5 magnitude quake hits coast") == 0);
        uint32_t nh[8];
        assert(picco_news_article_hashes(num, nh, 8) == 7);
        assert(nh[0] == nh[1] && nh[2] == nh[3] && nh[4] == nh[5]);
        char merged[1024]; int fi = 0;
        assert(picco_news_merge(merged, sizeof(merged), num, NULL,
                                100, &fi) == 4);
        assert(picco_news_seen_headline("1. Foo bar baz qux", 18,
                                        head, sizeof(head)));
        assert(strcmp(head, "Foo bar baz qux") == 0);
        assert(picco_news_seen_headline("**Foo bar baz** :", 17,
                                        head, sizeof(head)));
        assert(strcmp(head, "Foo bar baz:") == 0);
    }

    /* Markdown divider separators: dash sometimes separates
     * articles with "---"/"***" and no blank line, which glued
     * the next article onto this one; a leading divider became
     * the headline identity, so the same article plain vs
     * divider-led duplicated in merge instead of deduping. A
     * setext underline ("Headline\n---\n- bullet") must not
     * split the headline from its bullets. */
    {
        const char *div =
            "First headline here\n- bullet one\n---\n"
            "Second headline here\n- bullet two\n***\n"
            "Third headline here\n- bullet three\n";
        char head[72];
        assert(picco_news_article_count(div) == 3);
        assert(picco_news_headline_at(div, 1, head, sizeof(head)));
        assert(strcmp(head, "Second headline here") == 0);
        const char *lead = "---\nFirst headline here\n- bullet one\n";
        const char *plain = "First headline here\n- bullet one\n";
        assert(picco_news_headline_at(lead, 0, head, sizeof(head)));
        assert(strcmp(head, "First headline here") == 0);
        char merged[512];
        assert(picco_news_merge(merged, sizeof(merged), lead, plain,
                                10, NULL) == 1);
        const char *setext = "First headline here\n---\n- bullet one\n";
        assert(picco_news_article_count(setext) == 1);
        assert(picco_news_headline_at(setext, 0, head, sizeof(head)));
        assert(strcmp(head, "First headline here") == 0);
        /* Spaced divider and CRLF divider separate too; a
         * two-dash line is not a divider. */
        const char *spaced =
            "First headline here\n- a\n- - -\n"
            "Second headline here\n- b\r\n---\r\n"
            "Third headline here\n- c\n--\n- d\n";
        assert(picco_news_article_count(spaced) == 3);
    }


    /* Loose markdown lists: dash puts a blank line between
     * bullets (and after the headline/Date: line). Every blank
     * used to split, so one article became per-bullet fragments
     * with bullet-text headlines, no date and no SUGGESTIONS,
     * burning the preload cap 3x faster. A blank before a
     * bullet/Date:/SUGGESTIONS continuation of a headline-led
     * article is not a separator; briefing bullet-first blocks
     * and an intro before a bullet-first article still split. */
    {
        const char *loose =
            "SkyTrain service restored after fault\n"
            "Date: Sat Dec 26 - Global\n"
            "- Signal fault cleared before morning rush hour.\n\n"
            "- Trains running normally on Expo Line again.\n\n"
            "- TransLink apologized for delays to riders.\n\n"
            "SUGGESTIONS: Top story | Local | Transit\n\n"
            "Canucks win overtime thriller at home\n\n"
            "Date: Sat Dec 26 - Sportsnet\n\n"
            "- Winning goal came ninety seconds into overtime.\n\n"
            "- Goalie stopped thirty eight shots in win.\n"
            "SUGGESTIONS: Top story | Canada | Sports\n";
        char head[72], dv[32];
        assert(picco_news_article_count(loose) == 2);
        assert(picco_news_headline_at(loose, 0, head, sizeof(head)));
        assert(strcmp(head, "SkyTrain service restored after fault") == 0);
        assert(picco_news_headline_at(loose, 1, head, sizeof(head)));
        assert(strcmp(head, "Canucks win overtime thriller at home") == 0);
        assert(picco_news_date_at(loose, 1, dv, sizeof(dv)));
        assert(strcmp(dv, "Sat Dec 26 - Sportsnet") == 0);
        /* Already dated despite the blanks: no second stamp. */
        char stamped[2048];
        assert(picco_news_stamp_dates(stamped, sizeof(stamped), loose,
                                      "Sun Dec 27") == 2);
        assert(strstr(stamped, "Sun Dec 27") == NULL);
        char merged[2048]; int fi = 0;
        assert(picco_news_merge(merged, sizeof(merged), loose, NULL,
                                100, &fi) == 2);
        /* Streaming merge safety: mid-stream, the last span may
         * still be growing -- a loose-list blank between bullets
         * is not a separator. Merging that truncated article
         * into an append top-up dedupe-blocked the finished
         * version (first copy wins), losing bullets 2-3 and
         * SUGGESTIONS for good. Only articles followed by
         * another article may stream-merge. */
        {
            const char *partial =
                "SkyTrain service restored after fault\n"
                "Date: Sat Dec 26 - Global\n"
                "- Signal fault cleared before morning rush hour.\n\n"
                "- Trains running nor";
            int safe_n = -1;
            assert(picco_news_stream_safe_len(partial, &safe_n) == 0);
            assert(safe_n == 0);
            /* Second article started: the first is complete,
             * loose bullets and SUGGESTIONS included. */
            size_t safe_len = picco_news_stream_safe_len(loose, &safe_n);
            assert(safe_n == 1);
            char prefix[1024];
            assert(safe_len < sizeof(prefix));
            memcpy(prefix, loose, safe_len);
            prefix[safe_len] = '\0';
            assert(strstr(prefix, "TransLink apologized") != NULL);
            assert(strstr(prefix, "SUGGESTIONS") != NULL);
            assert(strstr(prefix, "Canucks") == NULL);
            /* Append top-up end to end: stream-merge the safe
             * prefix, then the settled batch -- nothing lost. */
            char archive[2048], settled[2048];
            assert(picco_news_merge(archive, sizeof(archive), "",
                                    prefix, 100, NULL) == 1);
            assert(picco_news_merge(settled, sizeof(settled), archive,
                                    loose, 100, NULL) == 2);
            assert(strstr(settled, "Trains running normally") != NULL);
            assert(strstr(settled, "TransLink apologized") != NULL);
            assert(picco_news_stream_safe_len(NULL, &safe_n) == 0);
            assert(safe_n == 0);
        }
        /* Briefing bullet-first blocks still split on blanks,
         * and an intro before one still drops. */
        const char *brief =
            "Here is your briefing for today, Harry.\n\n"
            "- RICHMOND WEATHER: rain and flooding warning.\n"
            "  High tide near nine this morning.\n\n"
            "- B.C.: Squamish is under an emergency tonight.\n"
            "  Crews are sandbagging the river bank.\n";
        assert(picco_news_article_count(brief) == 2);
        assert(picco_news_headline_at(brief, 0, head, sizeof(head)));
        assert(strstr(head, "RICHMOND WEATHER") != NULL);
    }


    /* FF/VT separator lines split articles like blank lines;
     * invisible operators / Arabic mark / interlinear anchors
     * are not article text (textnorm drops them too). */
    {
        const char *ff =
            "**Head one**\n- x\n\f\n**Head two**\n- y\n";
        const char *vt =
            "**Head one**\n- x\n\v\n**Head two**\n- y\n";
        assert(picco_news_article_count(ff) == 2);
        assert(picco_news_article_count(vt) == 2);
        assert(picco_news_blank_line("\f", 1));
        assert(picco_news_blank_line("\v", 1));
        assert(picco_news_blank_line("\xe2\x81\xa1", 3)); /* U+2061 */
        assert(picco_news_blank_line("\xd8\x9c", 2));     /* U+061C */
        assert(picco_news_blank_line("\xe2\x81\xaa", 3)); /* U+206A */
        assert(picco_news_blank_line("\xef\xbf\xb9", 3)); /* U+FFF9 */
    }

    /* A bullet-first article (bullet-form headline, or headline
     * lost) after a normal article: the blank-line joiner read
     * back as a loose-list continuation of the previous article,
     * so merge/stamp reported N articles while the archive
     * recounted N-1 and the bullet-first article was hidden
     * inside its predecessor. The written archive must recount
     * to exactly what the writer reported. */
    {
        const char *batch =
            "Normal headline here\nDate: Sat Dec 19\n"
            "- first bullet\n- second bullet\n---\n"
            "- Bullet headline story\n"
            "- its first bullet\n- its second bullet\n";
        assert(picco_news_article_count(batch) == 2);
        char out[2048]; int fi = 0;
        assert(picco_news_merge(out, sizeof(out), batch, NULL,
                                100, &fi) == 2);
        assert(picco_news_article_count(out) == 2);
        char head[96];
        assert(picco_news_headline_at(out, 1, head, sizeof(head)));
        assert(strstr(head, "Bullet headline") != NULL);
        int df = 0, ni = 0;
        assert(picco_news_merge_roll_append(out, sizeof(out),
                                            batch, batch, 100,
                                            &df, &ni) == 2);
        assert(picco_news_article_count(out) == 2);
        assert(picco_news_drop_articles(out, sizeof(out), batch,
                                        NULL, 0) == 2);
        assert(picco_news_article_count(out) == 2);
        assert(picco_news_stamp_dates(out, sizeof(out), batch,
                                      "Sun Dec 20") == 2);
        assert(picco_news_article_count(out) == 2);
    }

    /* Boss census variant (2026-12-26, generated shape, no
     * observed real batch): a bullet-first article blank-joined
     * after a tight headline-led article with NO SUGGESTIONS
     * line counted as a loose-list continuation -- 2 articles
     * merged as 1, the second hidden inside the first. A blank
     * before a tight run of 2+ bullets splits; loose lists
     * (single bullet after each blank) still stay one article,
     * as the loose test above pins. Permanent census shape. */
    {
        const char *batch =
            "SkyTrain service restored after fault\n"
            "Date: Sat Dec 26 - Global\n"
            "- Signal fault cleared before morning rush hour.\n"
            "- Trains running normally on Expo Line again.\n"
            "- TransLink apologized for delays to riders.\n"
            "\n"
            "- Canucks win overtime thriller at home\n"
            "- Winning goal came ninety seconds into overtime.\n"
            "- Goalie stopped thirty eight shots in win.\n";
        assert(picco_news_article_count(batch) == 2);
        char head[96];
        assert(picco_news_headline_at(batch, 0, head, sizeof(head)));
        assert(strcmp(head,
                      "SkyTrain service restored after fault") == 0);
        assert(picco_news_headline_at(batch, 1, head, sizeof(head)));
        assert(strstr(head, "Canucks win overtime") != NULL);
        char out[2048]; int fi = 0;
        assert(picco_news_merge(out, sizeof(out), batch, NULL,
                                100, &fi) == 2);
        assert(picco_news_article_count(out) == 2);
        int df = 0, ni = 0;
        assert(picco_news_merge_roll_append(out, sizeof(out),
                                            batch, batch, 100,
                                            &df, &ni) == 2);
        assert(picco_news_article_count(out) == 2);
        assert(picco_news_stamp_dates(out, sizeof(out), batch,
                                      "Sun Dec 27") == 2);
        assert(picco_news_article_count(out) == 2);
        /* Same shape with the predecessor loose (blank between
         * its 3 bullets) and still no SUGGESTIONS: the tight
         * bullet-first run behind it still splits. */
        const char *loose_pred =
            "SkyTrain service restored after fault\n"
            "- Signal fault cleared before morning rush hour.\n\n"
            "- Trains running normally on Expo Line again.\n\n"
            "- TransLink apologized for delays to riders.\n"
            "\n"
            "- Canucks win overtime thriller at home\n"
            "- Winning goal came ninety seconds into overtime.\n";
        assert(picco_news_article_count(loose_pred) == 2);
        assert(picco_news_headline_at(loose_pred, 1, head,
                                      sizeof(head)));
        assert(strstr(head, "Canucks win overtime") != NULL);
    }

    /* Roll-append byte cap must count the 6-byte divider joiner
     * before a bullet-first article, not a 2-byte blank line.
     * Assuming 2 kept one front article too many: the write ran
     * out of room mid-batch and the bullet-first new article was
     * silently skipped for the smaller one behind it, even though
     * dropping that front article fit the whole new batch. */
    {
        const char *old_a = "Old front headline\n- old front bullet";
        const char *old_b = "Old back headline\n- old back bullet";
        const char *new_c = "- Bullet headline story\n- its bullet";
        const char *new_d = "New back headline\n- new back bullet";
        char oldt[512], newt[512], out[1024];
        snprintf(oldt, sizeof(oldt), "%s\n\n%s", old_a, old_b);
        snprintf(newt, sizeof(newt), "%s\n\n---\n%s", new_c, new_d);
        /* Cap where old_b + new batch fits only under the wrong
         * 2-byte joiner assumption; the new batch alone fits. */
        size_t cap = strlen(old_b) + 2 + strlen(new_c) + 2 +
                     strlen(new_d) + 1;
        int df = 0, ni = 0;
        int total = picco_news_merge_roll_append(out, cap, oldt,
                                                 newt, 100, &df, &ni);
        assert(ni == 2);
        assert(total == 2);
        assert(df == 2);
        assert(picco_news_article_count(out) == 2);
        assert(strstr(out, "Bullet headline") != NULL);
        assert(strstr(out, "New back headline") != NULL);
    }

    /* Present-read count: retained hashes for articles no longer
     * in the archive (trim/delete-all keep them so repeats purge
     * on merge) must not count as deletable read articles. */
    {
        uint32_t arch[4] = { 11, 22, 33, 44 };
        uint32_t read_h[3] = { 22, 99, 44 };
        assert(picco_news_present_read_count(arch, 4, read_h, 3) == 2);
        assert(picco_news_present_read_count(arch, 4, read_h, 0) == 0);
        uint32_t gone[2] = { 77, 99 };
        assert(picco_news_present_read_count(arch, 4, gone, 2) == 0);
        assert(picco_news_present_read_count(NULL, 0, read_h, 3) == 0);
    }

    /* Load-time date stamping must mark state dirty when it
     * changes the archive: the pos file hashes the in-memory
     * (stamped) archive, so a pos-only flush over the unstamped
     * on-card archive mismatched on next boot and salvage reset
     * resume to page 1 / epoch 0. Already-dated: no rewrite. */
    {
        const char *undated =
            "Undated story headline\n- a\n- b\n\n"
            "Second story headline\n- c\n";
        char out[2048];
        assert(picco_news_stamp_dates(out, sizeof(out), undated,
                                      "Sun Dec 27") == 2);
        assert(picco_news_text_changed(undated, out));
        assert(picco_news_hash(undated) != picco_news_hash(out));
        char out2[2048];
        assert(picco_news_stamp_dates(out2, sizeof(out2), out,
                                      "Mon Dec 28") == 2);
        assert(!picco_news_text_changed(out, out2));
        assert(!picco_news_text_changed(NULL, NULL));
        assert(!picco_news_text_changed("", NULL));
        assert(picco_news_text_changed(NULL, "x"));
        assert(picco_news_text_changed("x", NULL));
    }

    /* Merge order at the cap (2026-12-29): read articles still
     * in the archive must be purged BEFORE the merge cap
     * applies, else they count against the cap and evict
     * oldest unread articles, then get purged anyway. Caller
     * (news_merge_into_archive) purges first; lock the helper
     * sequence: archive 5 (first 2 read), cap 5, prepend 1 new
     * -> 4 kept, oldest unread survives. */
    {
        const char *arch =
            "Read one headline\n- a\n\n"
            "Read two headline\n- b\n\n"
            "Unread three headline\n- c\n\n"
            "Unread four headline\n- d\n\n"
            "Oldest unread headline\n- e\n";
        const char *fresh1 = "Brand new headline\n- f\n";
        uint32_t rh[2];
        assert(picco_news_head_hash_at(arch, 0, &rh[0]));
        assert(picco_news_head_hash_at(arch, 1, &rh[1]));
        char purged[1024], merged[1024];
        int fi2 = 0;
        assert(picco_news_purge_read(purged, sizeof(purged), arch,
                                     rh, 2) == 3);
        int n2 = picco_news_merge(merged, sizeof(merged), fresh1,
                                  purged, 5, &fi2);
        assert(n2 == 4 && fi2 == 1);
        assert(strstr(merged, "Oldest unread headline") != NULL);
        assert(strstr(merged, "Read one headline") == NULL);
    }

    puts("newsresume ok");
    return 0;
}
