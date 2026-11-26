---
title: Sim and view
label: Sim and view
description: How sim.luau and view.luau split simulation logic from presentation, share rolled-back state, and hot reload.
---

A Luau script mod runs in tgg-melee's built-in sandbox with no compiler, hot reload while the game runs, and identical behavior on Windows, macOS, and Linux.

```text
me.combo-counter/
  manifest.json      "script": true
  .luaurc            @tgg alias for editor types
  scripts/
    sim.luau         optional: simulation code (every logic frame and rollback re-run)
    view.luau        optional: presentation code (once per displayed frame)
    *.luau           helper modules loaded with require("./name")
```

Every script loads the runtime API with `local tgg = require("@tgg")`.

## Two scripts, two jobs

Rollback netplay saves the game's state, restores it when a remote input differs from the guess, and re-runs those frames. To keep mods deterministic without forcing UI code to roll back, scripts split into two files:

- **`scripts/sim.luau`** runs during match logic frames and rollback re-runs (and on lockstep ticks of a shared online screen). It reads match state, edits events with `tgg.change.*`, and stores all mutable values in `tgg.state(...)`. It cannot draw, read files, or see local viewer input.
- **`scripts/view.luau`** runs once per displayed frame on the local machine and never during rollback re-runs. It draws overlays (`hud_draw`), drives local menus and screens, reads local keyboard/controller input, plays local sounds, reads/writes `tgg.data`, and keeps normal Luau locals for timers and caches.

You only need the files your mod uses: a rule mod often has only `sim.luau`, while a local menu or play-time tracker often has only `view.luau`.

## Crossing the boundary

`view.luau` can read what `sim.luau` computed in two ways.

### Reading `state` from `view.luau`

Calling `tgg.state(defaults)` in `view.luau` returns a read-only copy of `sim.luau`'s `state` from the most recent logic frame. Put the defaults in a shared helper module so both files stay in sync:

```luau tab="scripts/defaults.luau" title="scripts/defaults.luau"
--!strict
return {
	hits = 0,
}
```

```luau tab="scripts/sim.luau" title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")
local state = tgg.state(require("./defaults"))

tgg.on.match_setup(function()
	state.hits = 0
end)

tgg.on.fighter_damaged(function(fighter)
	if not fighter.follower then
		state.hits += 1
	end
end)
```

```luau tab="scripts/view.luau" title="scripts/view.luau"
--!strict
local tgg = require("@tgg")
local state = tgg.state(require("./defaults"))

local WHITE = { r = 255, g = 255, b = 255 }

tgg.on.hud_draw(function()
	if tgg.in_match() then
		tgg.draw.text(24, 24, 16, WHITE, tgg.align.LEFT, `hits: {state.hits}`)
	end
end)
```

### Posting confirmed events with `tgg.post`

When `view.luau` needs a one-shot notification (playing a sound or writing a record to `tgg.data` once per hit, never duplicated on rollback), call `tgg.post(value)` from `sim.luau` and listen with `tgg.on.posted(fn)` in `view.luau`:

- Each posted value waits until its logic frame is final (cannot be rolled back), then arrives in `tgg.on.posted` in frame order.
- If a rollback discards that frame, its queued posts are dropped automatically.
- `tgg.post` accepts the same value types as `tgg.state`, up to 4 KB per post (256 queued over 600 frames).

`tgg.frame()` returns the current logic frame (`0` on the match's first frame, `-1` outside a match or without rollback), and `tgg.frame_final()` (`view.luau` only) returns the newest frame that can no longer roll back.

## Lifecycle hooks in `view.luau`

- `tgg.on.init`: runs once at startup after saved settings load. Call `tgg.control.boot_mode` or `tgg.control.boot_match` here.
- `tgg.on.advance`: runs once before each new logic frame (never on rollback re-runs).
- `tgg.on.frame`: runs once per displayed frame in every scene, even while paused with `tgg.control.pause`.
- `tgg.on.hud_draw`: runs once per displayed frame after the scene draws. Issue `tgg.draw.*` calls here.
- `tgg.on.quit`: runs when the game exits; flush pending `tgg.data.write` calls here.

## Calling a native mod

From `view.luau`, `tgg.mod(id)` returns a table of exported functions from a loaded non-gameplay (`display` or `offline`) native mod, or `nil` if it is not loaded:

```luau
local practice = tgg.mod("tgg.practice-stage")
if practice ~= nil then
	practice.reset(true)
end
```

List required native mods in `depends`, or check for `nil` inside `tgg.on.init` for optional integrations. Native mods declare their exported functions in `assets/script-api.json` (`int`, `bool`, `float`, `string`, and `void` return, up to 4 parameters). Scripts never call native functions from `sim.luau` so gameplay changes stay inside the curated API.

## Hot reload

`tgg mod dev` sets `TGG_SCRIPT_DEV=<id>` and watches `scripts/` on every displayed frame:

- **`view.luau`** reloads on the next displayed frame (resetting its locals).
- **`sim.luau`** reloads on the next logic frame, migrating `state` (new default keys are added, removed keys are dropped).
- Syntax or load errors appear on screen while the previous working version keeps running.
- Adding or removing files, changing netplay class, or adding screens/menu entries requires restarting `tgg mod dev`. Gameplay scripts do not hot reload during netplay.

## When to write C

Prefer Luau unless your mod needs one of these:

- patching a game function directly (hooks or replacements)
- the game's own C headers and internal structs (the game tier)
- raw sockets or filesystem access outside the mod's data folder
- something the curated API does not expose yet

Native C mods require per-platform builds and manual review. If the curated API is missing something you need, [open an issue](https://github.com/texturesgg/texturesgg/issues/new). To start a C mod, see [Getting started with C mods](../native/quickstart.md).

## Related

- [Events](events.md): event order, `tgg.on` vs `tgg.change`, and why state resets in `match_setup`.
- [State and rollback](state.md): rolled-back `state`, frozen locals, and determinism.
- [Netplay classes](netplay-classes.md): how the loader assigns `gameplay`, `display`, and `offline`.
- [The sandbox](sandbox.md): static checks, budgets, and fault handling.
