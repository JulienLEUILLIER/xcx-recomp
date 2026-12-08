"""Verified XCX DE 2.0.0 hook points of the native Online screens, for Lua mods (docs/mods/05-native-ui-hooks.md).

Each hook is one guest function entry that the generator starts with `if (rt_native_ui_hook(id, c)) return;`. The
runtime (runtime/native_ui_adapter.c) answers a hook only when its caller is the one guarded call (`caller`, the return
address of that call) and a mod registered the matching feature, so a hook never changes any other use of the same
function. Every hooked entry and every guarded call is checked against its original instruction word; another build
gets no hook.
"""

BUILD = 'ec4ed46bbc4a9ebbe7ce0af7a4a8ebbc09e5724a'
SHA256 = '0a9dbf1f3816dd0fab0a08883d538c74d9b9fd7d939cb29aaf0947d71a201026'
BASE = 0x7000000000

# (id, name, function entry, return address of the guarded call), main-relative offsets.
HOOKS = (
    (0, 'connect.story', 0xc89f0, 0x8383e8),    # the story condition 0x2280 of the connect entry's enabled check
)
NAMES = {name: hook_id for hook_id, name, _, _ in HOOKS}
ENTRIES = {entry: f'if (rt_native_ui_hook({hook_id}, c)) return;' for hook_id, _, entry, _ in HOOKS}

# Original instruction words: each hooked function's first instruction, and the bl in front of each guarded return address.
WORDS = {
    0xc89f0: 0xd10203ff,
    0x8383e4: 0x97e24183,
}


def verified(mod):
    """True for the pinned 2.0.0 main, False for any other module or build; a pinned build whose words differ is an error."""
    if mod.name != 'main' or mod.nso.build_id != BUILD:
        return False
    if mod.nso.source_sha256 != SHA256 or mod.base != BASE:
        raise ValueError('Native UI: build identity mismatch')
    for offset, word in WORDS.items():
        if mod.word(mod.base + offset) != word:
            raise ValueError(f'Native UI: instruction mismatch at main+{offset:#x}')
    return True


def entry(mod, address):
    return ENTRIES.get(address - mod.base, '')


def validate_patches(table):
    """A patch on a checked word would change what a hook was checked against: a hooked entry or a guarded call."""
    for off in table.sites.get('main', {}):
        if off in WORDS:
            raise ValueError(f'Native UI: patch at the hooked site main+{off:#x}')
