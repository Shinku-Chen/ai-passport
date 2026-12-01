#pragma once
#include <stdlib.h>
#define MALLOC_CAP_DEFAULT 0
#define MALLOC_CAP_INTERNAL 0
static inline void *heap_caps_malloc(size_t n, int caps) { (void)caps; return malloc(n); }
static inline void *heap_caps_aligned_alloc(size_t a, size_t n, int caps) { (void)a; (void)caps; return malloc(n); }
static inline void heap_caps_free(void *p) { free(p); }
