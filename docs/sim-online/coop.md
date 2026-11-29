# Simulated online and co-op

Simulated online and co-op serve two kinds of players. Simulated online is for someone playing alone who wants Mira to
feel lived in. Co-op is for people who want to play together. One setting, **Online mode**, gives each player the
experience they want, and the two can share one session (Hybrid): your division's squad simulated while friends and
private squads are real players. This page is for the author of a co-op add-on and anyone else building real-player
online for the recomp: how the two plug in side by side, and how to check that they never collide.

## The four modes

One row in the F1 menu, **Game > Online > Online mode**, read at start:

| Mode | What the player gets |
|---|---|
| Off | the game's online as shipped (it can't connect offline) |
| Simulated (default) | the Online options simulated online answers, served by it |
| Co-op | every Online option served by the co-op add-on |
| Hybrid | Join Your Division simulated; Play with Friends and the private squads served by co-op |

`xcx.ini`, section `[game]`: `online_mode = off | simulated | coop | hybrid` (or the environment variable
`XCX_ONLINE_MODE`, which wins). An `xcx.ini` without the key follows the older `sim_online` switch (1 Simulated, 0
Off). Co-op and Hybrid need the add-on to be present: until it can say so, `online_coop_available()`
(`runtime/sim_online.c`) returns 0 and both fall back to Simulated with the log line
`sim online: online mode coop needs the co-op add-on, which is not present: simulated`.

At every start the log prints the mode in effect and who serves each option, for example:

```text
sim online: online mode simulated: connect=sim quick=sim friends=game create=game passcode=game members=game ...
```

## The routing table

The mode fills one table that routes each Online option to `game` (the shipped offline answer), `sim` (simulated
online) or `ext` (an add-on such as co-op): `online_owners_init`, `online_owner`, `sim_owns` in
`runtime/sim_online.c`; the options `OPT_*` in `runtime/host.h`.

| Option | What it covers | Off | Simulated | Co-op | Hybrid |
|---|---|---|---|---|---|
| `connect` | Connect to Server, the "logged in" answer | game | sim | ext | sim |
| `quick` | card 1, Join Your Division (Quick Assignment) | game | sim | ext | sim |
| `friends` | card 2, Play with Friends | game | game | ext | ext |
| `create` | card 3, Create Private Squad | game | game | ext | ext |
| `passcode` | card 4, Play in Private Squad | game | game | ext | ext |
| `members`, `social`, `feed`, `tasks`, `nemesis`, `scout` | the squad's records, following, the notices, squad tasks, Global Nemesis, the Scout Console | game | game | ext | game |

An option simulated online doesn't answer yet stays `game` in Simulated and Hybrid (`answered` in
`runtime/sim_online.c`); each later part of simulated online adds its options there.

- **Each of our answers checks first.** A host function starts with `sim_owns(option)`. When the option is routed
  elsewhere it gives the game's own offline answer: a request that fails, a reply that times out, a "no". So a hook on
  the screens above it (the layer jmars125/xcx-recomp#142 works at) sees the game behave as shipped and can step in.
- **The patch set follows the table.** `sim_online` is on only while some option is routed to `sim`, so in Off and
  Co-op the game's online code runs exactly as shipped.
- **Testing a single option.** The test switch `XCX_ONLINE_OWNERS` overrides options one by one, as `option:route`
  pairs: `XCX_ONLINE_OWNERS=quick:game`.

## The session: who holds the squad

`online_session()` answers whether the player is in a squad, and whose: `SESSION_NONE`, `SESSION_SIM` (joined through
an option simulated online serves) or `SESSION_EXT` (an add-on's session). An add-on says its session began or ended
with `online_ext_session(1)` / `online_ext_session(0)`; the log shows `sim online: external session began` and
`... ended`. A simulated squad lasts until you go back to the title; an add-on's session ends when it says so.

## The overlap check with #142

#142 adds checked entry hooks: its generator stops when a code patch sits on a hooked function's first instruction or
on one of the instruction words it checks. Simulated online patches some of the same functions, so its sites sit one
instruction in, after the function's frame push: the hook at the entry runs first, and our patch answers only when the
hook doesn't. Two sites sit there for this: the squad screen's idle "online available?" (main+0xc8864) and the online
manager's "logged in" (main+0x4e3ae8).

`tests/sim_online_hooks_test.py` keeps it that way. It reads #142's catalog from `recomp/native_ui.py` when that file
is in the tree; otherwise it uses #142's hook entries and checked words as a built-in list. It fails when a
`sim_online` site is a hooked entry or a checked word. No game files needed:

```text
python tests/sim_online_hooks_test.py
```
