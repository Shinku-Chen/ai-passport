// main/air/air_route_policy.h -- Route access rules shared by app and host tests.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Shared NVS progress: the common package records route handoffs in
// unlocked_mask; each package records its ending in clear_mask. These flags
// remain readable by every package even when a route package is standalone.
static inline bool air_route_policy_shared_unlocked(uint8_t route, uint16_t unlocked_mask,
                                                    uint16_t clear_mask)
{
    if (route == 0u) return true;
    const uint16_t bit = (uint16_t)(1u << route);
    return (unlocked_mask & bit) != 0u || (clear_mask & bit) != 0u;
}

static inline bool air_route_policy_cleared(uint8_t route, uint16_t clear_mask)
{
    if (route >= 16u) return false;
    return (clear_mask & (uint16_t)(1u << route)) != 0u;
}

// A route is playable when its content is installed and either it is the
// current package's own route (standalone route packages), or the shared
// progress already unlocked/cleared it (common package and other packages).
static inline bool air_route_policy_playable(uint8_t pkg, uint8_t route, bool installed,
                                             uint16_t unlocked_mask, uint16_t clear_mask)
{
    if (!installed || route >= 16u) return false;
    if (pkg != 0u && pkg < 16u && route == pkg) return true;
    return air_route_policy_shared_unlocked(route, unlocked_mask, clear_mask);
}
