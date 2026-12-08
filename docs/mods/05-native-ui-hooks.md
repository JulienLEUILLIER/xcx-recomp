# 05 · Native Online screens v1

A loaded Lua mod can ask the game to reuse its own Online screens as the front end of the mod. This version has one feature: the **connect entry** of the Online menu can be chosen before the story would allow it. The game draws and runs the screens; the mod never touches game memory.

This works only on XCX DE 2.0.0, whose code the generator checks before it adds the hooks (`recomp/native_ui.py`). On any other build `register` returns `nil,'unsupported'` and the game behaves exactly as before.

**No game text lives in this repository.** Docs, comments and tests describe the game's windows in plain words instead of quoting them. Please keep it that way.

## Register during init

Call after `host.settings.register`, from `init` (or the startup table the host passes to it):

```lua
local ok,reason=host.native_ui.register {
 version=1,
 online_entry=true
}
if not ok then host.log('Native Online screens unavailable: '..reason) end
```

| Field | Meaning |
| --- | --- |
| `version` | Must be `1`. Anything else returns `nil,'unsupported'`. |
| `online_entry` | `true` lets the connect entry be chosen before the story would normally allow it. |

At least one feature must be requested. A successful call returns `true`; an expected rejection returns `nil,reason`:

| Reason | Meaning |
| --- | --- |
| `unsupported` | Unknown version, or not the 2.0.0 build with the checked hooks |
| `full` | Another mod already holds the single native-screen registration |
| `unavailable` | Called outside init, or the host is shutting down |

A malformed value (a non-boolean `online_entry`, or a request that names nothing) raises a protected Lua error and faults the owner. There is one registration per process, no unregister, and it is claimed first come, first served, like the menu row.

## What it changes

The connect entry's enabled check asks the game whether one story condition is met. While a mod holds `online_entry`, that one question, from that one call site, is answered with yes. Every other use of the same function keeps the game's answer. Nothing is written to the save, and no story flag is set: the answer disappears with the registration.

What happens after the entry is chosen is the game's own code. Offline, the game's connect flow refuses as it always does, unless Online mode answers it (Game > Online).

## For maintainers

`recomp/native_ui.py` lists the hooks (id, function entry, the return address of the one guarded call) and the instruction words checked at each. The generator starts each hooked function with `if (rt_native_ui_hook(id, c)) return;`; another build gets no hook, and a code patch on a checked word stops the generation (`recomp/hook_checks.py`). `runtime/native_ui_adapter.c` answers only when the caller is the listed call site and a registration holds the feature. The registry is `runtime/mod_native_ui.c`. Tests: `python tests/native_ui/check.py [--sanitize]` and `tests/hook_sites_test.py`.
