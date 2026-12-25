/* Host stub: tinfl over zlib, for tests that really inflate (PNG). */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <zlib.h>
typedef uint8_t mz_uint8;
typedef uint32_t mz_uint32;
/* The z_stream lives in a registry-owned heap block, not inline:
 * abandoned streams (truncated/squeezed PNG) never reach DONE or
 * FAILED, so inflateEnd never runs and LSan reports the zlib
 * state as leaked -- the real tinfl allocates nothing itself.
 * The registry ends every live stream at exit. */
typedef struct { z_stream *strm; int inited; } tinfl_decompressor;
typedef enum {
    TINFL_STATUS_FAILED = -1,
    TINFL_STATUS_DONE = 0,
    TINFL_STATUS_NEEDS_MORE_INPUT = 1,
    TINFL_STATUS_HAS_MORE_OUTPUT = 2,
} tinfl_status;
#define TINFL_LZ_DICT_SIZE 32768
#define TINFL_FLAG_PARSE_ZLIB_HEADER 1
#define TINFL_FLAG_HAS_MORE_INPUT 2
#define TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF 4
#define TINFL_DECOMPRESS_MEM_TO_MEM_FAILED ((size_t)-1)
/* Abandoned streams (truncated/squeezed PNG) never reach DONE or
 * FAILED, so inflateEnd never runs and LSan reports the zlib
 * state as leaked; the real tinfl allocates nothing itself.
 * Track inited streams and end them at exit. */
static z_stream *s_tinfl_live[256];
static void tinfl_cleanup(void)
{
    for (int i = 0; i < 256; i++)
        if (s_tinfl_live[i]) {
            inflateEnd(s_tinfl_live[i]);
            free(s_tinfl_live[i]);
            s_tinfl_live[i] = NULL;
        }
}
static inline void tinfl_init(tinfl_decompressor *d)
{
    memset(d, 0, sizeof(*d));
    static int hooked;
    if (!hooked) { hooked = 1; atexit(tinfl_cleanup); }
    d->strm = (z_stream *)calloc(1, sizeof(z_stream));
    for (int i = 0; i < 256; i++)
        if (!s_tinfl_live[i]) { s_tinfl_live[i] = d->strm; break; }
}
static inline tinfl_status tinfl_decompress(tinfl_decompressor *d,
    const mz_uint8 *in, size_t *in_sz, mz_uint8 *dict, mz_uint8 *out,
    size_t *out_sz, mz_uint32 flags)
{
    (void)dict;
    if (!d->strm) return TINFL_STATUS_FAILED;
    if (!d->inited) {
        if (inflateInit2(d->strm, (flags & TINFL_FLAG_PARSE_ZLIB_HEADER) ? 15 : -15) != Z_OK)
            return TINFL_STATUS_FAILED;
        d->inited = 1;
    }
    d->strm->next_in = (Bytef *)in;
    d->strm->avail_in = (uInt)*in_sz;
    d->strm->next_out = out;
    d->strm->avail_out = (uInt)*out_sz;
    int rc = inflate(d->strm, Z_NO_FLUSH);
    *in_sz -= d->strm->avail_in;
    *out_sz -= d->strm->avail_out;
    if (rc == Z_STREAM_END) { inflateEnd(d->strm); d->inited = 0; return TINFL_STATUS_DONE; }
    if (rc != Z_OK && rc != Z_BUF_ERROR) { inflateEnd(d->strm); d->inited = 0; return TINFL_STATUS_FAILED; }
    if (d->strm->avail_out == 0) return TINFL_STATUS_HAS_MORE_OUTPUT;
    return TINFL_STATUS_NEEDS_MORE_INPUT;
}
