# Simulated online: settings

In the F1 menu, **Game** tab, **Online** group, and in `xcx.ini`, section `[game]`.

| Row | `xcx.ini` | Values | Default | Applies |
|---|---|---|---|---|
| Online mode | `online_mode` | `off`, `simulated`, `coop`, `hybrid` | `simulated` | at the next start |

## Online mode

- **Simulated:** Connect to Server works and Join Your Division puts you in a squad simulated on this computer. The
  other squad options (Play with Friends, the private squads) give the game's offline answers until the parts that
  fill them are in.
- **Off:** online play as the game has it. Connect to Server says it can't connect, no simulated squad exists, and
  none of simulated online's files is read or written.
- **Co-op** and **Hybrid** are for a co-op add-on that plays with real people ([coop.md](coop.md)). All four values
  are listed; without an add-on, Co-op and Hybrid show "Coming soon" under the value and run as Simulated. Hybrid keeps
  your division's squad simulated while friends and private squads go to the add-on.
- The mode is read once at start: switching mid-session would leave the game's text and its online state half one way
  and half the other.
- An older `xcx.ini` with only `sim_online = 0` or `1` still works: 0 means Off, 1 Simulated.
