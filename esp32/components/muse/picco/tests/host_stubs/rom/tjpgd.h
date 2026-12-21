/* Host stub: fixture pictures take the placeholder path. */
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef unsigned int UINT;
typedef enum { JDR_OK = 0, JDR_INP = 1 } JRESULT;
typedef struct { uint16_t left, top, right, bottom; } JRECT;
typedef struct {
    uint16_t width, height;
    void *device;
    char opaque[128];
} JDEC;
typedef size_t (*jpg_in_fn)(JDEC *, uint8_t *, size_t);
typedef UINT (*jpg_out_fn)(JDEC *, void *, JRECT *);
static inline JRESULT jd_prepare(JDEC *jd, jpg_in_fn in, void *pool,
                                 size_t pool_sz, void *device)
{
    (void)jd; (void)in; (void)pool; (void)pool_sz; (void)device;
    return JDR_INP;
}
static inline JRESULT jd_decomp(JDEC *jd, jpg_out_fn out, uint8_t scale)
{ (void)jd; (void)out; (void)scale; return JDR_INP; }
