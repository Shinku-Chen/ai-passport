#pragma once

#include <stdint.h>

// Saturating millisecond age. A key callback can stamp the clock after the
// input tick sampled it; an unsigned subtraction would wrap by ~49 days.
static inline uint32_t aoi_idle_since(uint32_t now, uint32_t last_key)
{
    return now >= last_key ? now - last_key : 0;
}
