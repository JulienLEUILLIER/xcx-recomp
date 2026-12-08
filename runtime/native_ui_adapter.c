// Guest side of the native Online-screen hooks for the pinned XCX DE 2.0.0 build. The generator (recomp/native_ui.py)
// puts `rt_native_ui_hook(id, c)` at the entry of each checked function; a hook answers only when its caller is the exact
// call site named below and a mod holds the matching registration. Otherwise the original function runs. No guest
// pointer is kept.
#include "host.h"
#include "mod_native_ui.h"
#include <string.h>
extern const char rt_game_name[];
#define MAIN 0x7000000000ull
enum { HOOK_STORY };
// recomp/native_ui.py hooks only the 2.0.0 main it checked; any other game has no hook to answer.
int rt_native_ui_capable(void) { return !strcmp(rt_game_name, "2.0.0"); }
int rt_native_ui_hook(unsigned id, Cpu *c) {
    if (!rt_native_ui_capable()) return 0;
    unsigned features = mod_native_ui_features();
    switch (id) {
    case HOOK_STORY:
        // The connect entry's enabled check (+838324) asks the story condition 0x2280; only that call is answered, with yes.
        if (!(features & MOD_NATIVE_ONLINE_ENTRY) || c->x[0] != 0x2280 || c->x[1] != 0 || c->x[30] != MAIN + 0x8383e8) return 0;
        c->x[0] = 1;
        return 1;
    }
    return 0;
}
