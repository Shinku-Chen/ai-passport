#include <stddef.h>
#include <stdint.h>

typedef union {
    max_align_t alignment;
    size_t size;
} allocation_t;

static size_t live_bytes;
static size_t peak_bytes;

void *__real_malloc(size_t size);
void *__real_realloc(void *ptr, size_t size);
void __real_free(void *ptr);

static void account(size_t size)
{
    live_bytes += size;
    if (live_bytes > peak_bytes) peak_bytes = live_bytes;
}

void *__wrap_malloc(size_t size)
{
    if (size > SIZE_MAX - sizeof(allocation_t)) return NULL;
    allocation_t *block = __real_malloc(sizeof(*block) + size);
    if (!block) return NULL;
    block->size = size;
    account(size);
    return block + 1;
}

void __wrap_free(void *ptr)
{
    if (!ptr) return;
    allocation_t *block = (allocation_t *)ptr - 1;
    live_bytes -= block->size;
    __real_free(block);
}

void *__wrap_realloc(void *ptr, size_t size)
{
    if (!ptr) return __wrap_malloc(size);
    if (size == 0) {
        __wrap_free(ptr);
        return NULL;
    }
    if (size > SIZE_MAX - sizeof(allocation_t)) return NULL;
    allocation_t *old = (allocation_t *)ptr - 1;
    const size_t previous = old->size;
    allocation_t *block = __real_realloc(old, sizeof(*block) + size);
    if (!block) return NULL;
    live_bytes -= previous;
    block->size = size;
    account(size);
    return block + 1;
}

size_t host_heap_begin(void)
{
    peak_bytes = live_bytes;
    return live_bytes;
}

size_t host_heap_peak(void)
{
    return peak_bytes;
}
