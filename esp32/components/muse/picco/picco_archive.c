/*
 * BOOX Picco — minimal read-only ZIP reader.
 *
 * NOTE: uses the ESP32-S3 ROM copy of miniz/tinfl for inflate. Verify the
 * include path ("miniz.h") against the pinned ESP-IDF version on first build.
 */

#include "picco_archive.h"
#include "picco_formats_parse.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "miniz.h"

static const char *TAG = "picco.zip";

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

size_t picco_inflate_mem(void *out, size_t out_len, const void *in, size_t in_len, int flags)
{
    return picco_inflate_mem_oom(out, out_len, in, in_len, flags, NULL);
}

size_t picco_inflate_mem_oom(void *out, size_t out_len, const void *in, size_t in_len, int flags, bool *oom)
{
    if (oom) *oom = false;
    if ((!out && out_len) || (!in && in_len)) return TINFL_DECOMPRESS_MEM_TO_MEM_FAILED;
    tinfl_decompressor *d = (tinfl_decompressor *)heap_caps_malloc(sizeof(*d) + 1024, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!d) { if (oom) *oom = true; return TINFL_DECOMPRESS_MEM_TO_MEM_FAILED; }
    tinfl_init(d);
    size_t in_sz = in_len, out_sz = out_len;
    tinfl_status st = tinfl_decompress(d, (const mz_uint8 *)in, &in_sz, (mz_uint8 *)out, (mz_uint8 *)out, &out_sz,
                                       ((mz_uint32)flags & ~(mz_uint32)TINFL_FLAG_HAS_MORE_INPUT) |
                                           TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    free(d);
    /* HAS_MORE_INPUT must stay clear for a complete in-memory stream
     * (upstream tinfl_decompress_mem_to_mem clears it too): set, the
     * ROM tinfl can end a raw-deflate ZIP entry at NEEDS_MORE_INPUT
     * instead of DONE, which broke every deflated EPUB/CBZ page
     * (dd3922c). NEEDS_MORE_INPUT with all input consumed and the
     * exact output produced is also a finished stream; callers
     * verify length + CRC, so a torn stream still fails there. */
    if (st == TINFL_STATUS_DONE) return out_sz;
    if (st == TINFL_STATUS_NEEDS_MORE_INPUT && in_sz == in_len &&
        out_sz == out_len)
        return out_sz;
    return TINFL_DECOMPRESS_MEM_TO_MEM_FAILED;
}

esp_err_t picco_zip_open(picco_zip_t *z, const char *path)
{
    if (!z || !path) return ESP_ERR_INVALID_ARG;
    memset(z, 0, sizeof(*z));
    z->f = fopen(path, "rb");
    if (!z->f) return ESP_ERR_NOT_FOUND;

    fseek(z->f, 0, SEEK_END);
    long fsz = ftell(z->f);
    if (fsz < 22) goto fail;

    /* Find End Of Central Directory within the last 64 KB + 22 bytes. */
    long tail = fsz < 65557 ? fsz : 65557;
    uint8_t *buf = (uint8_t *)heap_caps_malloc((size_t)tail, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) goto nomem;
    fseek(z->f, fsz - tail, SEEK_SET);
    if (fread(buf, 1, (size_t)tail, z->f) != (size_t)tail) {
        free(buf);
        goto fail;
    }
    long eocd = -1;
    for (long i = tail - 22; i >= 0; --i) {
        if (buf[i] == 0x50 && buf[i + 1] == 0x4b && buf[i + 2] == 0x05 && buf[i + 3] == 0x06 &&
            rd16(buf + i + 20) == tail - i - 22) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) {
        free(buf);
        goto fail;
    }
    uint64_t total64 = rd16(buf + eocd + 10);
    uint64_t cd_size64 = rd32(buf + eocd + 12);
    uint64_t cd_off64 = rd32(buf + eocd + 16);
    unsigned disk = rd16(buf + eocd + 4), cd_disk = rd16(buf + eocd + 6);
    uint64_t entries_disk = rd16(buf + eocd + 8);
    uint64_t eocd_abs = (uint64_t)(fsz - tail + eocd);
    /* ZIP64: sentinel fields in the EOCD mean the real values live
     * in the ZIP64 record, located via the 20-byte locator just
     * before the EOCD. Writers that force ZIP64 put sentinels in
     * small archives too; without this the whole book was refused.
     * The caps below still reject directories too big for PSRAM. */
    if (total64 == 0xFFFF || entries_disk == 0xFFFF ||
        cd_size64 == 0xFFFFFFFFull || cd_off64 == 0xFFFFFFFFull ||
        disk == 0xFFFF || cd_disk == 0xFFFF) {
        bool z64_ok = false;
        if (eocd >= 20 && rd32(buf + eocd - 20) == 0x07064b50u &&
            rd32(buf + eocd - 20 + 4) == 0 && rd32(buf + eocd - 20 + 16) == 1) {
            uint64_t rec_off = rd64(buf + eocd - 20 + 8);
            /* The record sits in the tail we already read when the
             * archive is ordinary-sized; read it from disk either way. */
            uint8_t rec[56];
            if (rec_off + 56 <= (uint64_t)fsz &&
                fseek(z->f, (long)rec_off, SEEK_SET) == 0 &&
                fread(rec, 1, sizeof(rec), z->f) == sizeof(rec) &&
                rd32(rec) == 0x06064b50u && rd64(rec + 4) >= 44) {
                disk = rd32(rec + 16);
                cd_disk = rd32(rec + 20);
                entries_disk = rd64(rec + 24);
                total64 = rd64(rec + 32);
                cd_size64 = rd64(rec + 40);
                cd_off64 = rd64(rec + 48);
                z64_ok = true;
            }
        }
        if (!z64_ok) {
            free(buf);
            goto fail;
        }
    }
    free(buf);
    bool eocd_ok = disk == 0 && cd_disk == 0 &&
                   entries_disk == total64 && total64 > 0 &&
                   total64 <= 0x7FFFFFFFull;
    if (!eocd_ok || cd_size64 == 0 || cd_size64 > 4 * 1024 * 1024 ||
        cd_off64 > 0xFFFFFFFFull)
        goto fail;
    int total = (int)total64;
    uint32_t cd_size = (uint32_t)cd_size64;
    uint32_t cd_off = (uint32_t)cd_off64;
    uint64_t shift = 0;
    if (!picco_zip_shift(eocd_abs, cd_off, cd_size, &shift)) goto fail;
    /* Trust the offsets as written when the directory signature is
     * there (a ZIP64 locator between directory and EOCD is not a
     * shift); only a missing signature means prepended data moved
     * everything, and then the shifted offset must prove itself. */
    uint8_t sig[4];
    bool sig_ok = fseek(z->f, (long)cd_off, SEEK_SET) == 0 &&
                  fread(sig, 1, 4, z->f) == 4 && rd32(sig) == 0x02014b50u;
    if (!sig_ok) {
        if (!shift) goto fail;
        uint64_t shifted = (uint64_t)cd_off + shift;
        if (shifted > (uint64_t)fsz ||
            fseek(z->f, (long)shifted, SEEK_SET) != 0 ||
            fread(sig, 1, 4, z->f) != 4 || rd32(sig) != 0x02014b50u)
            goto fail;
        cd_off = (uint32_t)shifted;
    } else {
        shift = 0;
    }

    int total_eocd = total;
    total = picco_zip_cd_cap(total, cd_size);   /* EOCD count can lie huge */
    if (total != total_eocd)   /* more entries claimed than records can fit: corrupt */
        goto fail;
    /* CD + entry table past the feasible heap cap can never open:
     * deterministic refusal, so callers don't evict/retry (book,
     * manga) or rescan covers forever on a NO_MEM that never clears. */
    if (!picco_zip_open_feasible(cd_size, total,
                                 (uint32_t)sizeof(picco_zip_entry_t))) {
        ESP_LOGW(TAG, "%s: directory too big to open (%u bytes, %d entries)",
                 path, (unsigned)cd_size, total);
        goto fail;
    }
    uint8_t *cd = (uint8_t *)heap_caps_malloc(cd_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    z->ents = (picco_zip_entry_t *)heap_caps_calloc((size_t)total, sizeof(picco_zip_entry_t),
                                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!cd || !z->ents) {
        free(cd);
        goto nomem;
    }
    fseek(z->f, (long)cd_off, SEEK_SET);
    if (fread(cd, 1, cd_size, z->f) != cd_size) {
        free(cd);
        goto fail;
    }

    uint32_t pos = 0;
    int n = 0;
    while (n < total && pos + 46 <= cd_size && rd32(cd + pos) == 0x02014b50u) {
        picco_zip_entry_t *e = &z->ents[n];
        e->flags = rd16(cd + pos + 8);
        e->method = rd16(cd + pos + 10);
        e->crc = rd32(cd + pos + 16);
        e->csize = rd32(cd + pos + 20);
        e->usize = rd32(cd + pos + 24);
        uint16_t nlen = rd16(cd + pos + 28), elen = rd16(cd + pos + 30), clen = rd16(cd + pos + 32);
        uint16_t disk_start = rd16(cd + pos + 34);
        uint32_t lh32 = rd32(cd + pos + 42);
        uint32_t rec0 = 46u + nlen + elen + clen;
        if (pos + rec0 <= cd_size &&
            !picco_zip64_extra(cd + pos + 46 + nlen, elen,
                               &e->usize, &e->csize, &lh32, &disk_start)) {
            /* Sentinel sizes with no ZIP64 extra to resolve them:
             * unmatchable, like a bad name (extract would refuse). */
            if (picco_cbz_is_image_name_len((const char *)cd + pos + 46,
                                            nlen))
                z->blanked_image = true;
            e->name[0] = '\0';
            pos += rec0;
            n++;
            continue;
        }
        uint64_t lh = (uint64_t)lh32 + shift;
        e->lh_off = lh > UINT32_MAX ? UINT32_MAX : (uint32_t)lh;
        uint32_t rec = 46u + nlen + elen + clen;
        if (pos + rec > cd_size) break;   /* torn record: partial directory, rejected below */
        if (nlen >= sizeof(e->name) || disk_start != 0 ||
            !picco_zip_name_ok((const char *)cd + pos + 46, nlen)) {
            /* A truncated name is a wrong name: it could match a lookup
             * it shouldn't, or pose as a page. Leave it unmatchable,
             * but remember if it was a page: dropping it silently
             * let the chapter finish over a page never listed. */
            if (picco_cbz_is_image_name_len((const char *)cd + pos + 46,
                                            nlen))
                z->blanked_image = true;
            e->name[0] = '\0';
        } else {
            memcpy(e->name, cd + pos + 46, nlen);
            e->name[nlen] = '\0';
            picco_zip_name_normalize(e->name);   /* Windows-made '\' separators, "./" prefixes */
        }
        pos += rec;
        n++;
    }
    free(cd);
    if (n != total || pos != cd_size) {
        /* A partial central directory is a truncated archive, not a
         * shorter book: serving the entries that survived hid missing
         * chapters/pages and let cover scans cache a wrong cover. */
        ESP_LOGW(TAG, "%s: partial central directory %d/%d entries (%u/%u bytes)",
                 path, n, total, (unsigned)pos, (unsigned)cd_size);
        picco_zip_close(z);
        return ESP_FAIL;
    }
    z->count = n;
    ESP_LOGI(TAG, "%s: %d entries", path, n);
    return ESP_OK;

fail:
    picco_zip_close(z);
    return ESP_FAIL;
nomem:
    picco_zip_close(z);
    return ESP_ERR_NO_MEM;
}

void picco_zip_close(picco_zip_t *z)
{
    if (!z) return;
    if (z->f) fclose(z->f);
    free(z->ents);
    memset(z, 0, sizeof(*z));
}

int picco_zip_find(const picco_zip_t *z, const char *name)
{
    /* Blanked entries (bad/long names) stay unmatchable: an empty
     * lookup from a malformed href must not extract an arbitrary one. */
    if (!z || !z->ents || !name || !name[0]) return -1;
    for (int i = 0; i < z->count; ++i) {
        if (z->ents[i].name[0] && strcasecmp(z->ents[i].name, name) == 0) return i;
    }
    return -1;
}

uint8_t *picco_zip_extract(const picco_zip_t *z, int idx, size_t *out_len)
{
    return picco_zip_extract_oom(z, idx, out_len, NULL);
}

uint8_t *picco_zip_extract_oom(const picco_zip_t *z, int idx, size_t *out_len, bool *oom)
{
    if (oom) *oom = false;
    if (!z || !z->f || idx < 0 || idx >= z->count) return NULL;
    const picco_zip_entry_t *e = &z->ents[idx];
    if (e->usize > PICCO_ZIP_MAX_ENTRY_BYTES || e->csize > PICCO_ZIP_MAX_ENTRY_BYTES) return NULL;
    /* Oversize-for-heap is deterministic, not OOM: oom stays false so
     * callers placeholder once instead of evicting caches and
     * retrying a buffer that can never fit. */
    if (!picco_zip_extract_feasible(e->method, e->csize, e->usize)) return NULL;
    if (e->flags & 0x1) return NULL;   /* encrypted: bytes are not the file */
    if (e->method != 0 && e->method != 8) return NULL;
    if (e->method == 0 && e->csize != e->usize) return NULL;   /* stored: sizes must agree */
    if (fseek(z->f, 0, SEEK_END) != 0) return NULL;
    long fsz = ftell(z->f);
    if (fsz < 0 || (uint64_t)e->lh_off + 30 > (uint64_t)fsz) return NULL;

    uint8_t lh[30];
    if (fseek(z->f, (long)e->lh_off, SEEK_SET) != 0 || fread(lh, 1, 30, z->f) != 30 ||
        rd32(lh) != 0x04034b50u) {
        return NULL;
    }
    /* The local header must describe the same entry the directory
     * promised, or the bytes at its data offset are another file's. */
    if (!picco_zip_local_ok(e->method, e->csize, e->usize, e->crc,
                            rd16(lh + 8), rd16(lh + 6), rd32(lh + 18),
                            rd32(lh + 22), rd32(lh + 14))) {
        ESP_LOGW(TAG, "local header mismatch: %s", e->name);
        return NULL;
    }
    uint64_t data_off = (uint64_t)e->lh_off + 30 + rd16(lh + 26) + rd16(lh + 28);
    if (data_off + e->csize > (uint64_t)fsz) return NULL;   /* entry runs past EOF */
    if (e->name[0] && rd16(lh + 26) < sizeof(e->name)) {
        char lname[sizeof(e->name)];
        uint16_t lnlen = rd16(lh + 26);
        if (fseek(z->f, (long)e->lh_off + 30, SEEK_SET) != 0 ||
            fread(lname, 1, lnlen, z->f) != lnlen)
            return NULL;
        lname[lnlen] = '\0';
        picco_zip_name_normalize(lname);
        if (strcasecmp(lname, e->name) != 0) {
            ESP_LOGW(TAG, "local name mismatch: %s vs %s", lname, e->name);
            return NULL;
        }
    }
    if (fseek(z->f, (long)data_off, SEEK_SET) != 0) return NULL;

    uint8_t *comp = (uint8_t *)heap_caps_malloc(e->csize + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!comp) { if (oom) *oom = true; return NULL; }
    if (fread(comp, 1, e->csize, z->f) != e->csize) {
        free(comp);
        return NULL;
    }

    if (e->method == 0) {
        /* CRC-32/ISO-HDLC: esp_rom_crc32_le(0, ...) is the zip value.
         * A zero central crc is unknown (some writers), not a fail. */
        if (e->crc && esp_rom_crc32_le(0, comp, e->csize) != e->crc) {
            ESP_LOGW(TAG, "crc mismatch: %s", e->name);
            free(comp);
            return NULL;
        }
        comp[e->csize] = '\0';
        if (out_len) *out_len = e->csize;
        return comp;
    }

    uint8_t *out = (uint8_t *)heap_caps_malloc(e->usize + 1 + PICCO_INFLATE_OUT_SPARE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!out) {
        free(comp);
        if (oom) *oom = true;
        return NULL;
    }
    size_t got = picco_inflate_mem_oom(out, e->usize, comp, e->csize, 0, oom);
    free(comp);
    if (got != e->usize) {
        /* Short inflate = truncated/corrupt entry: serving it as the
         * whole chapter/page hid the damage. (FAILED is SIZE_MAX.) */
        ESP_LOGW(TAG, "inflate short: %s (%u of %u)", e->name, (unsigned)got, (unsigned)e->usize);
        free(out);
        return NULL;
    }
    if (e->crc && esp_rom_crc32_le(0, out, (uint32_t)got) != e->crc) {
        /* Inflated to the right length but wrong bytes: a corrupt
         * page/chapter served as whole hid the damage. */
        ESP_LOGW(TAG, "crc mismatch: %s", e->name);
        free(out);
        return NULL;
    }
    out[got] = '\0';
    if (out_len) *out_len = got;
    return out;
}
