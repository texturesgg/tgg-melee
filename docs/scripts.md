# Script mods

A script mod is Luau source the game runs in a sandbox. There's no library and no build, and
the same files work on every platform.

```text
me.combo-counter/
  manifest.json      "script": true
  .luaurc            the editor's @tgg alias (below)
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

## The API

```lua
--!strict
local tgg = require("@tgg")

local state = tgg.state({ landings = 0 })

tgg.on.fighter_land(function(fighter, land)
    if land.press_age < land.window then
        state.landings += 1
    end
end)
```

The API is the C one ([curated.md](curated.md), whose Script column gives each call's name
here), made from the same table:

- **Events:** `tgg.on.<event>(fn)` watches an event. `tgg.change.<event>(fn)` watches it with
  its struct to change, for the events that have something to change: set `dmg.amount` in a
  `tgg.change.fighter_damage` handler and the game uses it. Each handler sees the one before's
  change, in load order, C mods and scripts together. A struct argument is a table of its
  fields; in a `tgg.on` handler it's read-only.
- **Handles:** fighters, players and items are handles, not numbers. A handle's reads are
  properties (`fighter.percent`, `fighter.grounded`) and its writes are methods
  (`fighter:set_percent(0)`). `fighter.number` is the number C has, and
  `tgg.fighter.at(n)` the handle for a number. Handles compare with `==`, work as table keys,
  and go in `state`. No fighter is `nil`.
- **The rest** is in namespaces: `tgg.stage.camera_left()`, `tgg.mode.current()`,
  `tgg.random(6)`.
- **Constants:** `tgg.mode.VS`, `tgg.action.WAIT`, `tgg.check.OFFSCREEN_DAMAGE`.
- Numbers going to the game are checked: a whole number where C takes an `int`, a finite one
  where it takes a `float` (rounded to 32 bits, as the game holds it), a boolean for a
  boolean. A wrong one is an error at that line.
- `tgg.log(text)`, and `tgg.f32(x)` to round a number the way the game would hold it.

`require("@tgg")` gives the same table as the global `tgg`. Use the require: it's what the
editor types.

## What a script uses, and its class

The game reads each file before it runs and lists what it names: every event it watches with
`tgg.on.<event>` or changes with `tgg.change.<event>`, every `tgg.` call and constant, and
every handle method. A script gets exactly that list, nothing more. So:

- `tgg` is used only as `tgg.<name>`: not stored in another variable or indexed with `[...]`.
- `require` takes `"./file"`, a file beside it in `scripts/`, or `"@tgg"` kept in a local.
- `_G`, `getfenv` and `setfenv` aren't there.
- A call for the other file is refused: `tgg.draw.*` in `sim.luau`, `tgg.random` in
  `view.luau`.

The class follows from the list, and the log says why:

```text
mods: me.double-damage: gameplay (changes fighter_damage, sim.luau:2)
mods: me.combo-counter: display
```

- **gameplay:** it changes an event that reaches a match, or calls something that does
  (`tgg.random`, `fighter:set_percent`). It counts toward the mod-set id, which hashes its
  files.
- **display:** anything else. It can't change a match, because it was never handed a way to.
- **offline:** `"class": "offline"` in the manifest. It's off during netplay.

## Sim scripts and `state`

**Top-level variables are constants. Everything that changes between frames is in `state`.**

- `tgg.state(defaults)` is called once, at the top of `sim.luau`. It holds numbers,
  booleans, strings, handles and tables of those, with string, number, boolean or handle
  keys, up to 64 KB.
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
frame on both machines. The log names the mod, the file and the event. A `tgg.change` handler
that leaves a field the wrong type (`dmg.amount = "x"`), or changes one that can't be changed,
faults the same way.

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

## The editor

`mods/api/tgg.luau` is the API as Luau declarations with the reference's docs, made from the
same table. With [luau-lsp](https://github.com/JohnnyMorganz/luau-lsp) and a `.luaurc` that
points `@tgg` at it:

```json
{ "languageMode": "strict", "aliases": { "tgg": "path/to/tgg" } }
```

`tgg.on.` completes the events, a handler's arguments are typed (`land.` lists `press_age`,
`window`, `lag_applies`), `fighter:` completes the methods, hover shows each call's doc with
its phase, whether it changes a match and the events a write may be called from, and
go-to-definition opens the declaration. Under `--!strict`, a misspelled field or a player
passed where a fighter goes is an error.

The editor doesn't know which file is sim and which is view: a sim-only call in `view.luau`
type-checks, and the game and `tgg-script check` refuse it.

In Zed, install the Luau extension; it uses `luau-lsp` from the PATH. Turn its Roblox
features off and use the standard platform (`mods/tests/scripts/.zed/settings.json`):

```json
{
  "lsp": {
    "luau-lsp": {
      "settings": {
        "roblox": { "enabled": false },
        "luau-lsp": { "platform": { "type": "standard" } }
      }
    }
  }
}
```
