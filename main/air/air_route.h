#pragma once

#include "air_pack.h"

#include <stdbool.h>
#include <stdint.h>

// Route entries use the same clear-bit gate as chapter select. A zero unlock
// flag means the route is always available (Dream).
static inline bool air_route_unlocked(const air_route_t *route, uint32_t clear)
{
    if (!route) return false;
    return route->unlock_flag == 0 ||
           (clear & route->unlock_flag) == route->unlock_flag;
}
