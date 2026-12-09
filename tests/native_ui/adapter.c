// The native Online-screen hook on a fake caller: the real adapter, a stand-in for the Online mode, no game bytes and
// no generated code.
#include "host.h"
#include <assert.h>
#include <stdio.h>
#define B 0x7000000000ull
// What online_mode() answers. online_route.c gives Simulated for Co-op or Hybrid without an add-on (tests/online_route_test.py).
static int mode;
int online_mode(void) { return mode; }
static int hook(unsigned id, uint64_t caller, uint64_t x0, uint64_t x1, uint64_t *result) {
    Cpu c = {0};
    c.x[0] = x0; c.x[1] = x1; c.x[30] = caller;
    int r = rt_native_ui_hook(id, &c);
    if (result) *result = c.x[0];
    return r;
}
int main(void) {
    uint64_t r;
    // Off and Simulated, and Co-op or Hybrid without an add-on (they run as Simulated): the game's own answer.
    for (mode = ONLINE_OFF; mode <= ONLINE_SIMULATED; mode++) assert(!hook(0, B + 0x8383e8, 0x2280, 0, &r) && r == 0x2280);
    // Co-op and Hybrid: the connect entry's story condition from its one call site is yes.
    for (mode = ONLINE_COOP; mode <= ONLINE_HYBRID; mode++) {
        assert(hook(0, B + 0x8383e8, 0x2280, 0, &r) && r == 1);
        // Another condition, another argument or another caller of the same function: the game's own answer.
        assert(!hook(0, B + 0x8383e8, 0x2281, 0, &r) && r == 0x2281);
        assert(!hook(0, B + 0x8383e8, 0x2280, 1, NULL));
        assert(!hook(0, B + 0x123456, 0x2280, 0, NULL));
        // An id this build has no hook for.
        assert(!hook(1, B + 0x8383e8, 0x2280, 0, NULL));
    }
    puts("native ui adapter: ok");
    return 0;
}
