// tests/test_hamidashi_route_policy.c -- Host test for route access policy.
#include "air_route_policy.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static int fails;

static void expect(bool cond, const char *what)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", what);
        fails++;
    }
}

int main(void)
{
    // Common package keeps the original route gating: only route 0 is playable
    // without shared progress; routes 1..4 need unlocked_mask or clear_mask.
    expect(air_route_policy_playable(0, 0, true, 0, 0), "common own route playable with zero progress");
    expect(!air_route_policy_playable(0, 0, false, 0, 0), "common route playable only when installed");
    for (uint8_t r = 1; r <= 4; ++r) {
        expect(!air_route_policy_playable(0, r, true, 0, 0), "common route locked with zero progress");
        expect(air_route_policy_playable(0, r, true, (uint16_t)(1u << r), 0), "common route unlocked by handoff mask");
        expect(air_route_policy_playable(0, r, true, 0, (uint16_t)(1u << r)), "common route unlocked by clear mask");
        expect(!air_route_policy_playable(0, r, false, 0x001Eu, 0x001Eu), "common route not playable when not installed");
    }

    // Route packages: the package's own route is always playable when installed,
    // with prog all zero (unlocked_mask=0, clear_mask=0). Other routes remain
    // subject to the shared unlock record and installed state.
    for (uint8_t pkg = 1; pkg <= 4; ++pkg) {
        char label[96];
        snprintf(label, sizeof(label), "pkg %u own route playable with prog all zero", (unsigned)pkg);
        expect(air_route_policy_playable(pkg, pkg, true, 0, 0), label);
        snprintf(label, sizeof(label), "pkg %u own route playable with unlocked other bits set", (unsigned)pkg);
        expect(air_route_policy_playable(pkg, pkg, true, (uint16_t)(0x1Eu ^ (1u << pkg)), 0), label);
        snprintf(label, sizeof(label), "pkg %u own route rejected when not installed", (unsigned)pkg);
        expect(!air_route_policy_playable(pkg, pkg, false, 0, 0), label);
        for (uint8_t r = 0; r <= 4; ++r) {
            if (r == pkg) continue;
            if (r == 0) {
                snprintf(label, sizeof(label), "pkg %u common route not playable in route pack", (unsigned)pkg);
                expect(!air_route_policy_playable(pkg, r, false, 0, 0), label);
                continue;
            }
            snprintf(label, sizeof(label), "pkg %u other route %u locked with zero progress", (unsigned)pkg, (unsigned)r);
            expect(!air_route_policy_playable(pkg, r, true, 0, 0), label);
            snprintf(label, sizeof(label), "pkg %u other route %u readable from shared handoff record", (unsigned)pkg, (unsigned)r);
            expect(air_route_policy_playable(pkg, r, true, (uint16_t)(1u << r), 0), label);
            snprintf(label, sizeof(label), "pkg %u other route %u not playable when not installed", (unsigned)pkg, (unsigned)r);
            expect(!air_route_policy_playable(pkg, r, false, (uint16_t)(1u << r), 0), label);
        }
        snprintf(label, sizeof(label), "pkg %u clear mask pending before ending", (unsigned)pkg);
        expect(!air_route_policy_cleared(pkg, 0), label);
        snprintf(label, sizeof(label), "pkg %u clear mask written after ending", (unsigned)pkg);
        expect(air_route_policy_cleared(pkg, (uint16_t)(1u << pkg)), label);
        snprintf(label, sizeof(label), "pkg %u ending clear bit reads as shared unlock", (unsigned)pkg);
        expect(air_route_policy_shared_unlocked(pkg, 0, (uint16_t)(1u << pkg)), label);
    }

    if (fails) {
        fprintf(stderr, "ROUTE_POLICY_TEST FAIL fails=%d\n", fails);
        return 1;
    }
    printf("ROUTE_POLICY_TEST PASS: common gating preserved; route packs 1..4 playable with prog all zero; shared masks readable\n");
    return 0;
}
