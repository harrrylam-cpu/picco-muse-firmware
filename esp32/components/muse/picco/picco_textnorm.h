/*
 * BOOX Picco — book-text normalization (no tofu boxes).
 *
 * The reader's Montserrat subset covers ASCII, most of Latin-1/
 * Extended-A/B and Cyrillic, bullet, book punctuation and arrows
 * (tools/muse/gen_eink_fonts.sh; renderable() matches its real cmap);
 * the Unifont fallback covers CJK ranges only. Everything else in a
 * book — curly quotes, em dashes, the euro sign, Greek, emoji,
 * combining accents, Windows-1252 bytes in .txt/PDF text — drew as a
 * missing-glyph box. This module rewrites such codepoints to a
 * renderable equivalent (smart punctuation to ASCII, Greek
 * transliterated, unsupported scripts to a collapsed '?', emoji and
 * combining marks dropped) and passes renderable text through
 * unchanged, CJK included for the Unifont fallback.
 *
 * Pure C, no ESP-IDF: host-tested in tests/test_picco_textnorm.c.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Replacement for one codepoint, as UTF-8 in out (cap >= 8 is enough
 * for every mapping). Returns the byte count, 0 when the codepoint is
 * dropped. Renderable codepoints are returned unchanged. */
size_t picco_textnorm_cp(uint32_t cp, char *out, size_t cap);

/* Decode one character from in[0..len): valid UTF-8 as itself; an
 * invalid high byte as Windows-1252/Latin-1 (old .txt books and PDF
 * WinAnsi text carry curly quotes as single bytes 0x93/0x94).
 * Returns bytes consumed (>= 1 when len > 0), sets *cp. */
size_t picco_textnorm_decode(const char *in, size_t len, uint32_t *cp);

/* Exact output length of normalizing in[0..len), excluding the NUL.
 * Lets the reader allocate precisely instead of guessing expansion. */
size_t picco_textnorm_len(const char *in, size_t len);

/* Normalize in[0..len) into out[0..cap), NUL-terminated when cap > 0.
 * Runs of unsupported-script codepoints collapse to one '?'.
 * Returns the byte count written, excluding the NUL; output is
 * truncated (never split mid-sequence) when cap is too small. */
size_t picco_textnorm_utf8(const char *in, size_t len, char *out, size_t cap);

/* True when normalizing would change anything (reader fast path:
 * untouched books keep their exact saved offsets). */
int picco_textnorm_needed(const char *in, size_t len);

/* Plain-text books saved as UTF-16 (Windows Notepad "Unicode",
 * many CJK .txt novels) carry a byte-order mark. Parsed as bytes,
 * the BOM drew as junk and every non-ASCII character garbled.
 * Returns 1 for a UTF-16LE BOM, -1 for UTF-16BE, 0 otherwise
 * (no BOM, no guess: a BOM-less file stays on the byte path). */
int picco_textnorm_utf16_bom(const char *in, size_t len);

/* Exact UTF-8 length of transcoding a BOM-marked UTF-16 buffer
 * (BOM excluded), or 0 when there is no UTF-16 BOM. */
size_t picco_textnorm_utf16_len(const char *in, size_t len);

/* Transcode BOM-marked UTF-16 to UTF-8 in out[0..cap),
 * NUL-terminated when cap > 0, never split mid-sequence.
 * Lone surrogates become '?', embedded NULs drop, a trailing
 * odd byte (window cut mid-unit) is ignored. Returns bytes
 * written, 0 when there is no UTF-16 BOM. The result still
 * wants picco_textnorm_utf8 for glyph normalization. */
size_t picco_textnorm_utf16_utf8(const char *in, size_t len,
                                 char *out, size_t cap);

#ifdef __cplusplus
}
#endif
