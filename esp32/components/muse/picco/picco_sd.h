/*
 * BOOX Picco — pure microSD/FAT helpers (host-testable).
 * board_boox_picco.c owns the card; this header owns the decisions:
 * what state the card is in, how long to wait before retrying a
 * mount, and which names FAT (and Windows over USB drive mode) can
 * actually store.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* Card state as Harry should see it. "No microSD card" used to cover
 * every failure, including a card sitting in the slot formatted
 * exFAT (Windows' default over 32 GB), which FatFs cannot mount. */
typedef enum {
    PICCO_SD_NO_CARD = 0,   /* slot empty */
    PICCO_SD_MOUNTED,       /* /sdcard usable */
    PICCO_SD_MOUNTING,      /* inserted, first mount not settled yet */
    PICCO_SD_UNMOUNTABLE,   /* inserted, mount failed (exFAT/corrupt) */
    PICCO_SD_USB_DRIVE,     /* handed to the computer, not ours */
} picco_sd_state_t;

static inline picco_sd_state_t picco_sd_state(bool inserted, bool mounted,
                                              bool usb_drive,
                                              bool mount_failed)
{
    if (usb_drive) return PICCO_SD_USB_DRIVE;
    if (mounted) return PICCO_SD_MOUNTED;
    if (!inserted) return PICCO_SD_NO_CARD;
    return mount_failed ? PICCO_SD_UNMOUNTABLE : PICCO_SD_MOUNTING;
}

/* One line for Stats/Settings; NULL when mounted (the storage meter
 * speaks for itself then). */
static inline const char *picco_sd_state_line(picco_sd_state_t state)
{
    switch (state) {
    case PICCO_SD_MOUNTED:     return NULL;
    case PICCO_SD_USB_DRIVE:   return "microSD is a USB drive right now";
    case PICCO_SD_UNMOUNTABLE: return "microSD inserted but unreadable - it needs FAT32";
    case PICCO_SD_MOUNTING:    return "microSD inserted - mounting...";
    case PICCO_SD_NO_CARD:
    default:                   return "No microSD card inserted";
    }
}

/* Short toast when an action needs the card and hasn't got it. */
static inline const char *picco_sd_unavailable_toast(picco_sd_state_t state)
{
    switch (state) {
    case PICCO_SD_USB_DRIVE:   return "microSD is a USB drive right now";
    case PICCO_SD_UNMOUNTABLE: return "microSD unreadable - needs FAT32";
    case PICCO_SD_MOUNTING:    return "microSD still mounting - one moment";
    case PICCO_SD_MOUNTED:     return "microSD busy - try again";
    case PICCO_SD_NO_CARD:
    default:                   return "No microSD card";
    }
}

/* Hotplug mount retry backoff: a card that will never mount (exFAT)
 * must not be re-probed every 5 s all day; a transient failure
 * (DMA pressure at boot) still recovers quickly. fails = consecutive
 * failed mounts so far (>= 1 after the first). */
static inline int picco_sd_retry_delay_s(int fails)
{
    if (fails <= 1) return 5;
    if (fails == 2) return 15;
    if (fails == 3) return 30;
    return 60;
}

/* Windows reserved device names: a file or folder called CON, AUX,
 * NUL, COM1... (with any extension) cannot be created on FAT by
 * Windows and shows up broken over USB drive mode. FatFs itself
 * happily creates them, so the guard has to live here. comp/len is
 * one path component; the base is everything before the first dot. */
static inline bool picco_fat_reserved_base(const char *comp, size_t len)
{
    if (!comp) return false;
    size_t base = 0;
    while (base < len && comp[base] != '.') base++;
    /* Trailing spaces/dots in the base don't save it on Windows. */
    while (base > 0 && (comp[base - 1] == ' ' || comp[base - 1] == '.'))
        base--;
    if (base < 3 || base > 7) return false;
    char up[7];
    for (size_t i = 0; i < base; i++) {
        char c = comp[i];
        up[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
    }
    /* Console device names Windows also reserves. */
    if (base == 6) return memcmp(up, "CONIN$", 6) == 0;
    if (base == 7) return memcmp(up, "CONOUT$", 7) == 0;
    if (base == 3)
        return memcmp(up, "CON", 3) == 0 || memcmp(up, "PRN", 3) == 0 ||
               memcmp(up, "AUX", 3) == 0 || memcmp(up, "NUL", 3) == 0;
    if (base != 4) return false;
    return (memcmp(up, "COM", 3) == 0 || memcmp(up, "LPT", 3) == 0) &&
           up[3] >= '1' && up[3] <= '9';
}

/* One path component FAT can store and Windows can show back:
 * no illegal characters, no trailing dot/space (FatFs/Windows strip
 * them, so the stored name would differ from the name every index
 * and synced-list remembers — the file re-downloads forever), no
 * leading space, not "."/"..", not a reserved device name, and
 * within the 255-byte LFN limit. A leading dot is fine (.hack). */
static inline bool picco_fat_component_ok(const char *comp, size_t len)
{
    if (!comp || len == 0 || len > 255) return false;
    if ((len == 1 && comp[0] == '.') ||
        (len == 2 && comp[0] == '.' && comp[1] == '.'))
        return false;
    if (comp[0] == ' ') return false;
    if (comp[len - 1] == '.' || comp[len - 1] == ' ') return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)comp[i];
        if (c < 0x20 || c == 0x7f) return false;
        if (strchr("<>:\"|?*\\/", c)) return false;
    }
    return !picco_fat_reserved_base(comp, len);
}

/* A whole relative path ("manga/One Piece/001.jpg"): every component
 * storable. Leading/trailing/double slashes make empty components
 * and fail. */
static inline bool picco_fat_rel_path_ok(const char *rel)
{
    if (!rel || !rel[0]) return false;
    const char *p = rel;
    for (;;) {
        const char *slash = strchr(p, '/');
        size_t n = slash ? (size_t)(slash - p) : strlen(p);
        if (!picco_fat_component_ok(p, n)) return false;
        if (!slash) return true;
        p = slash + 1;
    }
}
