# Simulated online and your saves

Turning simulated online off, or going back to a build without it, leaves a save that loads and plays normally:
simulated online writes nothing of its own into the game's save data. Paths are shown for a game in `E:\XCX\`;
`<profile>` is the game's profile folder.

## The rules

1. **Nothing of ours goes into the game's save data.** What simulated online needs to remember lives in files of its
   own in the profile. The game's flags and marks are never borrowed.
2. **Missing or broken files of ours mean a fresh start, never a broken game.** Each file is read with checks; one
   that fails them is ignored and made again.
3. **Off means off.** With Online mode Off, none of our files is read or written and none of our patches is active.

## Per player: the profile

`<profile>\sim-online\`:

| File | Holds | Why per player |
|---|---|---|
| `common_ms.bdat` | the game's English text with our sentences in, made at every start from the player's own copy | rebuilt each start, never read by a build without simulated online |
