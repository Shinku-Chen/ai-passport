#include "../main/power_idle.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    assert(aoi_idle_since(100u, 90u) == 10u);
    assert(aoi_idle_since(90u, 100u) == 0u);
    assert(aoi_idle_since(1800000u, 0u) == 1800000u);
    assert(aoi_idle_since(1799999u, 0u) == 1799999u);
    assert(aoi_idle_since(1800001u, 0u) == 1800001u);
    assert(aoi_idle_since(0xFFFFFFFFu, 0xFFFFFFFEu) == 1u);
    assert(aoi_idle_since(0u, 0xFFFFFFFFu) == 0u);
    puts("POWER idle underflow and 30-minute boundary PASS");
    return 0;
}
