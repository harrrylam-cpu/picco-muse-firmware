/* Pure OTA validation helpers (host-tested, see tests/test_picco_update.c). */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* Install failure keeps the offered build when nothing is wrong
 * with it: battery/USB/slot refusals and transient OOM.
 * esp_err literals: INVALID_STATE 0x103, NOT_SUPPORTED 0x106,
 * NO_MEM 0x101. */
static inline bool picco_update_offer_kept(int err)
{
    return err == 0x103 || err == 0x106 || err == 0x101;
}

/* Strict owner/repo: interpolated into download URLs, so no truncation,
 * spaces, extra slashes or dot segments. cap includes the NUL. */
static inline bool picco_update_repo_ok(const char *owner_repo, size_t cap)
{
    if (!owner_repo || !owner_repo[0] || strlen(owner_repo) >= cap) return false;
    const char *slash = strchr(owner_repo, '/');
    if (!slash || slash == owner_repo || !slash[1] || strchr(slash + 1, '/') ||
        strstr(owner_repo, ".."))
        return false;
    /* "." components are path segments, not names: "./repo" and
     * "owner/." would walk the download URL somewhere else. */
    if ((slash - owner_repo == 1 && owner_repo[0] == '.') ||
        (slash[1] == '.' && !slash[2]))
        return false;
    for (const char *c = owner_repo; *c; ++c) {
        char ch = *c;
        bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
                  ch == '.' || ch == '/';
        if (!ok) return false;
    }
    return true;
}

/* A build version as CI names it ("2026-12-19-049+751e9ae", old
 * ".<sha7>", PC "+g<sha>"): no spaces/controls/slashes to poison the
 * Updates page, the pin record or a same-build comparison. */
static inline bool picco_update_version_ok(const char *version, size_t cap)
{
    if (!version || !version[0] || strlen(version) >= cap) return false;
    for (const char *c = version; *c; ++c) {
        char ch = *c;
        bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
                  ch == '.' || ch == '+';
        if (!ok) return false;
    }
    return true;
}

/* Parse store/pin.txt's first line into out (cap includes the NUL);
 * false only when the line is overlong (a truncated pin could
 * same_build-match by sha). Spaces/tabs are dropped as before, and
 * so are the invisible marks a Windows editor or a copy-paste
 * carries: a UTF-8 BOM, NBSP and the other Unicode blanks, word
 * joiner/ZWSP/ZWNJ/ZWJ, bidi marks/embeddings/isolates, U+1680,
 * U+180E, soft hyphen, C0/DEL/C1 controls, and the invisible
 * operators/selectors (U+2061-U+2064, deprecated U+206A-U+206F,
 * Arabic mark U+061C, variation selectors U+FE00-U+FE0F,
 * interlinear anchors U+FFF9-U+FFFB). A BOM'd pin
 * used to same_build-match by sha yet fail version_ok inside
 * set_pin, so it was silently dropped and auto-update ran straight
 * past the pin; a BOM/NBSP "latest" never unpinned either. Other
 * bytes pass through, so a genuinely malformed pin still fails
 * version_ok and is ignored. */
static inline bool picco_update_pin_parse(const char *body, char *out, size_t cap)
{
    if (!body || !out || cap == 0) return false;
    size_t k = 0;
    out[0] = '\0';
    const unsigned char *c = (const unsigned char *)body;
    for (; *c && *c != '\n' && *c != '\r'; ++c) {
        if (*c == ' ' || *c == '\t' || *c < 0x20 || *c == 0x7f) continue;
        if (c[0] == 0xc2 && c[1] >= 0x80 && c[1] <= 0xbf &&
            (c[1] <= 0x9f || c[1] == 0xa0 || c[1] == 0xad)) {
            c++;   /* C1 control, NBSP, soft hyphen */
            continue;
        }
        if (c[0] == 0xe2 && c[1] == 0x80 &&
            ((c[2] >= 0x80 && c[2] <= 0x8f) || c[2] == 0xa8 ||
             c[2] == 0xa9 || (c[2] >= 0xaa && c[2] <= 0xae) ||
             c[2] == 0xaf)) {
            c += 2;   /* U+2000-U+200F blanks/ZWSP/ZWNJ/ZWJ/LRM/RLM,
                         U+2028/U+2029 LS/PS, U+202A-U+202E bidi,
                         U+202F narrow NBSP */
            continue;
        }
        if (c[0] == 0xe2 && c[1] == 0x81 &&
            (c[2] == 0x9f || c[2] == 0xa0 ||
             (c[2] >= 0xa1 && c[2] <= 0xa4) ||
             (c[2] >= 0xa6 && c[2] <= 0xa9) ||
             (c[2] >= 0xaa && c[2] <= 0xaf))) {
            c += 2;   /* U+205F blank, U+2060 word joiner,
                         U+2061-U+2064 invisible operators,
                         U+2066-U+2069 bidi isolates,
                         U+206A-U+206F deprecated format controls */
            continue;
        }
        if (c[0] == 0xd8 && c[1] == 0x9c) {
            c++;      /* U+061C Arabic letter mark */
            continue;
        }
        if ((c[0] == 0xef && c[1] == 0xb8 &&
             c[2] >= 0x80 && c[2] <= 0x8f) ||
            (c[0] == 0xef && c[1] == 0xbf &&
             c[2] >= 0xb9 && c[2] <= 0xbb)) {
            c += 2;   /* U+FE00-U+FE0F variation selectors,
                         U+FFF9-U+FFFB interlinear anchors */
            continue;
        }
        if ((c[0] == 0xe1 && c[1] == 0x9a && c[2] == 0x80) ||
            (c[0] == 0xe1 && c[1] == 0xa0 && c[2] == 0x8e)) {
            c += 2;   /* U+1680 blank, U+180E */
            continue;
        }
        if ((c[0] == 0xe3 && c[1] == 0x80 && c[2] == 0x80) ||
            (c[0] == 0xef && c[1] == 0xbb && c[2] == 0xbf)) {
            c += 2;   /* U+3000 blank, U+FEFF BOM */
            continue;
        }
        if (k + 1 >= cap) return false;   /* overlong: reject whole */
        out[k++] = (char)*c;
        out[k] = '\0';
    }
    return true;
}

/* Same build? Date-time versions end in "+<sha7>", old CI in
 * ".<sha7>", builds from a PC in "+g<sha>". */
static inline bool picco_update_same_build(const char *latest, const char *running)
{
    if (!latest || !running || !latest[0] || !running[0]) return false;
    if (strcmp(latest, running) == 0) return true;
    const char *plus = strchr(latest, '+');
    if (plus && strlen(plus + 1) >= 7) {
        /* Strip the PC "g" before truncating: "+g<sha7>" capped at 7
         * first left only 6 hex chars, so a different build sharing
         * those 6 (differing in the last sha digit) matched as the
         * same build -- update skipped, descriptor check passed. */
        const char *suffix = plus + 1;
        if (suffix[0] == 'g') suffix++;
        /* The 7 must be hex, not 6 hex behind the "g": "+g<6hex>"
         * matched any build sharing those 6, the same hole the
         * strip above closed for "+g<sha7>". */
        if (strlen(suffix) < 7) return false;
        char sha7[8];
        size_t n = strlen(suffix);
        if (n > 7) n = 7;
        memcpy(sha7, suffix, n);
        sha7[n] = '\0';
        for (const char *c = sha7; *c; ++c) {
            bool hex = (*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f') ||
                       (*c >= 'A' && *c <= 'F');
            if (!hex) return false;   /* not a sha suffix: exact match only */
        }
        return sha7[0] && strstr(running, sha7) != NULL;
    }
    const char *dot = strrchr(latest, '.');
    if (dot && strlen(dot + 1) >= 7) {
        char sha7[8];
        memcpy(sha7, dot + 1, 7);
        sha7[7] = '\0';
        for (int i = 0; i < 7; ++i) {
            char ch = sha7[i];
            bool hex = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
                       (ch >= 'A' && ch <= 'F');
            if (!hex) return false;
        }
        return strstr(running, sha7) != NULL;
    }
    return false;
}

/* A build that failed its trial boots and was rolled back from
 * must not be offered/auto-installed again while it is still
 * latest: the quiet wake would reinstall the crash-looping build,
 * roll back, and repeat until a newer build publishes. Only that
 * exact build is held (a newer latest passes, and the caller
 * clears the record then); manual install-by-version/pin is the
 * deliberate way back onto it. "?" is the unreadable-record
 * sentinel (cf. pin): hold any non-running latest rather than
 * risk the loop, manual install still works. */
static inline bool picco_update_failed_blocks(const char *failed,
                                              const char *latest,
                                              const char *running)
{
    if (!failed || !failed[0] || !latest || !latest[0]) return false;
    if (picco_update_same_build(latest, running)) return false;
    if (strcmp(failed, "?") == 0) return true;
    return picco_update_same_build(latest, failed);
}

/* The flashed image's own descriptor must name the build the
 * manifest promised, from our project. The SHA proves the bytes are
 * the manifest's bytes; only the descriptor proves those bytes are
 * that build. A mismatch switched to anyway reboots into a build
 * that still sees the same update and reinstalls it hourly, and a
 * foreign image must never become the boot slot. Fail closed on
 * anything unnamed. */
static inline bool picco_update_desc_ok(const char *expected_version,
                                        const char *desc_version,
                                        const char *desc_project,
                                        const char *my_project)
{
    if (!expected_version || !expected_version[0]) return false;
    if (!desc_version || !picco_update_version_ok(desc_version, 40))
        return false;
    if (!desc_project || !desc_project[0] || !my_project || !my_project[0])
        return false;
    if (strcmp(desc_project, my_project) != 0) return false;
    return picco_update_same_build(expected_version, desc_version);
}

/* Never flash on a nearly-flat battery. Powered always passes; a
 * truly unknown gauge (no plausible mV) never blocks OTA. But no
 * pct is not proof of charge: a plausible voltage must clear the
 * floor for the gate (LiPo light load, cf. sleep policy's
 * 3780 mV ~= 50%): ~3700 mV for the 30% install gate, ~3550 mV
 * for the 10% pre-switch/revert gate. And a plausible voltage
 * under 3500 mV is nearly flat whatever pct claims - voltage
 * wins, same as the sleep policy's sagging-gauge rule. */
static inline bool picco_update_battery_blocks(bool powered, int pct, int mv, int min_pct)
{
    if (powered) return false;
    if (mv < 3000 || mv > 4400) return false;   /* gauge unknown/bogus */
    if (mv < 3500) return true;                 /* nearly flat, any pct */
    if (pct >= 0) return pct < min_pct;
    return mv < (min_pct >= 30 ? 3700 : 3550);
}

/* Updates page version list: rows 0-2 are check/revert/pin, then up
 * to 5 version rows, or 4 + an Older/Newer pager row when more than
 * 5 builds are listed. Render and the tap handler must agree on
 * where the pager sits: the handler once assumed row 7, but on the
 * second page of a 6- or 7-build list (a rejected/deduped manifest
 * entry drops the count below the usual 8) the pager renders at
 * row 5/6, so tapping "Newer versions" fell into the install branch
 * and dead-ended with "Can't install that version". */
static inline int picco_update_version_rows_shown(int count, int off)
{
    if (count <= 0 || off < 0 || off >= count) return 0;
    int shown = count - off;
    if (count > 5 && shown > 4) shown = 4;
    return shown;
}

/* Row index of the Older/Newer pager, or -1 when there is none. */
static inline int picco_update_version_pager_row(int count, int off)
{
    if (count <= 5) return -1;
    return 3 + picco_update_version_rows_shown(count, off);
}

/* Updates version-row activation -> versions[] index to install, or
 * -1 for the pager, a row past the ones shown, a stale offset, and
 * the running build (running_idx, -1 when unknown). That row renders
 * disabled, but side+Power Select reaches disabled rows: installing
 * it pinned Harry to the current build, downloaded and rebooted
 * into the same build, and held auto-update -- the trap
 * prev_slot_probe already refuses for a same-build revert. */
static inline int picco_update_version_row_install_idx(int count, int off,
                                                       int row, int running_idx)
{
    if (row < 3 || row == picco_update_version_pager_row(count, off))
        return -1;
    if (row - 3 >= picco_update_version_rows_shown(count, off)) return -1;
    int idx = off + row - 3;
    return idx == running_idx ? -1 : idx;
}

/* A manifest download URL: exactly our GitHub host over https, no
 * spaces/controls/backslashes/quotes to confuse the HTTP client or
 * smuggle a second request line, and no query/fragment - a release
 * asset URL needs neither, and both can redirect what is fetched
 * away from the path the manifest names. Dot segments walk the
 * path the same way (".../picco-latest/../../other/repo/x.bin"
 * normalizes off the named release), and percent-encoding only
 * smuggles them back in ("%2e%2e", "%2f") - CI asset URLs are
 * plain owner/repo/tag/file, so reject empty/dot segments and '%'
 * outright. cap includes the NUL. */
static inline bool picco_update_url_ok(const char *url, size_t cap)
{
    if (!url || strlen(url) >= cap) return false;
    if (strncmp(url, "https://github.com/", 19) != 0 || !url[19]) return false;
    for (const char *c = url; *c; ++c) {
        unsigned char ch = (unsigned char)*c;
        if (ch <= ' ' || ch == 0x7f || ch == '\\' || ch == '"' || ch == '<' ||
            ch == '>' || ch == '?' || ch == '#' || ch == '%')
            return false;
    }
    const char *seg = url + 19;
    for (;;) {
        const char *slash = strchr(seg, '/');
        size_t len = slash ? (size_t)(slash - seg) : strlen(seg);
        if (len == 0) return false;                    /* "//" or trailing "/" */
        if (len == 1 && seg[0] == '.') return false;
        if (len == 2 && seg[0] == '.' && seg[1] == '.') return false;
        if (!slash) return true;
        seg = slash + 1;
    }
}
