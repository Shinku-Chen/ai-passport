#pragma once
#include <stddef.h>
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_8BIT 0
static inline size_t heap_caps_get_free_size(int c) { (void)c; return 100000; }
static inline size_t heap_caps_get_minimum_free_size(int c) { (void)c; return 90000; }
static inline size_t heap_caps_get_largest_free_block(int c) { (void)c; return 80000; }
