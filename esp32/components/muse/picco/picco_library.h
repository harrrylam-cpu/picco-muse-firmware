/*
 * BOOX Picco — library name parsing for the unified library index
 * (approved queue item 1, slice 1a). Pure C, no allocation, no ESP-IDF
 * dependencies, so it is host-testable (picco/tests/test_picco_library.c)
 * and safe to run over thousands of manifest entries at index-build time.
 *
 * This slice ships dark: nothing in the UI reads the parser yet. The index
 * storage/query slices build on these records; browsing keeps using the
 * old list path until the index flip proves out.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Caller hint: which shelf the item came from. Disambiguates bare trailing
 * numbers ("Series 001" is a chapter on the manga shelf, part of the title
 * on the books shelf) and "Author - Title" splits. */
typedef enum {
    PICCO_LIB_KIND_UNKNOWN = 0,
    PICCO_LIB_KIND_MANGA,
    PICCO_LIB_KIND_BOOK,
} picco_lib_kind_t;

#define PICCO_LIB_F_HAS_SERIES  (1u << 0)
#define PICCO_LIB_F_HAS_VOL     (1u << 1)
#define PICCO_LIB_F_HAS_CHAPTER (1u << 2)
#define PICCO_LIB_F_SPECIAL     (1u << 3) /* Extra/Omake/Special: sorts last */
#define PICCO_LIB_F_LANG_EN     (1u << 4) /* an explicit (en) tag was present */

/* Specials sort after every real chapter: chapter_x100 gets this added. */
#define PICCO_LIB_SPECIAL_BASE_X100 900000

typedef struct {
    char series[96];  /* "" when no series could be determined */
    char title[96];   /* chapter/book title; "" for a bare Vol/Ch chapter */
    char author[64];  /* books: "Author - Title"; "" otherwise */
    char group[48];   /* scanlation group from [..]; "" otherwise */
    int32_t vol_x100;     /* 1.5 -> 150; -1 when unknown */
    int32_t chapter_x100; /* 10.5 -> 1050; -1 when unknown */
    uint32_t flags;       /* PICCO_LIB_F_* */
} picco_lib_parsed_t;

/* Parse one readable unit's name (file or chapter folder; a full path is
 * fine, only the basename is used). parent_series is the containing folder
 * name when it names a series (e.g. chapters inside "Gantz Color Ban/"),
 * or NULL. Generic shelf names ("manga", "books", ...) are ignored.
 * Never fails: worst case title is the cleaned-up name. */
void picco_lib_parse_name(const char *name, const char *parent_series,
                          picco_lib_kind_t kind, picco_lib_parsed_t *out);

/* Normalized grouping key for a series name: lowercase, punctuation and
 * repeated whitespace collapsed, leading "the " dropped. Two series with
 * the same key are the same series. Returns the key length. */
size_t picco_lib_series_key(const char *series, char *out, size_t cap);

/* FNV-1a hash of the normalized series key (0 when series is empty). */
uint32_t picco_lib_series_id(const char *series);

/* "Vol. 1 Ch. 1.5" / "Ch. 10" / "Extra" for chapter lists. Writes "" and
 * returns false when there is no vol/chapter to label. */
bool picco_lib_chapter_label(const picco_lib_parsed_t *p, char *out, size_t cap);

/* Is this directory entry a library row? Folders always are. Files
 * that are never a readable unit (cover art, page images, metadata,
 * OS junk, partial/temp/backup downloads) are not: a series folder's
 * cover.jpg used to list as an unread chapter, and Thumbs.db as a
 * book. Unknown/extensionless files stay listed (the text reader
 * opens them) rather than hiding a book Harry copied over. */
bool picco_lib_listable(const char *name, bool is_dir);

/* Series cover art by name ("cover.jpg", "COVER-1.png", "folder.jpg",
 * "poster.png", "front/back/thumb/..."): art beside chapter subfolders,
 * never a chapter/page itself, so badge counting must not let it turn
 * the series folder into one chapter. "coverage.jpg" is a page: the
 * stem must end at a separator/digit/dot. Basename or full path. */
bool picco_lib_cover_art(const char *name);

/* Paging jumps for chapter lists (Harry: get to Ch.1 / the latest in
 * one tap): offset of the first page, and of the last page (the page
 * containing the final item). per = items per page. */
int picco_lib_page_first(int count, int per);
int picco_lib_page_latest(int count, int per);

#ifdef __cplusplus
}
#endif
