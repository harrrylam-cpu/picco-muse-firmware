/* Host tests: OTA validation helpers.
 * cc -Wall -Wextra -Werror test_picco_update.c */
#include <assert.h>
#include <stdio.h>
#include "../picco_update_parse.h"

int main(void)
{
    assert(picco_update_repo_ok("harrrylam-cpu/picco-muse-firmware", 96));
    assert(!picco_update_repo_ok("", 96));
    assert(!picco_update_repo_ok("noslash", 96));
    assert(!picco_update_repo_ok("/repo", 96));
    assert(!picco_update_repo_ok("owner/", 96));
    assert(!picco_update_repo_ok("owner/repo/extra", 96));
    assert(!picco_update_repo_ok("owner/../repo", 96));
    assert(!picco_update_repo_ok("owner/re po", 96));
    assert(!picco_update_repo_ok("owner/repo?x=1", 96));
    assert(!picco_update_repo_ok("./repo", 96));
    assert(!picco_update_repo_ok("owner/.", 96));
    assert(picco_update_repo_ok("owner/.github", 96));
    assert(!picco_update_repo_ok("owner/repo", 10));   /* would truncate */

    assert(picco_update_version_ok("2026-12-19-049+751e9ae", 40));
    assert(picco_update_version_ok("2026-12-19-049+g751e9ae", 40));
    assert(!picco_update_version_ok("", 40));
    assert(!picco_update_version_ok("?", 40));          /* pin sentinel */
    assert(!picco_update_version_ok("2026-12-19 049", 40));
    assert(!picco_update_version_ok("a/b", 40));
    assert(!picco_update_version_ok("a\nb", 40));
    assert(!picco_update_version_ok("2026-12-19-049+751e9ae", 10));

    assert(picco_update_same_build("2026-12-19-049+751e9ae",
                                   "2026-12-19-049+751e9ae"));
    assert(picco_update_same_build("2026-12-19-049+751e9ae",
                                   "751e9ae-dirty"));
    /* "+g" plus only 6 hex is not a sha7: it must not match a
     * build that merely shares those 6 (plain "+<6hex>" already
     * fails the length gate; the g form must too). */
    assert(!picco_update_same_build("2026-12-19-049+g751e9a",
                                    "2026-12-19-050+751e9af"));
    assert(!picco_update_desc_ok("2026-12-19-049+g751e9a",
                                 "2026-12-19-050+751e9af",
                                 "muse", "muse"));
    /* "+g<sha7>" must compare all 7 hex chars: a build differing
     * only in the last sha digit is a different build. */
    assert(picco_update_same_build("2026-12-19-049+g751e9ae",
                                   "2026-12-19-049+751e9ae"));
    assert(!picco_update_same_build("2026-12-19-049+g751e9ae",
                                    "2026-12-19-050+751e9af"));
    assert(!picco_update_desc_ok("2026-12-19-049+g751e9ae",
                                 "2026-12-19-050+751e9af",
                                 "muse", "muse"));
    assert(picco_update_same_build("1.0.751e9ae", "751e9ae"));
    assert(!picco_update_same_build("2026-12-19-049+751e9ae",
                                    "2026-12-19-050+abcdef0"));
    /* Non-hex suffix is not a sha: substring must not match. */
    assert(!picco_update_same_build("2026-12-19-049+release",
                                    "release-build"));
    assert(!picco_update_same_build("", "x"));
    assert(!picco_update_same_build("x", ""));
    assert(!picco_update_same_build(NULL, "x"));

    assert(picco_update_url_ok("https://github.com/o/r/releases/download/picco-latest/picco-firmware.bin", 256));
    assert(!picco_update_url_ok("http://github.com/o/r/x.bin", 256));
    assert(!picco_update_url_ok("https://github.com.evil.example/x.bin", 256));
    assert(!picco_update_url_ok("https://github.com/", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/x y.bin", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/x\\y.bin", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/x\ny.bin", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/x.bin?dl=1", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/x.bin#frag", 256));
    assert(!picco_update_url_ok(NULL, 256));
    assert(!picco_update_url_ok("https://github.com/o/r/x.bin", 10));
    /* Dot segments normalize off the named release onto another
     * repo's asset; percent-encoding smuggles them back in. CI
     * asset URLs are plain owner/repo/tag/file, dots only inside
     * the file name. */
    assert(picco_update_url_ok("https://github.com/o/r/releases/download/picco-latest/picco-firmware-abc1234.bin", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/releases/download/picco-latest/../../other/repo/x.bin", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/./x.bin", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/x.bin/..", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/%2e%2e/%2e%2e/other/x.bin", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/x%2fy.bin", 256));
    assert(!picco_update_url_ok("https://github.com/o/r//x.bin", 256));
    assert(!picco_update_url_ok("https://github.com/o/r/x.bin/", 256));

    assert(picco_update_offer_kept(0x101));   /* transient OOM keeps offer */
    assert(picco_update_offer_kept(0x103));
    assert(!picco_update_offer_kept(-1));
    assert(picco_update_battery_blocks(false, 29, 3600, 30));
    assert(!picco_update_battery_blocks(false, 30, 3600, 30));
    assert(!picco_update_battery_blocks(true, 5, 3400, 30));    /* powered */
    assert(!picco_update_battery_blocks(false, -1, 0, 30));     /* unknown */
    assert(!picco_update_battery_blocks(false, 5, 2222, 30));   /* bogus mV */
    assert(picco_update_battery_blocks(false, 9, 3400, 10));    /* pre-switch */
    assert(picco_update_battery_blocks(false, 10, 3400, 10)); /* 3.4 V: voltage wins */
    assert(!picco_update_battery_blocks(false, 10, 3600, 10));
    /* No pct: a plausible voltage must still prove charge. 3.3 V
     * unplugged is nearly flat whatever the gauge failed to say;
     * flashing there is the brownout the gate exists to prevent.
     * Truly unknown gauge (no plausible mV) still passes. */
    assert(picco_update_battery_blocks(false, -1, 3300, 30));
    assert(picco_update_battery_blocks(false, -1, 3699, 30));
    assert(!picco_update_battery_blocks(false, -1, 3700, 30));
    assert(picco_update_battery_blocks(false, -1, 3549, 10));
    assert(!picco_update_battery_blocks(false, -1, 3550, 10));
    assert(!picco_update_battery_blocks(false, -1, 2999, 30));  /* unknown */
    assert(!picco_update_battery_blocks(false, -1, 9999, 30));  /* bogus mV */
    assert(!picco_update_battery_blocks(true, -1, 3300, 30));   /* powered */
    /* Pct claims plenty but voltage is nearly flat: voltage wins,
     * same as the sleep policy's sagging-gauge rule. */
    assert(picco_update_battery_blocks(false, 90, 3400, 30));
    assert(!picco_update_battery_blocks(false, 90, 3900, 30));

    /* Downloaded image descriptor must be the build the manifest
     * named, from our own project: a manifest/binary mismatch would
     * otherwise install, reboot, still see an update, and reinstall
     * hourly; a foreign image must never be switched to. */
    assert(picco_update_desc_ok("2026-12-22-1155+027c03d",
                                "2026-12-22-1155+027c03d",
                                "muse", "muse"));
    assert(!picco_update_desc_ok("2026-12-22-1155+027c03d",
                                 "2026-12-22-1028+8a2c660",
                                 "muse", "muse"));      /* wrong build */
    assert(!picco_update_desc_ok("2026-12-22-1155+027c03d",
                                 "2026-12-22-1155+027c03d",
                                 "other", "muse"));     /* foreign image */
    assert(!picco_update_desc_ok("2026-12-22-1155+027c03d",
                                 "2026-12-22-1155+027c03d",
                                 "", "muse"));          /* empty project */
    assert(!picco_update_desc_ok("", "2026-12-22-1155+027c03d",
                                 "muse", "muse"));      /* no target named */
    assert(!picco_update_desc_ok("2026-12-22-1155+027c03d", "",
                                 "muse", "muse"));
    assert(!picco_update_desc_ok(NULL, "2026-12-22-1155+027c03d",
                                 "muse", "muse"));
    assert(!picco_update_desc_ok("2026-12-22-1155+027c03d",
                                 "2026-12-22-1155+027c03d",
                                 NULL, "muse"));

    /* Version-list paging: render and tap handler share these, so
     * the Older/Newer row the panel draws is the row that pages.
     * Second page of a 6/7-build list puts the pager at row 5/6,
     * not 7 -- assuming 7 dead-ended "Newer versions". */
    assert(picco_update_version_rows_shown(0, 0) == 0);
    assert(picco_update_version_pager_row(0, 0) == -1);
    assert(picco_update_version_rows_shown(5, 0) == 5);
    assert(picco_update_version_pager_row(5, 0) == -1);
    assert(picco_update_version_rows_shown(6, 0) == 4);
    assert(picco_update_version_pager_row(6, 0) == 7);
    assert(picco_update_version_rows_shown(6, 4) == 2);
    assert(picco_update_version_pager_row(6, 4) == 5);
    assert(picco_update_version_rows_shown(7, 4) == 3);
    assert(picco_update_version_pager_row(7, 4) == 6);
    assert(picco_update_version_rows_shown(8, 0) == 4);
    assert(picco_update_version_pager_row(8, 0) == 7);
    assert(picco_update_version_rows_shown(8, 4) == 4);
    assert(picco_update_version_pager_row(8, 4) == 7);
    assert(picco_update_version_rows_shown(8, 8) == 0);   /* stale off */
    assert(picco_update_version_rows_shown(3, -1) == 0);

    /* Version-row activation -> install index, or -1. The running
     * build's row renders disabled, but side+Power Select reaches
     * disabled rows (focus cycles 0-7): activating it pinned Harry
     * to the current build, downloaded and rebooted into the same
     * build, and held auto-update -- the same trap prev_slot_probe
     * refuses for a same-build revert. Pager/beyond-shown/stale
     * rows install nothing either. */
    assert(picco_update_version_row_install_idx(8, 0, 3, 0) == -1);
    assert(picco_update_version_row_install_idx(8, 0, 4, 0) == 1);
    assert(picco_update_version_row_install_idx(8, 4, 3, 0) == 4);
    assert(picco_update_version_row_install_idx(8, 4, 6, 7) == -1);
    assert(picco_update_version_row_install_idx(8, 0, 7, -1) == -1);
    assert(picco_update_version_row_install_idx(6, 4, 5, -1) == -1);
    assert(picco_update_version_row_install_idx(6, 4, 6, -1) == -1);
    assert(picco_update_version_row_install_idx(5, 0, 7, -1) == 4);
    assert(picco_update_version_row_install_idx(5, 0, 2, -1) == -1);
    assert(picco_update_version_row_install_idx(8, 8, 3, -1) == -1);
    assert(picco_update_version_row_install_idx(0, 0, 3, -1) == -1);

    /* Remote pin file: a BOM/NBSP/invisible mark from a Windows
     * editor or copy-paste must not silently drop the pin (it
     * same_build-matched by sha, then failed version_ok inside
     * set_pin) or block the "latest" unpin. Overlong still rejects
     * whole; genuinely malformed bytes still fail version_ok. */
    {
        char want[40];
        assert(picco_update_pin_parse("2026-12-26-029+26d728a\n", want, sizeof(want)));
        assert(strcmp(want, "2026-12-26-029+26d728a") == 0);
        assert(picco_update_pin_parse("\xef\xbb\xbf" "2026-12-26-029+26d728a\r\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "2026-12-26-029+26d728a") == 0);
        assert(picco_update_version_ok(want, sizeof(want)));
        assert(picco_update_pin_parse("\xef\xbb\xbf" "latest\n", want, sizeof(want)));
        assert(strcmp(want, "latest") == 0);
        assert(picco_update_pin_parse("\xc2\xa0" "latest\xe2\x80\x8b\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "latest") == 0);
        assert(picco_update_pin_parse(" 2026-12-26-029 + 26d728a \nsecond",
                                      want, sizeof(want)));
        assert(strcmp(want, "2026-12-26-029+26d728a") == 0);
        assert(picco_update_pin_parse("\n", want, sizeof(want)) && !want[0]);
        assert(!picco_update_pin_parse("2026-12-26-029+26d728a-extra-long-tail-here",
                                       want, sizeof(want)));
        assert(picco_update_pin_parse("a/b+26d728a\n", want, sizeof(want)));
        assert(!picco_update_version_ok(want, sizeof(want)));
        /* Bidi marks/embeddings/isolates, ZWNJ, U+1680 and U+180E
         * ride along on copy-paste the same way: an LRM'd pin
         * failed version_ok and was dropped, a bidi-wrapped
         * "latest" never unpinned. */
        assert(picco_update_pin_parse("\xe2\x80\x8e" "2026-12-26-029+26d728a\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "2026-12-26-029+26d728a") == 0);
        assert(picco_update_version_ok(want, sizeof(want)));
        assert(picco_update_pin_parse("\xe2\x80\xaa" "latest" "\xe2\x80\xac\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "latest") == 0);
        assert(picco_update_pin_parse("\xe1\x9a\x80\xe2\x81\xa6" "latest"
                                      "\xe2\x81\xa9\xe1\xa0\x8e\xe2\x80\x8c\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "latest") == 0);
        /* LS/PS (U+2028/U+2029) were the gap in the U+2000 block:
         * copy-paste carries them like the other separators, and
         * they neither end the pin line nor drop out, so an LS'd
         * pin failed version_ok and was silently dropped while a
         * PS'd "latest" never unpinned. */
        assert(picco_update_pin_parse("\xe2\x80\xa8" "2026-12-26-029+26d728a"
                                      "\xe2\x80\xa9\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "2026-12-26-029+26d728a") == 0);
        assert(picco_update_version_ok(want, sizeof(want)));
        assert(picco_update_pin_parse("latest\xe2\x80\xa8\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "latest") == 0);
        /* Invisible operators/selectors lagged the other surfaces:
         * U+2061-U+2064, deprecated U+206A-U+206F, Arabic mark
         * U+061C, variation selectors U+FE00-U+FE0F and interlinear
         * anchors U+FFF9-U+FFFB inside a pin failed version_ok and
         * were silently dropped, and inside "latest" never
         * unpinned. */
        assert(picco_update_pin_parse("2026-12-26-029+26d\xe2\x81\xa1" "728a\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "2026-12-26-029+26d728a") == 0);
        assert(picco_update_version_ok(want, sizeof(want)));
        assert(picco_update_pin_parse("\xe2\x81\xaa\xd8\x9c" "latest"
                                      "\xef\xb8\x80\xef\xbf\xb9\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "latest") == 0);
        assert(picco_update_pin_parse("lat\xe2\x81\xa2\xe2\x81\xaf" "est"
                                      "\xef\xb8\x8f\xef\xbf\xbb\n",
                                      want, sizeof(want)));
        assert(strcmp(want, "latest") == 0);
    }

    /* Automatic trial rollback records the failed build: the next
     * check must not offer/auto-install that exact latest again
     * (rollback/reinstall loop), but a newer latest, the running
     * build, and no record all pass. "?" = unreadable record:
     * hold like the pin sentinel. */
    assert(picco_update_failed_blocks("2026-12-28-312+cd0c906",
                                      "2026-12-28-312+cd0c906",
                                      "2026-12-28-241+d4cf5db"));
    assert(!picco_update_failed_blocks("2026-12-28-312+cd0c906",
                                       "2026-12-28-400+abcdef0",
                                       "2026-12-28-241+d4cf5db"));
    assert(!picco_update_failed_blocks("2026-12-28-312+cd0c906",
                                       "2026-12-28-312+cd0c906",
                                       "2026-12-28-312+cd0c906"));
    assert(!picco_update_failed_blocks("", "2026-12-28-312+cd0c906",
                                       "2026-12-28-241+d4cf5db"));
    assert(!picco_update_failed_blocks(NULL, "2026-12-28-312+cd0c906",
                                       "2026-12-28-241+d4cf5db"));
    assert(picco_update_failed_blocks("?", "2026-12-28-312+cd0c906",
                                      "2026-12-28-241+d4cf5db"));
    assert(!picco_update_failed_blocks("?", "2026-12-28-312+cd0c906",
                                       "2026-12-28-312+cd0c906"));
    /* Same build under a different date string is still exact. */
    assert(picco_update_failed_blocks("2026-12-28-312+cd0c906",
                                      "2026-12-28-999+cd0c906",
                                      "2026-12-28-241+d4cf5db"));
    assert(!picco_update_failed_blocks("2026-12-28-312+cd0c906", NULL,
                                       "2026-12-28-241+d4cf5db"));
    assert(!picco_update_failed_blocks("2026-12-28-312+cd0c906", "",
                                       "2026-12-28-241+d4cf5db"));

    puts("update ok");
    return 0;
}
