// What a mod asked of the native Online screens (docs/mods/05-native-ui-hooks.md): its id and the features it wants.
// No guest or controller pointer enters the registry.
#pragma once
#include <stdint.h>
enum { MOD_NATIVE_ONLINE_ENTRY = 1 };
typedef struct {char owner[65]; unsigned features; uint64_t epoch;} ModNativeUi;
void mod_native_ui_reset(void);
void mod_native_ui_support(int available);
// NULL on success, otherwise "unsupported" (not the 2.0.0 build with the checked hooks), "full" (another mod holds the
// one registration) or "unavailable" (the registry was invalidated).
const char *mod_native_ui_register(const ModNativeUi *request);
// The features of the registered request, readable without a lock from the guest UI thread; 0 when none.
unsigned mod_native_ui_features(void);
void mod_native_ui_invalidate(void);
