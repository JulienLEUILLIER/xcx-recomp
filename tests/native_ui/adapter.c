// The native Online-screen hooks on a fake caller: the real adapter and registry, no game bytes and no generated code.
#include "host.h"
#include "mod_native_ui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
const char rt_game_name[] = "2.0.0";
#define B 0x7000000000ull
static int hook(unsigned id, uint64_t caller, uint64_t x0, uint64_t x1, uint64_t *result) {
    Cpu c = {0};
    c.x[0] = x0; c.x[1] = x1; c.x[30] = caller;
    int r = rt_native_ui_hook(id, &c);
    if (result) *result = c.x[0];
    return r;
}
int main(void) {
    uint64_t r;
    mod_native_ui_reset();
    mod_native_ui_support(1);
    // No registration: the game's own answer.
    assert(!hook(0, B + 0x8383e8, 0x2280, 0, &r) && r == 0x2280);
    ModNativeUi req = {0};
    strcpy(req.owner, "alpha");
    req.features = MOD_NATIVE_ONLINE_ENTRY;
    assert(!mod_native_ui_register(&req));
    assert(!strcmp(mod_native_ui_register(&req), "full"));
    // The connect entry's story condition from its one call site: yes.
    assert(hook(0, B + 0x8383e8, 0x2280, 0, &r) && r == 1);
    // Another condition, another argument or another caller of the same function: the game's own answer.
    assert(!hook(0, B + 0x8383e8, 0x2281, 0, &r) && r == 0x2281);
    assert(!hook(0, B + 0x8383e8, 0x2280, 1, NULL));
    assert(!hook(0, B + 0x123456, 0x2280, 0, NULL));
    // An id this build has no hook for.
    assert(!hook(1, B + 0x8383e8, 0x2280, 0, NULL));
    // Invalidated (the mods stopped): no answer, and no new registration.
    mod_native_ui_invalidate();
    assert(!hook(0, B + 0x8383e8, 0x2280, 0, NULL));
    assert(!strcmp(mod_native_ui_register(&req), "full"));
    mod_native_ui_reset();
    assert(!strcmp(mod_native_ui_register(&req), "unsupported"));
    puts("native ui adapter: ok");
    return 0;
}
