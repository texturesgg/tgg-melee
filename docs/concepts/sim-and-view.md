---
title: Script mods
label: Sim and view
description: How sim.luau and view.luau work, rolled-back state, classes, data files, and sandbox budgets.
---

# Script mods

A script mod is Luau source run in tgg-melee's built-in sandbox. There is no native library to compile, hot reload works while the game runs, and the same files run on Windows, macOS, and Linux.

```text
me.combo-counter/
  manifest.json      "script": true
  .luaurc            @tgg alias for editor types
  scripts/
    sim.luau         optional: simulation code (every logic frame and rollback re-run)
    view.luau        optional: presentation code (once per displayed frame)
    *.luau           helper modules loaded with require("./name")
```

```json
{
  "api": "tgg-melee/1",
  "id": "me.combo-counter",
  "version": "1.0.0",
  "script": true
}
```

Create a runnable starter with `tgg mod new my-mod` (templates: `--template rule`, `hud`, or `screen`).

## When to write C

Prefer Luau unless your mod needs one of these:

- patching a game function directly (hooks or replacements)
- the game's own C headers and internal structs (the game tier)
- raw sockets or filesystem access outside the mod's data folder
- something the curated API does not expose yet

Native C mods require per-platform builds and manual review. If the curated API is missing something you need, [open an issue](https://github.com/texturesgg/texturesgg/issues/new). Start a C mod with `tgg mod new --native`.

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

Script mods use the same curated API as C ([curated.md](../reference/curated.md), see the **Script** column):

- **Events:** `tgg.on.<event>(fn)` observes an event (read-only struct tables). `tgg.change.<event>(fn)` receives a writable table so edits (like `dmg.amount *= 1.5`) apply immediately. Handlers run in mod load order across both C mods and scripts ([manifest.md](../reference/manifest.md#ids)).
- **Handles:** fighters, players, and items are typed handles (not raw ints). Read properties (`fighter.percent`, `fighter.grounded`) and call mutating methods (`fighter:set_percent(0)`). Handles support `==`, work as table keys, and can live inside `state`. Missing handles are `nil`.
- **Namespaces & constants:** `tgg.stage.camera_left()`, `tgg.mode.current()`, `tgg.random(6)`, `tgg.mode.VS`, `tgg.action.WAIT`, `tgg.check.OFFSCREEN_DAMAGE`.
- **Snapshots (`view.luau` only):** `tgg.snapshot.save()` captures match state (`nil` outside a match or online), `tgg.snapshot.load(s)` restores it (`tgg.snapshot.OK` or an error code), and `tgg.snapshot.free(s)` releases it (up to 32 live snapshots per mod).
- **Checked types & 32-bit floats:** arguments are validated against C types (integers, finite 32-bit floats, booleans). Use `tgg.f32(0.8)` when comparing against game floats so precision matches C's `0.8f` (`tgg-script check` warns on unrounded float literals).
- **Logging & cross-boundary messages:** `tgg.log(text)` writes to the log; `tgg.post(value)` sends a finalized event value from `sim.luau` to `view.luau`'s `tgg.on.posted`.

Always use `local tgg = require("@tgg")` rather than the global `tgg` so your editor gets full types.

## What a script uses, and its class

Before running a script, the loader statically scans every `tgg.*` call, constant, event subscription, and handle method it references, and grants only those capabilities:

- Access `tgg` directly as `tgg.<name>` (do not alias `tgg` or index it dynamically with `[...]`).
- `require` accepts only `"./file"` (sibling files in `scripts/`) or `"@tgg"`.
- `_G`, `getfenv`, and `setfenv` are absent.
- Cross-phase calls are refused at load (`tgg.draw.*` in `sim.luau`, `tgg.random` in `view.luau`).
- Calling a write method inside an event that disallows it is refused at load (or raises a runtime error if called via a helper).

From that scan, the loader assigns the mod's netplay class automatically:

```text
mods: me.double-damage: gameplay (changes fighter_damage, sim.luau:2)
mods: me.combo-counter: display
```

- **gameplay:** changes a match event or calls a match-mutating API (`tgg.random`, `fighter:set_percent`, etc.). Counts toward the netplay mod-set id.
- **display:** read-only plus presentation (`hud_draw`, local screens). Free in netplay because it has no write capabilities.
- **offline:** `"class": "offline"` in `manifest.json`. Disabled automatically during netplay.

## Sim scripts and `state`

**Top-level locals in `sim.luau` are constants. All mutable simulation data lives in `state`.**

- Call `tgg.state(defaults)` once at the top level of `sim.luau`. `state` holds numbers, booleans, strings, handles, and nested tables of those (up to 64 KB).
- The runtime serializes `state` into rollback snapshots and netplay checksums, and restores it automatically on rollback.
- Assigning to a top-level local from inside a function is rejected at load.
- After top-level load finishes, every reachable table other than `state` is frozen; mutating one raises an error.
- Nondeterministic stdlib APIs (`math.random`, `os`, `debug`, `coroutine`, `collectgarbage`) are removed, and math produces identical bits across platforms.

## View scripts

`view.luau` runs once per displayed frame and never during rollback re-runs, so plain locals work normally for UI timers, animations, and caches.

- `tgg.state(defaults)` in `view.luau` returns a read-only snapshot of `sim.luau`'s `state` from the last logic frame (share a `defaults` module so types stay in sync).
- `tgg.on.advance` runs before each new logic frame (never on re-runs); `tgg.frame()` is the current frame and `tgg.frame_final()` is the latest confirmed frame.
- `tgg.post(value)` from `sim.luau` delivers `value` to `tgg.on.posted(fn)` in `view.luau` exactly once when its frame becomes final (up to 4 KB per post, 256 queued over 600 frames; rolled-back posts are discarded automatically).
- `tgg.on.frame` runs once per displayed frame; `tgg.on.hud_draw` draws overlays.
- `tgg.on.init` runs once at startup after saved settings load (use it for `tgg.control.boot_mode` or anything needing player settings).

## Settings

Declare script settings in `manifest.json` and read them via `tgg.settings.<key>` (see [Settings](../guides/settings.md)):

```json
"settings": [
  { "key": "where", "label": "Show it", "choices": ["Training Mode", "Every match"],
    "default": "Training Mode", "local": true },
  { "key": "rate", "label": "Show the rate", "default": true, "local": true },
  { "key": "size", "label": "Size", "default": 20, "min": 10, "max": 40 }
]
```

Mark presentation-only settings `"local": true` so they stay out of the netplay mod-set id. Referencing an undeclared key is refused at load.

## Drawing

`tgg.draw.*`, `tgg.image.*`, and `tgg.sound.*` are available in `view.luau` (see [Drawing](../guides/hud.md) for the full reference):

- **Coordinates & color:** 640x480 screen space (`tgg.draw.bounds()` for widescreen edges); colors are `{ r, g, b, a? }` with `a` defaulting to 255; clip with `tgg.draw.clip(rect)` / `tgg.draw.clip()`.
- **Primitives:** `rect`, `line`, `triangle`, `polygon`, `circle`, and `*_outline` variants (up to `tgg.draw.MAX_SHAPES`, 2000 per frame).
- **Text & images:** `text`, `text_width`, `text_fit`, `text_fit_end`; `tgg.image.stock_icon`, `stage`, `stage_name`, `asset("path.png")` drawn via `tgg.draw.image`.
- **World space & tint:** `world_to_screen`, `world_line`, `world_box`, `fighter_tint`, and `tgg.stage.blast_zone_*()` / `camera_*()`.
- **Local audio:** `tgg.sound.play(id, volume, pan)` and `tgg.sound.menu(kind)`.

Set `TGG_DRAW_TRACE=<file>` to log draw calls per frame (used by `tools/replay-harness/draw-compare.sh`).

## Screens, menus and input

Register screens and menu items at top-level load. Screens added in `view.luau` are local; screens added in `sim.luau` are shared online modes ([below](#modes-that-play-online)). See [Screens](../guides/screens.md) and [Input](../guides/input.md) for details.

```lua
local drills = tgg.screen.add("drills", {
	title = "Drills",
	enter = function(from_match) end,
	frame = function() end,
	draw = function() end,
	leave = function() end,
})

tgg.menu.add("main/drills", {
	label = "Drills",
	description = "Practice one thing at a time.",
	after = "main/vs",
	screen = drills, -- or action = function() ... end, or submenu = "..."
})
```

`tgg.menu.change("main/vs", {...})` edits an existing menu item, `tgg.screen.open(screen)` opens a screen programmatically, and `tgg.menu.keyboard(fn)` prompts for text input.

## Matches

A `tgg.Match` is a plain table you can edit, store in `state`, or pass to `tgg.match.play`:

```lua
local match = tgg.match.new()
match.stage = "melee/final-destination"
match.stocks, match.time, match.items = 4, 480, -1
match.players[1] = { kind = tgg.player.HUMAN, character = "melee/fox", costume = 0, team = 0, cpu_level = 0 }
match.players[2] = { kind = tgg.player.CPU, character = "melee/falco", costume = 0, team = 0, cpu_level = 9 }
local ok, why = tgg.match.play(match)
```

- `tgg.match.play(match)` starts a match from a screen (returns `false, reason` if invalid or no screen is active).
- `tgg.match.choose(how, done)` opens Melee's character select (and stage select unless `how.stage` is set) and passes the chosen `Match` (or `nil`) to `done`.
- `tgg.control.boot_match(match)` boots directly into a match from `tgg.on.init`.
- `tgg.match.current()` returns the active match table (or `nil`).
- `tgg.match.missing(match)` returns the first missing character/stage content id, or `nil`.

Omitted fields keep their defaults; leave `match.rest` untouched so hidden fields (handicaps, item switches) round-trip within a run. Invalid values raise an error at the call site.

## Modes that play online

A custom online mode is a shared screen registered in `sim.luau` (`enter`, `frame`, `leave`) paired with a matching `draw` screen in `view.luau`. Offline it runs identically with local controllers. See [`script-first-to-3`](../../mods/examples/script-first-to-3) for a complete example:

```lua
-- sim.luau
tgg.screen.add("first-to-3", {
	title = "First to 3",
	enter = function(from_match) end,
	frame = function() end,
})

-- view.luau
local screen = tgg.screen.add("first-to-3", { draw = function() end })
tgg.menu.add("main/first-to-3", { label = "First to 3", after = "main/vs", screen = screen })
```

Shared code (shared screen callbacks and their `choose` callbacks) uses:

- `tgg.session.menu_input(player)`: deterministic menu input for `player` on this shared tick.
- `tgg.session.random(n)`: deterministic `0 .. n - 1` for shared screens (use `tgg.random` inside matches).
- `tgg.match.play`, `tgg.match.choose`, and `tgg.screen.close`: synchronized across all peers.

`tgg.session.players()` works anywhere; `tgg.session.me()` and `tgg.session.name(player)` are `view.luau`-only. Keep mode state in `state`; the runtime exchanges state hashes before every match and every 30 shared ticks, exiting cleanly to the main menu if peers diverge or a script faults.

## Calling a native mod

From `view.luau`, `tgg.mod(id)` returns a table of exported functions from a loaded non-gameplay (offline or display) native mod, or `nil` if not loaded:

```lua
local practice = assert(tgg.mod("tgg.practice-stage"))

tgg.menu.add("practice/lcancel", {
	label = "L-cancel",
	action = function()
		practice.start("tgg.lcancel-drill", "melee/final-destination", false, false)
	end,
})
```

List required native mods in `depends`, or check `tgg.mod(id) ~= nil` inside `tgg.on.init` for optional integrations. Native mods declare script exports in `assets/script-api.json`:

```json
{
  "functions": [
    {
      "name": "reset",
      "export": "practice_reset@1",
      "returns": "bool",
      "params": [["say", "bool"]],
      "doc": "Puts the match back to the reset point. True if there was one."
    }
  ]
}
```

Supported types are `int`, `bool`, `float`, `string`, and `void` return (up to 4 parameters). Passed strings are valid only during the call; returned strings are copied (`NULL` becomes `nil`).

## The data folder

`tgg.data` (`view.luau` only) stores mod-owned files under `mod-data/<id>/` in the game's data folder:

- `tgg.data.read(name)` returns contents or `nil`.
- `tgg.data.write(name, text)` atomically writes up to 1 MB.
- `tgg.data.list()` and `tgg.data.remove(name)`.

Filenames allow `a-z`, `0-9`, `.`, `-`, `_` (up to 64 chars, no trailing `.`, no Windows device names). Folder quota: 16 MB across 1024 files.

## Hot reload

`tgg mod dev` sets `TGG_SCRIPT_DEV=<id>` and watches `scripts/` every displayed frame:

- **`view.luau`** reloads on the next displayed frame (resetting its locals).
- **`sim.luau`** reloads on the next logic frame, migrating `state` (new default keys are added, removed keys are dropped).
- Compile/load errors appear on screen while the previous working version keeps running.
- Adding/removing files, changing netplay class, or adding screens/menu entries requires restarting the game. Gameplay scripts do not hot-reload during netplay.

## Faults and budgets

If `sim.luau` throws an error, writes an invalid field in `tgg.change`, or exceeds its frame or memory budget, the mod is disabled until the match ends (tracked in rolled-back state so both peers disable on the same frame).

| Scope | Budget |
|---|---|
| `sim.luau`, per logic frame | 5,000 interpreter safepoints (~0.25 ms, deterministic count) |
| `view.luau`, per event | 2 ms wall clock |
| Memory | 4 MB sim state, 16 MB view state |

`tgg mod dev` logs busiest-frame safepoint usage and warns past 50%. Set `TGG_SCRIPT_STATS=1` to print per-frame timing, save/restore, and state-size summaries on exit.

## Refused

A script mod is refused at load (with file and line) if:

- a file contains compiled bytecode instead of Luau source;
- it references an unknown `tgg` member or aliases/indexes `tgg` dynamically;
- `sim.luau` mutates a top-level local from a function, or any file assigns a global;
- it ships a native library alongside `"script": true`;
- it requires a newer mod API version than the installed port;
- a file fails to parse or errors during top-level load.

Offline CLI tools in the SDK (`tools/tgg-script`):

- `tgg-script check <dir>`: runs the loader's static checks without launching the game.
- `tgg-script run <dir>`: runs `tick` handlers twice from saved states to verify determinism and report peak safepoints.
- `tgg-script pack <dir>`: prints the class, minimum API version, and capabilities recorded by `tgg mod build`.

## The editor

`tgg mod new` and `tgg mod dev` copy the SDK's `luau/tgg.luau` type declarations into `build/tgg.luau` and point `.luaurc` at it:

```json
{ "languageMode": "strict", "aliases": { "tgg": "build/tgg" } }
```

With [luau-lsp](https://github.com/JohnnyMorganz/luau-lsp) and `--!strict`, you get event/method autocomplete, inline docs, and strict type checks. (Note: `luau-lsp` does not distinguish `sim.luau` from `view.luau`; phase mismatches are caught by `tgg-script check` and the game.)

In Zed, install the Luau extension and disable Roblox mode (`.zed/settings.json`, included in the starter templates):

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
