#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "air_route.h"

int main(void)
{
    air_route_t r;
    memset(&r, 0, sizeof(r));

    r.unlock_flag = 0;
    for (uint32_t c = 0; c <= 15; ++c) assert(air_route_unlocked(&r, c));

    r.unlock_flag = 1;
    assert(!air_route_unlocked(&r, 0));
    assert(air_route_unlocked(&r, 1));
    assert(!air_route_unlocked(&r, 2));
    assert(air_route_unlocked(&r, 3));
    assert(!air_route_unlocked(&r, 4));
    assert(air_route_unlocked(&r, 5));
    assert(air_route_unlocked(&r, 7));
    assert(air_route_unlocked(&r, 15));

    r.unlock_flag = 2;
    assert(!air_route_unlocked(&r, 0));
    assert(!air_route_unlocked(&r, 1));
    assert(air_route_unlocked(&r, 2));
    assert(air_route_unlocked(&r, 3));
    assert(!air_route_unlocked(&r, 4));
    assert(air_route_unlocked(&r, 6));
    assert(air_route_unlocked(&r, 7));
    assert(air_route_unlocked(&r, 15));

    r.unlock_flag = 4;
    assert(!air_route_unlocked(&r, 0));
    assert(!air_route_unlocked(&r, 1));
    assert(!air_route_unlocked(&r, 2));
    assert(!air_route_unlocked(&r, 3));
    assert(air_route_unlocked(&r, 4));
    assert(air_route_unlocked(&r, 5));
    assert(air_route_unlocked(&r, 6));
    assert(air_route_unlocked(&r, 7));
    assert(air_route_unlocked(&r, 15));

    r.unlock_flag = 3;
    assert(!air_route_unlocked(&r, 0));
    assert(!air_route_unlocked(&r, 1));
    assert(!air_route_unlocked(&r, 2));
    assert(air_route_unlocked(&r, 3));
    assert(air_route_unlocked(&r, 7));
    assert(air_route_unlocked(&r, 15));

    assert(!air_route_unlocked(NULL, 15));
    puts("air route unlock: PASS");
    return 0;
}
