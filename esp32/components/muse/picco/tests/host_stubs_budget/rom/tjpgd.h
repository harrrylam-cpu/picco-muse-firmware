/* Host shim: the real TJpgDec (vendored for FreeInkBook) behind the
 * ROM header path, so render-budget tests decode actual JPEGs.
 * JD_FORMAT in the vendored config is grayscale; the ROM decoder
 * picco_formats.c is written against outputs RGB888, so the test
 * build copies tjpgd.c/.h to /tmp and patches JD_FORMAT to 0 there
 * (see test_picco_render_budget.c header). Struct layout is
 * format-independent, so including the vendored header here is ABI
 * -safe against that patched copy. */
#pragma once
#include "../../../../../../managed_components/freeink-sdk/libs/book/FreeInkBook/third_party/tjpgd/tjpgd.h"
typedef int UINT; /* ROM header types picco_formats.c uses */
typedef unsigned char BYTE;
