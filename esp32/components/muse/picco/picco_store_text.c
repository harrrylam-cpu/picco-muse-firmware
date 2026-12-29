/* .bak restore: the one out-of-line copy (reduction step 2b; the
 * header inline was compiled into muse_text, newsread, comics and
 * picco_ui). Body unchanged. Host test includes this file. */
#include "picco_store_text.h"

bool picco_bak_restore(const char *path)
{
    char bak[224];
    if (!path || snprintf(bak, sizeof(bak), "%s.bak", path) >=
                     (int)sizeof(bak))
        return false;
    struct stat st, bst;
    errno = 0;
    bool main_ok = stat(path, &st) == 0 && S_ISREG(st.st_mode);
    bool main_absent = errno == ENOENT;
    errno = 0;
    bool bak_ok = stat(bak, &bst) == 0 && S_ISREG(bst.st_mode);
    bool bak_absent = errno == ENOENT;
    picco_bak_t v = picco_bak_decide(
        main_ok, main_ok ? (long)st.st_size : 0, main_absent,
        bak_ok, bak_ok ? (long)bst.st_size : 0, bak_absent);
    if (v == PICCO_BAK_RESTORE) {
        if (main_ok) remove(path);   /* empty canonical */
        return rename(bak, path) == 0;
    }
    return v != PICCO_BAK_BLOCK;
}
