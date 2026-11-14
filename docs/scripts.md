# Script mods

A script mod is Luau source the game runs in a sandbox. There's no library and no build, and
the same files work on every platform.

```text
me.combo-counter/
  manifest.json      "script": true
  scripts/
    sim.luau         optional: runs in the simulation, every logic frame and every re-run
    view.luau        optional: runs once per shown frame
    *.luau           other files, pulled in with require("./name")
```

```json
{
  "api": "tgg-melee/0",
  "id": "me.combo-counter",
  "version": "1.0.0",
  "script": true
}
```

The game API scripts get comes from the same table as C's ([curated.md](curated.md)). Until
it's generated for scripts, they have `tgg.on`, `tgg.change`, `tgg.state`, `tgg.log`,
`tgg.f32`, `tgg.random` and `tgg.random_float`. Event arguments are fighters as numbers, and
`nil` for a struct.

## What a script uses, and its class

The game reads each file before it runs and lists what it names: every event it watches with
`tgg.on("name", fn)` or changes with `tgg.change("name", fn)`, and every `tgg.` call. A
script gets exactly that list, nothing more. So:

- An event's name is a literal string.
- `tgg` is used only as `tgg.<name>`: not stored in a variable or indexed with `[...]`.
- `require` takes `"./file"`, a file beside it in `scripts/`.
- `_G`, `getfenv` and `setfenv` aren't there.

The class follows from the list, and the log says why:

```text
mods: me.double-damage: gameplay (changes fighter_damage, sim.luau:2)
mods: me.combo-counter: display
```

- **gameplay:** it changes an event that reaches a match, or calls something that does
  (`tgg.random`). It counts toward the mod-set id, which hashes its files.
- **display:** anything else. It can't change a match, because it was never handed a way to.
- **offline:** `"class": "offline"` in the manifest. It's off during netplay.

## Sim scripts and `state`

**Top-level variables are constants. Everything that changes between frames is in `state`.**

```lua
local state = tgg.state({ landings = 0 })

tgg.on("fighter_land", function(fighter, land)
    state.landings += 1
end)
```

- `tgg.state(defaults)` is called once, at the top of `sim.luau`. It holds numbers,
  booleans, strings and tables of those, with string, number or boolean keys, up to 64 KB.
- The game writes `state` out before every save and checksum, and rebuilds it after every
  restore and at the start of every logic frame. A rollback puts it back, and both machines
  compare it.
- Assigning to a top-level variable from a function is refused when the file is read.
- Once `sim.luau` has loaded, every table its functions can reach is frozen, except `state`.
  Changing one is an error at that line.
- `math.random`, `os`, `debug`, `coroutine`, `collectgarbage` and the clock aren't there. Math
  gives the same bits on every platform.

## Faults and budgets

When a sim script errors, runs past its budget or past its memory, its mod is switched off
until the match ends. The switch is in the mod's rolled-back state, so it happens on the same
frame on both machines. The log names the mod, the file and the event.

| | Budget |
|---|---|
| A sim script, per logic frame | 5,000 interpreter safepoints, about 0.25 ms. Counted, not timed |
| A view script, per event | 2 ms by the clock |
| Memory | 4 MB per sim state, 16 MB per view state |

`TGG_SCRIPT_STATS=1` logs each script mod's time per frame, save and restore, its safepoints
and its state's size when the game quits.

## Refused

A script mod is refused, with the line, when:

- a file isn't source text: bytecode is refused;
- it uses a name that isn't in the list, or `tgg` some other way than `tgg.<name>`;
- a sim file assigns to a top-level variable from a function, or any file assigns a global;
- its manifest names an `entry`, or it ships a library;
- a file doesn't parse or its top level fails.

`tgg-script check <mod folder>` gives the same answer without the game, and `tgg-script run
<mod folder>` runs its `tick` handlers twice from each saved state to show they agree.
