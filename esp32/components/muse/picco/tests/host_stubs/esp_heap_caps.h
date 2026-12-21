#pragma once
#include <stdlib.h>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_INTERNAL 2
#define MALLOC_CAP_8BIT 4
#define MALLOC_CAP_DMA 8
static inline void *heap_caps_malloc(size_t n, int caps) { (void)caps; return malloc(n); }
static inline void *heap_caps_calloc(size_t n, size_t sz, int caps) { (void)caps; return calloc(n, sz); }
static inline void *heap_caps_realloc(void *p, size_t n, int caps) { (void)caps; return realloc(p, n); }
static inline size_t heap_caps_get_largest_free_block(int caps) { (void)caps; return 1u << 20; }
static inline size_t heap_caps_get_free_size(int caps) { (void)caps; return 1u << 20; }
