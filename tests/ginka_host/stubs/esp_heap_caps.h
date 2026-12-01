#pragma once
#include <stddef.h>
#define MALLOC_CAP_INTERNAL 0u
#define MALLOC_CAP_8BIT 0u
#define MALLOC_CAP_DEFAULT 0u
static inline size_t heap_caps_get_free_size(unsigned caps) { (void)caps; return 200000; }
static inline size_t heap_caps_get_largest_free_block(unsigned caps) { (void)caps; return 100000; }
