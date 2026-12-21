/* Host stub: fixture EPUB entries are stored, so inflate is never
 * exercised; fail loudly if that changes. */
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef uint8_t mz_uint8;
typedef uint32_t mz_uint32;
typedef struct { char opaque[64]; } tinfl_decompressor;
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
static inline void tinfl_init(tinfl_decompressor *d) { (void)d; }
static inline tinfl_status tinfl_decompress(tinfl_decompressor *d,
    const mz_uint8 *in, size_t *in_sz, mz_uint8 *dict, mz_uint8 *out,
    size_t *out_sz, mz_uint32 flags)
{
    (void)d; (void)in; (void)dict; (void)out; (void)flags;
    *in_sz = 0; *out_sz = 0;
    return TINFL_STATUS_FAILED;
}
