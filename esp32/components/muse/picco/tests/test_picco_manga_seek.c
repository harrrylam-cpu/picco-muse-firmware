#include "../picco_manga_seek.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    /* Slider ends and middle */
    assert(picco_manga_page_for_step(0, 100) == 0);
    assert(picco_manga_page_for_step(39, 100) == 99);
    assert(picco_manga_page_for_step(20, 100) == 50);
    assert(picco_manga_page_for_step(-3, 100) == 0);
    assert(picco_manga_page_for_step(99, 100) == 99);
    assert(picco_manga_page_for_step(20, 1) == 0);
    assert(picco_manga_page_for_step(20, 0) == 0);
    /* Small chapter: every step lands in range */
    for (int s = 0; s < 40; s++) {
        int pg = picco_manga_page_for_step(s, 44);
        assert(pg >= 0 && pg < 44);
    }
    assert(picco_manga_page_for_step(39, 44) == 43);
    /* Jump 10 clamps */
    assert(picco_manga_jump(43, 10, 100) == 53);
    assert(picco_manga_jump(43, -10, 100) == 33);
    assert(picco_manga_jump(95, 10, 100) == 99);
    assert(picco_manga_jump(5, -10, 100) == 0);
    assert(picco_manga_jump(0, 10, 0) == 0);
    /* Wild inputs clamp, never overflow */
    assert(picco_manga_jump(INT_MAX, INT_MAX, 100) == 99);
    assert(picco_manga_jump(INT_MIN, INT_MIN, 100) == 0);
    assert(picco_manga_page_for_step(39, INT_MAX) == INT_MAX - 1);
    /* Sibling chapters share a parent; Fav/Recent neighbours don't */
    assert(picco_manga_same_parent("/sdcard/manga/Gantz/Ch 1",
                                   "/sdcard/manga/Gantz/Ch 2"));
    assert(picco_manga_same_parent("/sdcard/manga/Gantz/Ch 1",
                                   "/sdcard/manga/Gantz/Ch 2.cbz"));
    assert(!picco_manga_same_parent("/sdcard/manga/Gantz/Ch 1",
                                    "/sdcard/manga/Berserk/Ch 2"));
    assert(!picco_manga_same_parent("/sdcard/manga/Gantz",
                                    "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_same_parent(NULL, "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_same_parent("Ch 1", "Ch 2"));
    /* Shelf-level chapters of different series are not siblings */
    assert(!picco_manga_same_parent("/sdcard/manga/Gantz Ch 1.cbz",
                                    "/sdcard/manga/Berserk Ch 1.cbz"));
    assert(picco_manga_same_parent("/sdcard/manga/Gantz/Ch 1/",
                                   "/sdcard/manga/Gantz/Ch 2/"));
    /* Same series = same first folder under either shelf (a CBZ
     * opened from books/ is still manga; Search/Recent mix shelves).
     * The old manga-only strip left books paths with an empty first
     * component, so ANY two books chapters counted as one series. */
    assert(picco_manga_same_series("/sdcard/manga/Gantz/Vol 1/Ch 1",
                                   "/sdcard/manga/Gantz/Vol 2/Ch 9"));
    assert(!picco_manga_same_series("/sdcard/manga/Gantz/Ch 1",
                                    "/sdcard/manga/Berserk/Ch 2"));
    assert(picco_manga_same_series("/sdcard/books/Alpha/Ch 1.cbz",
                                   "/sdcard/books/Alpha/Ch 2.cbz"));
    assert(!picco_manga_same_series("/sdcard/books/Alpha/Ch 1.cbz",
                                    "/sdcard/books/Beta/Ch 2.cbz"));
    assert(!picco_manga_same_series("books/Alpha/Ch 1",
                                    "books/Beta/Ch 2"));
    assert(!picco_manga_same_series("/sdcard/books/Alpha Ch 1.cbz",
                                    "/sdcard/books/Beta Ch 1.cbz"));
    assert(!picco_manga_same_series("/sdcard/other/Alpha/Ch 1",
                                    "/sdcard/other/Beta/Ch 2"));
    assert(!picco_manga_same_series(NULL, "/sdcard/books/Alpha/Ch 1"));
    /* Zoom key: series folder, shelf-level chapter, no prefix bleed */
    assert(picco_manga_zoom_key_matches("/sdcard/manga/Gantz",
                                        "/sdcard/manga/Gantz/Ch 1"));
    assert(picco_manga_zoom_key_matches("/sdcard/manga/Ch 1",
                                        "/sdcard/manga/Ch 1"));
    assert(!picco_manga_zoom_key_matches("/sdcard/manga/Gantz",
                                         "/sdcard/manga/Gantz2/Ch 1"));
    assert(!picco_manga_zoom_key_matches("", "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_zoom_key_matches(NULL, "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_zoom_key_matches("/sdcard/manga",
                                         "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_zoom_key_matches("/sdcard",
                                         "/sdcard/manga/Gantz/Ch 1"));
    assert(picco_manga_zoom_key_matches("/sdcard/manga/Gantz/",
                                        "/sdcard/manga/Gantz/Ch 1"));
    /* FAT case-insensitivity: mixed-source path case (card scan vs
     * manifest/stored) must not split a series, sibling shelf-level
     * chapters, or orphan/reject the zoom key wrongly. */
    assert(picco_manga_same_series("/sdcard/Manga/GANTZ/Ch 1",
                                   "/sdcard/manga/gantz/Ch 2"));
    assert(picco_manga_same_series("Manga/Gantz/Ch 1",
                                   "manga/GANTZ/Ch 2"));
    assert(picco_manga_same_parent("/sdcard/manga/GANTZ/Ch 1",
                                   "/sdcard/manga/gantz/Ch 2"));
    assert(!picco_manga_same_parent("/sdcard/Manga/Gantz Ch 1.cbz",
                                    "/sdcard/Manga/Berserk Ch 1.cbz"));
    assert(picco_manga_zoom_key_matches("/sdcard/manga/GANTZ",
                                        "/sdcard/Manga/gantz/Ch 1"));
    assert(!picco_manga_zoom_key_matches("/sdcard/Manga",
                                         "/sdcard/Manga/Gantz/Ch 1"));
    assert(!picco_manga_same_series("/sdcard/manga/Gantz/Ch 1",
                                    "/sdcard/manga/BERSERK/Ch 2"));
    /* Percent: first page is not 0%, last is 100%, wild clamps */
    assert(picco_manga_pct(0, 44) == 2);
    assert(picco_manga_pct(0, 1000) == 1);
    assert(picco_manga_pct(43, 44) == 100);
    assert(picco_manga_pct(0, 1) == 100);
    assert(picco_manga_pct(0, 0) == 0);
    assert(picco_manga_pct(-5, 44) == 2);
    assert(picco_manga_pct(9999, 44) == 100);
    assert(picco_manga_pct(INT_MAX, INT_MAX) == 100);
    /* Resume vs a shrunken chapter: opening while sync is partial
     * (saved page past the pages present) must clamp the display
     * but preserve the stored place, not persist the clamp over
     * it -- same wipe the book reader had (aeafec8). */
    {
        bool preserve = false;
        assert(picco_manga_resume_page(40, 12, &preserve) == 11);
        assert(preserve);
        /* Normal resume: exact page, nothing to preserve. */
        preserve = true;
        assert(picco_manga_resume_page(40, 44, &preserve) == 40);
        assert(!preserve);
        /* Saved on the real last page: finished, not preserved. */
        preserve = true;
        assert(picco_manga_resume_page(43, 44, &preserve) == 43);
        assert(!preserve);
        /* Absent/corrupt saved place and empty chapter. */
        preserve = true;
        assert(picco_manga_resume_page(0, 44, &preserve) == 0);
        assert(!preserve);
        assert(picco_manga_resume_page(-3, 44, &preserve) == 0);
        assert(!preserve);
        assert(picco_manga_resume_page(40, 0, &preserve) == 0);
        /* Preserve latch: clamp page blocked only until moved. */
        assert(!picco_manga_pos_save_ok(true, 11, 11, false));
        assert(picco_manga_pos_save_ok(true, 5, 11, false));
        assert(picco_manga_pos_save_ok(true, 11, 11, true));
        assert(picco_manga_pos_save_ok(false, 11, 11, false));
        assert(!preserve);
        assert(picco_manga_resume_page(40, 12, NULL) == 11);
    }
    /* Zoom render failure: only drop+forget the per-series zoom
     * when the fit retry actually renders (zoom was the problem).
     * One corrupt page failing both must keep Harry's zoom. */
    assert(picco_manga_zoom_drop_on_fit(true, true));
    assert(!picco_manga_zoom_drop_on_fit(true, false));
    assert(!picco_manga_zoom_drop_on_fit(false, true));
    assert(!picco_manga_zoom_drop_on_fit(false, false));
    /* Footer filename: ellipsize keeps the extension, so a
     * converted .png never reads like the stale .jpg beside it. */
    {
        char out[96];
        picco_manga_footer_name(out, sizeof(out), "01.png", 40);
        assert(strcmp(out, "01.png") == 0);
        picco_manga_footer_name(out, sizeof(out),
                                "a-very-long-page-name.png", 14);
        assert(strcmp(out, "a-very-....png") == 0);
        assert(strlen(out) == 14);
        picco_manga_footer_name(out, sizeof(out),
                                "a-very-long-page-name.jpeg", 12);
        assert(strcmp(out, "a-ve....jpeg") == 0);
        /* No usable extension: plain ellipsize. */
        picco_manga_footer_name(out, sizeof(out),
                                "a-very-long-page-name", 10);
        assert(strcmp(out, "a-very-...") == 0);
        picco_manga_footer_name(out, sizeof(out), ".hidden-page", 8);
        assert(strcmp(out, ".hidd...") == 0);
        /* Tiny budgets and caps never overflow or split UTF-8. */
        picco_manga_footer_name(out, sizeof(out), "page.png", 3);
        assert(strlen(out) <= 3);
        picco_manga_footer_name(out, 6, "a-very-long.png", 40);
        assert(strlen(out) <= 5);
        picco_manga_footer_name(out, sizeof(out),
                                "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9-page.png", 10);
        assert(strlen(out) <= 10);
        assert(strstr(out, ".png") != NULL);
        picco_manga_footer_name(out, sizeof(out), NULL, 10);
        assert(out[0] == '\0');
        picco_manga_footer_name(out, sizeof(out), "", 10);
        assert(out[0] == '\0');
    }
    /* Chapter jump onto the current page is no jump (toast,
     * no silent redraw); a real move passes through. */
    assert(picco_manga_jump_or_none(0, 0) == -1);
    assert(picco_manga_jump_or_none(41, 41) == -1);
    assert(picco_manga_jump_or_none(41, 51) == 51);
    assert(picco_manga_jump_or_none(41, 31) == 31);
    /* Render failure = unseen page (chapter must not finish over
     * it), except OOM (transient, retry may show it) and bad index
     * (no page was attempted). esp_err values: OK 0, FAIL -1,
     * NO_MEM 0x101, INVALID_ARG 0x102, NOT_FOUND 0x105,
     * NOT_SUPPORTED 0x106. */
    assert(!picco_manga_render_unseen(0));
    assert(picco_manga_render_unseen(-1));
    assert(!picco_manga_render_unseen(0x101));
    assert(!picco_manga_render_unseen(0x102));
    assert(picco_manga_render_unseen(0x105));
    assert(picco_manga_render_unseen(0x106));
    /* Folder JPEG load: over the 2 MiB feasible cap is a deterministic
     * NOT_SUPPORTED (unseen, no cache-evicting OOM retry), a real
     * alloc failure stays NO_MEM (transient), bad size is FAIL. */
    assert(picco_manga_jpeg_load_err(0, false) == -1);
    assert(picco_manga_jpeg_load_err(-1, false) == -1);
    assert(picco_manga_jpeg_load_err(8L * 1024 * 1024 + 1, false) == 0x106);
    assert(picco_manga_render_unseen(
        picco_manga_jpeg_load_err(8L * 1024 * 1024 + 1, false)));
    assert(picco_manga_jpeg_load_err(1024, false) == 0x101);
    assert(!picco_manga_render_unseen(picco_manga_jpeg_load_err(1024, false)));
    assert(picco_manga_jpeg_load_err(2L * 1024 * 1024, true) == 0);
    assert(picco_manga_jpeg_load_err(3L * 1024 * 1024, false) == 0x106);
    assert(picco_manga_jpeg_load_err(1024, true) == 0);
    /* GIF decode width tiers keep file+scratch feasible. */
    assert(picco_manga_gif_dw(512u * 1024u, 480) == 320);
    assert(picco_manga_gif_dw(1024u * 1024u, 480) == 240);
    assert(picco_manga_gif_dw(1408u * 1024u, 960) == 160);
    assert(picco_manga_gif_dw(PICCO_MANGA_GIF_MAX_BYTES, 480) == 120);
    assert(picco_manga_gif_dw(PICCO_MANGA_GIF_MAX_BYTES + 1u, 480) == 0);
    assert(picco_manga_gif_dw(0, 480) == 0);
    /* Finished gate: landing on the last page (open/seek save
     * before render) must not mark .mread until that page's
     * render actually succeeded -- a lone progressive/corrupt
     * last page placeholders after the save. */
    assert(!picco_manga_finish_ok(43, 44, false, false, -1));
    assert(!picco_manga_finish_ok(43, 44, false, false, 42));
    assert(picco_manga_finish_ok(43, 44, false, false, 43));
    assert(picco_manga_finish_ok(0, 1, false, false, 0));
    assert(!picco_manga_finish_ok(0, 1, false, false, -1));
    assert(!picco_manga_finish_ok(42, 44, false, false, 42));
    assert(!picco_manga_finish_ok(43, 44, true, false, 43));
    assert(!picco_manga_finish_ok(43, 44, false, true, 43));
    assert(!picco_manga_finish_ok(0, 0, false, false, 0));
    /* Async open landing: worker decode persists nothing, so a
     * cancelled prev-chapter open (explicit last page) applies
     * nothing -- no .mpos overwrite, no unseen finish. A landed
     * decoded page is seen (may finish); a landed placeholder
     * saves its place only. */
    assert(picco_manga_open_apply(true, true) == PICCO_MANGA_OPEN_APPLY_NONE);
    assert(picco_manga_open_apply(true, false) == PICCO_MANGA_OPEN_APPLY_NONE);
    assert(picco_manga_open_apply(false, true) == PICCO_MANGA_OPEN_APPLY_SEEN);
    assert(picco_manga_open_apply(false, false) == PICCO_MANGA_OPEN_APPLY_SAVE);
    /* Prefetch PSRAM gate: XIP text+rodata reserve ~4.94 MB of the
     * 8 MB PSRAM, so the heap is only ~2.7 MB and a 1.5 MB gate
     * blocked next-page prefetch in normal reading (every turn
     * decoded serially, 2-3 s). Strip decode transient is <=128 KB
     * incl. the 48 KB slot, so 300 KB free is enough headroom. */
    assert(picco_manga_prefetch_psram_ok(1500000));
    assert(picco_manga_prefetch_psram_ok(300001));
    assert(!picco_manga_prefetch_psram_ok(300000));
    assert(!picco_manga_prefetch_psram_ok(135000));
    /* A turn landing while prefetch still decodes the prev page
     * skipped the spawn (busy), leaving the new next page cold:
     * the finishing task chains a prefetch for the current page. */
    assert(picco_manga_prefetch_chain(5, 6, true, false, true));
    assert(!picco_manga_prefetch_chain(5, 5, true, false, true));
    assert(!picco_manga_prefetch_chain(5, 6, false, false, true));
    assert(!picco_manga_prefetch_chain(5, 6, true, true, true));
    assert(!picco_manga_prefetch_chain(5, -1, true, false, true));
    /* Backed out of the reader: no chain (cross-task thumb free). */
    assert(!picco_manga_prefetch_chain(5, 6, true, false, false));
    /* Stale-prev abort (efficiency 1a): prev decodes only while
     * Harry is still on the spawn page; moved on -> skip prev so
     * the chain starts the new next decode immediately. Next slot
     * always decodes (it is the forward page either way). */
    assert(picco_manga_prefetch_decode_slot(5, 5, true));
    assert(!picco_manga_prefetch_decode_slot(5, 6, true));
    assert(!picco_manga_prefetch_decode_slot(5, 4, true));
    assert(picco_manga_prefetch_decode_slot(5, 5, false));
    assert(picco_manga_prefetch_decode_slot(5, 6, false));
    /* Prefetch publish keys on the generation captured at spawn,
     * not the one current when the task first runs: a task spawned
     * for the old chapter but scheduled after a new chapter bumped
     * the generation must never publish the old chapter's page
     * under the new generation (wrong series' page, marked seen). */
    assert(picco_manga_prefetch_publish_ok(7, 7, true));
    assert(!picco_manga_prefetch_publish_ok(7, 8, true));
    assert(!picco_manga_prefetch_publish_ok(7, 7, false));
    assert(!picco_manga_prefetch_publish_ok(7, 8, false));
    /* Prefetch spawn claim: exactly one task owns the cache slots.
     * The finishing task used to clear busy BEFORE its chain spawn,
     * so a page turn landing in that window spawned a second task;
     * both decoded into the same slots and the UI could copy a
     * slot while the second task rewrote it (torn page, marked
     * seen). The chain now transfers ownership without clearing,
     * and a fresh claim while busy is refused. */
    {
        bool busy = false;
        assert(picco_manga_prefetch_claim(&busy, false));
        assert(busy);
        /* UI turn while the owner still holds busy (incl. its
         * chain window): no second task. */
        assert(!picco_manga_prefetch_claim(&busy, false));
        assert(busy);
        /* Owner chaining: ownership transfers, busy never drops. */
        assert(picco_manga_prefetch_claim(&busy, true));
        assert(busy);
        /* Owner released without chaining: next claim succeeds. */
        busy = false;
        assert(picco_manga_prefetch_claim(&busy, false));
        /* Claiming as owner when nobody holds busy is a bug, not
         * a spawn: refuse rather than run unowned. */
        busy = false;
        assert(!picco_manga_prefetch_claim(&busy, true));
        assert(!busy);
    }
    /* Page-table growth: a pressured first open (128 slots) must
     * not cap every later chapter until reboot; each folder open
     * retries toward the full cap, doubling. */
    assert(picco_manga_cap_grow_target(128, 1024) == 256);
    assert(picco_manga_cap_grow_target(512, 1024) == 1024);
    assert(picco_manga_cap_grow_target(1024, 1024) == 1024);
    assert(picco_manga_cap_grow_target(0, 1024) == 1024);
    assert(picco_manga_cap_grow_target(700, 1024) == 1024);
    /* Save latches only on a landed write: a failed .mpos write
     * must not set preserve_moved (returning to the clamp would
     * overwrite the real saved place), and a failed .mpag write
     * or failed .mread clear must not record the total handled. */
    assert(picco_manga_preserve_moved_after(false, 3, 5, true));
    assert(!picco_manga_preserve_moved_after(false, 3, 5, false));
    assert(!picco_manga_preserve_moved_after(false, 5, 5, true));
    assert(picco_manga_preserve_moved_after(true, 5, 5, false));
    assert(picco_manga_mpag_record_after(true, false));
    assert(!picco_manga_mpag_record_after(false, false));
    assert(!picco_manga_mpag_record_after(true, true));
    /* Loaded-guard: only an unreadable state file blocks the
     * save; valid/absent/corrupt (repair) stay saveable. */
    assert(!picco_state_probe_blocks_save(PICCO_STATE_VALID));
    assert(!picco_state_probe_blocks_save(PICCO_STATE_ABSENT));
    assert(!picco_state_probe_blocks_save(PICCO_STATE_CORRUPT));
    assert(picco_state_probe_blocks_save(PICCO_STATE_UNREADABLE));
    /* Grown chapter, stale .mread: a valid finish below the new
     * total clears; an unreadable marker retries (recording the
     * total handled would strand the stale finish + journal entry
     * in the Read deletion queue with unread pages); absent/
     * corrupt/current-total keep. */
    assert(picco_manga_mread_clear_action(PICCO_STATE_VALID, 44, 50) ==
           PICCO_MANGA_MREAD_CLEAR);
    assert(picco_manga_mread_clear_action(PICCO_STATE_UNREADABLE, 0, 50) ==
           PICCO_MANGA_MREAD_RETRY);
    assert(picco_manga_mread_clear_action(PICCO_STATE_VALID, 50, 50) ==
           PICCO_MANGA_MREAD_KEEP);
    assert(picco_manga_mread_clear_action(PICCO_STATE_VALID, 0, 50) ==
           PICCO_MANGA_MREAD_KEEP);
    assert(picco_manga_mread_clear_action(PICCO_STATE_ABSENT, 0, 50) ==
           PICCO_MANGA_MREAD_KEEP);
    assert(picco_manga_mread_clear_action(PICCO_STATE_CORRUPT, 0, 50) ==
           PICCO_MANGA_MREAD_KEEP);
    /* Journal-only finish: clear needs journal-finished AND .mpag
     * growth proof; either unknown retries; no proof keeps. */
    assert(picco_manga_journal_clear_action(PICCO_STATE_ABSENT,
           PICCO_STATE_VALID, 44, 50, true, false) ==
           PICCO_MANGA_MREAD_CLEAR);
    assert(picco_manga_journal_clear_action(PICCO_STATE_CORRUPT,
           PICCO_STATE_VALID, 44, 50, true, false) ==
           PICCO_MANGA_MREAD_CLEAR);
    assert(picco_manga_journal_clear_action(PICCO_STATE_ABSENT,
           PICCO_STATE_VALID, 50, 50, true, false) ==
           PICCO_MANGA_MREAD_KEEP);   /* paging back, no growth */
    assert(picco_manga_journal_clear_action(PICCO_STATE_ABSENT,
           PICCO_STATE_VALID, 0, 50, true, false) ==
           PICCO_MANGA_MREAD_KEEP);
    assert(picco_manga_journal_clear_action(PICCO_STATE_ABSENT,
           PICCO_STATE_ABSENT, 0, 50, true, false) ==
           PICCO_MANGA_MREAD_KEEP);   /* no growth proof on disk */
    assert(picco_manga_journal_clear_action(PICCO_STATE_ABSENT,
           PICCO_STATE_VALID, 44, 50, false, false) ==
           PICCO_MANGA_MREAD_KEEP);   /* grew, never finished */
    assert(picco_manga_journal_clear_action(PICCO_STATE_ABSENT,
           PICCO_STATE_VALID, 44, 50, false, true) ==
           PICCO_MANGA_MREAD_RETRY);  /* journal unreadable */
    assert(picco_manga_journal_clear_action(PICCO_STATE_ABSENT,
           PICCO_STATE_UNREADABLE, 0, 50, true, false) ==
           PICCO_MANGA_MREAD_RETRY);  /* growth proof unreadable */
    assert(picco_manga_journal_clear_action(PICCO_STATE_ABSENT,
           PICCO_STATE_UNREADABLE, 0, 50, false, false) ==
           PICCO_MANGA_MREAD_KEEP);
    assert(picco_manga_journal_clear_action(PICCO_STATE_VALID,
           PICCO_STATE_VALID, 44, 50, true, false) ==
           PICCO_MANGA_MREAD_KEEP);   /* marker case, not this one */
    assert(picco_manga_journal_clear_action(PICCO_STATE_UNREADABLE,
           PICCO_STATE_VALID, 44, 50, true, false) ==
           PICCO_MANGA_MREAD_KEEP);
    /* Endcard up + side-key turn: next = next chapter now,
     * prev = dismiss card (and its auto-next countdown) and
     * turn back to re-read; no card = ordinary turn. */
    assert(picco_endcard_turn_action(true, 1) ==
           PICCO_ENDCARD_TURN_NEXT);
    assert(picco_endcard_turn_action(true, -1) ==
           PICCO_ENDCARD_TURN_DISMISS);
    assert(picco_endcard_turn_action(false, 1) ==
           PICCO_ENDCARD_TURN_NONE);
    assert(picco_endcard_turn_action(false, -1) ==
           PICCO_ENDCARD_TURN_NONE);
    assert(picco_endcard_turn_action(true, 0) ==
           PICCO_ENDCARD_TURN_NONE);
    puts("manga_seek ok");
    return 0;
}
