// Guest side of the native Online-screen hooks for the pinned XCX DE 2.0.0 build. The generator (recomp/native_ui.py)
// puts `rt_native_ui_hook(id, c)` at the entry of each checked function, and only in the 2.0.0 main it verified. A hook
// answers only when its caller is the exact call site named below and the Online mode in effect asks for it. Otherwise
// the original function runs. No guest pointer is kept.
#include "host.h"
#define MAIN 0x7000000000ull
enum { HOOK_STORY };
int rt_native_ui_hook(unsigned id, Cpu *c) {
    // Every call to the game's flag reader comes through here: the caller test goes first.
    if (id != HOOK_STORY || c->x[30] != MAIN + 0x8383e8) return 0;
    // The connect entry's enabled check (+838324) asks the story condition 0x2280; only that question is answered.
    if (c->x[0] != 0x2280 || c->x[1] != 0) return 0;
    // Co-op and Hybrid only (online_mode() is Simulated when no add-on registered). Off and Simulated keep the story gate.
    int mode = online_mode();
    if (mode != ONLINE_COOP && mode != ONLINE_HYBRID) return 0;
    c->x[0] = 1;
    return 1;
}
