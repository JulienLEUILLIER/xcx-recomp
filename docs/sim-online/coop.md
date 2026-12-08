# Simulated online and co-op

Simulated online and co-op serve two kinds of players. Simulated online is for someone playing alone who wants Mira to
feel lived in. Co-op is for people who want to play together. One setting, **Online mode**, gives each player the
experience they want, and the two can share one session (Hybrid): your division's squad simulated while friends and
private squads are real players. This page is for the author of a co-op add-on and anyone else building real-player
online for the recomp: how the two plug in side by side, which files belong to whom, and how to check that they never
collide.

## The four modes

One row in the F1 menu, **Game > Online > Online mode**, read at start:

| Mode | What the player gets |
|---|---|
| Off (default) | the game's online as shipped (it can't connect offline) |
| Simulated | the Online options simulated online answers, served by it |
| Co-op | the options the co-op add-on registered served by it, the rest the game's |
| Hybrid | the options the add-on registered served by it, Connect to Server and Join Your Division simulated, the rest the game's |

To pick a mode for testing:

- `xcx.ini`, section `[game]`: `online_mode = off | simulated | coop | hybrid` (unset or another value: Off,
  with a log line for another value).
- or the environment variable `XCX_ONLINE_MODE` with the same values, which wins over `xcx.ini`.

Co-op and Hybrid need a co-op add-on to be present: it says so with `online_addon_register` ("The registration call"
below). Until one has registered, `online_coop_available()` (`runtime/online_route.c`) returns 0, and both modes fall
back to Simulated with this log line:
`sim online: online mode coop needs the co-op add-on, which is not present: simulated`. The F1 row lists all four
values; Co-op and Hybrid show "Coming soon" under the value while no add-on has registered.

At every start the log prints the mode in effect and who serves each option, for example:

```text
sim online: online mode simulated: connect=sim quick=sim friends=game create=game passcode=game members=game ...
```

## The routing table

The mode fills one table that routes each Online option to `game` (the shipped offline answer), `sim` (simulated
online) or `ext` (an add-on such as co-op). The code calls it the owner table (`online_route_apply`, `online_owner` in
`runtime/online_route.c`, called at start by `online_owners_init` in `runtime/sim_online.c`; `sim_owns` in
`runtime/sim_online.c`; the options `OPT_*` in `runtime/host.h`).

`ext` in the Co-op and Hybrid columns means: when the add-on registered that option. An option it didn't register
goes to `game` in Co-op, and in Hybrid to `sim` if simulated online serves it, else to `game`.

| Option | What it covers | Off | Simulated | Co-op | Hybrid |
|---|---|---|---|---|---|
| `connect` | Connect to Server, the "logged in" answer | game | sim | ext | sim |
| `quick` | card 1, Join Your Division (Quick Assignment) | game | sim | ext | sim |
| `friends` | card 2, Play with Friends | game | game | ext | ext |
| `create` | card 3, Create Private Squad | game | game | ext | ext |
| `passcode` | card 4, Play in Private Squad | game | game | ext | ext |
| `members`, `social`, `feed`, `tasks`, `nemesis`, `scout` | the squad's records, following, the notices, squad tasks, Global Nemesis, the Scout Console | game | game | ext | ext |

Simulated online answers only `connect` and `quick` in this part (the list `answered` in `runtime/online_route.c`).
An option it doesn't answer stays `game` in Simulated and in Hybrid unless the add-on registered it; each later part
of simulated online adds its options to that list.

- **Each of our answers checks first.** A host function that answers an option starts with `sim_owns(option)`. When the
  option is routed elsewhere it gives the game's own offline answer: a request that fails, a reply that times out, a
  "no". So a hook on the screens above it (the layer jmars125/xcx-recomp#419-#422 work at) sees the game behave as
  shipped and can step in. Three sites serve no single option and apply while the patch set is on, whoever holds the
  squad: "is the online manager up?", Accept and Recruit's not-connected path, and the stand-in sessions a feature opens
  once it is connected. - **The patch set follows the table.** The `sim_online` patch set is on only while some option
  is routed to `sim`, so in Off and Co-op the game's online code runs exactly as shipped. - **Testing a single option.**
  The test key `XCX_ONLINE_OWNERS` (environment only, not read from `xcx.ini`) overrides options one by one, as
  `option:route` pairs: `XCX_ONLINE_OWNERS=quick:game,friends:ext`. An option set to `sim` that simulated online doesn't
  answer still ends up `game`.

## The session: who holds the squad

`online_session()` answers whether the player is in a squad, and whose: `SESSION_NONE`, `SESSION_SIM` (joined through
an option simulated online serves) or `SESSION_EXT` (an add-on's session). An add-on says its session began or ended
with `online_ext_session(1)` / `online_ext_session(0)`; the log shows `sim online: external session began` and
`... ended`. A simulated squad lasts until you go back to the title or load a save from the menu; an add-on's session
ends when it says so.

Both can be on at once (Hybrid: Join Your Division, then the add-on's squad), and `online_session()` then reports the
simulated one: `SESSION_SIM`. So an add-on asks `online_ext_on()` for "is my session on" (1 from
`online_ext_session(1)` to `online_ext_session(0)`), and doesn't test for `SESSION_EXT`.

Three of the game's answers read `online_session()` (`sim_connected`, `sim_user_ok`, `sim_squad_seconds_left` in
`runtime/sim_online.c`): the online manager's "connected" and "same user" queries and the squad's time left. They say
yes for either side's squad, so in Hybrid the game sees "in a squad" whichever side holds it, and doesn't post "squad
will be disbanded" notices to an add-on's squad.

## Wording

Our wording applies only to what simulated online serves (`runtime/sim_text.c`). Five lines of the game's text are
ours: three in the tips table (the Intro to Squads title and page, and the membership line) and two squad screen
messages. The rule: a line is left as the game has it when any option it speaks for (`card_options`) is served by
an add-on (`OWN_EXT`). So the
"join a squad from Connect to Server" message follows `connect`, and "your squad and its members are simulated" is
written only while none of the four squad cards is an add-on's; the tutorial lines speak for no card and are always
ours while simulated online is on. A card routed to co-op never says "simulated". The log line at start says how many
lines were left as the game has them.

## The registration call

A co-op add-on tells simulated online it is present, and which options it serves, with one call at start
(`runtime/online_route.c`, declared in `runtime/host.h`):

```c
typedef struct {
    unsigned size;                                     // sizeof(OnlineAddon) as the add-on built it, so the struct can grow
    const char *name;                                  // for the log and the Online mode row
    unsigned options;                                  // 1u << OPT_* for each Online option served
    int  (*create)(char *passcode, int passcode_cap);  // Create Private Squad: 1 = created, passcode filled in
    int  (*join)(const char *passcode);                // Play in Private Squad: 1 = joined, 0 = failed, 2 = pending
    int  (*friends)(void);                             // Play with Friends: 1 = session started
    void (*leave)(void);                               // the player left the add-on's squad
} OnlineAddon;

int  online_addon_register(const OnlineAddon *addon);  // at start, before the Online mode applies; 1 = accepted
const OnlineAddon *online_addon(void);                 // the registered add-on, for #420's card hooks; NULL without one
void online_ext_session(int on);                       // the add-on's squad began (1) or ended (0)
int  online_session(void);                             // SESSION_NONE / SESSION_SIM / SESSION_EXT, a simulated squad first
int  online_ext_on(void);                              // 1 while the add-on's squad is on: what the add-on gates on
```

What it does:

1. **When.** The Online mode is applied once, in `sim_online_init` (`rt_boot`). An add-on registers before that: from
   its mod's load (`main` starts the mods and waits for them before `rt_boot`; a timed run with `--seconds` or `--shot`
   starts no mods) or from native code before `rt_boot`.
   A call after the mode applied is logged (`online: <name> registered after the Online mode applied: ignored`) and
   returns 0.
2. **What is kept.** A copy of the struct, read up to `size`: an add-on built with a shorter struct gets the fields it
   lacks as zero (NULL handlers), one built with a longer struct (a later version) is read up to the fields this build
   knows. `size` must cover `options`, or the call is refused. `name` is kept as a pointer, so it must outlive the run.
   Option bits this build doesn't have are left out, with a log line. So are Play with Friends, Create Private Squad
   and Play in Private Squad when their handler (`friends`, `create`, `join`) is NULL: the card hooks would have
   nothing to call, so such an option stays with the mode's other owner, and the log says which bits went. One add-on
   at a time: a second call is logged and returns 0.
3. **Then.** `online_coop_available()` says yes, so Co-op and Hybrid apply. The table routes to `ext` only the options
   the add-on registered, and only in Co-op and Hybrid; in Simulated and Off the add-on serves nothing. The log line at
   start shows the routes, and `online: add-on <name> registered, serving friends create passcode` shows what it
   registered.
4. **The handlers.** The squad screen's card hooks (#420) read `online_addon()` and call `create`, `join`, `friends`
   or `leave` for a card routed to `ext`; the hooks and the Lua side are #420's. `create` writes the squad's passcode
   into the card hook's buffer, `passcode_cap` bytes long (the buffer's size, not a player count: the party size stays
   the add-on's own). `create` answers 1 (created), 0 (failed) or 2 (pending: still setting up), and `join` 1 (joined),
   0 (failed) or 2 (pending: still connecting to the host). After a 2, the add-on calls `online_ext_session(1)` once its
   squad is up, so the game sees the squad from that moment, and reports a failure through the card hooks' own report
   call; nothing on our side waits for a second answer. Only the card hooks call the handlers, so the routing doesn't
   change with this.

## Who works on which files

So the two never step on each other:

| Area | Files | Who changes it |
|---|---|---|
| Simulated online | `runtime/sim_online.c`, `runtime/sim_text.c`, `docs/sim-online/` | simulated online |
| Its patch set | `recomp/patches-upd.txt`, set `sim_online` | simulated online |
| The routing table | `runtime/online_route.c` (the table, `online_addon_register`, `online_addon`, `online_coop_available`), `runtime/sim_online.c` (`online_owners_init`, `online_session`, `online_ext_session`, `online_ext_on`), the `OnlineAddon` struct and the `OPT_*` / `OWN_*` / `SESSION_*` enums in `runtime/host.h` | shared: changed together |
| The overlap check | `tests/sim_online_hooks_test.py` | simulated online; reads co-op's catalog |
| Native screen hooks (#419-#422) | their pull requests' files | co-op |
| Co-op's add-on | its own folder, its native provider and Lua mod | co-op |

Before changing the other side's files, ask first. That goes for:
- adding an option to the table (both sides read the enum);
- a new patch site near the online manager or the squad screen;
- text rows either side writes over in memory;
- anything in the shared row above.

A short note in the pull request or the discussion is enough.

## The overlap check with the native screen hooks

The native screen hooks (#419, extended by #420-#422) add checked entry hooks: their generator stops when a code patch
sits on a hooked function's first instruction or on one of the instruction words it checks. Simulated online patches
some of the same functions, so its sites sit inside them: the hook at the entry runs first, and our patch answers only
when the hook doesn't. Two sites are there for this: the squad screen's idle "online available?" (its call to the
manager, main+0xc8880) and the online manager's "logged in" (one instruction in, after the frame push, main+0x4e3ae8).

`tests/sim_online_hooks_test.py` keeps it that way. It reads the hook catalog from `recomp/native_ui.py` (#419) when
that file is in the tree; otherwise it uses a built-in list, the hook entries and checked words as #142 had them. It
fails when a `sim_online` site is a hooked entry or a checked word.

It also checks the text rows, one owner per row. The card hooks (#420, `runtime/message_text.h`) borrow five rows of the
game's text in memory: the main message table (`0xD4EE20D2`) rows `0x12ea`-`0x12ec` and `0x12f1`, and the notice table
(`0x65CE551F`) row `0x23e`. Simulated online rewrites five rows at start (`runtime/sim_text.c`). The test fails when a
`sim_text.c` line lands on a borrowed row. `sim_text.c` keys rows by their id hash and the card hooks by row id, so the
test records the id of each of our lines (in `ROW_IDS`, read once from the game's English text file); a line it has no
id for fails until its id is added. No game files needed:

```text
python tests/sim_online_hooks_test.py
```

## Limits

- `members`, `social`, `feed`, `tasks`, `nemesis` and `scout` are routed in the table, but nothing in this part serves
  them in simulated online; in Hybrid an add-on that registers one of them gets it.
- `online_ext_session` changes the game's "connected", "same user" and time-left answers only while the patch set is
  on (Hybrid). In Co-op the game's own code answers them.
