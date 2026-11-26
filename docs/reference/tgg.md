---
title: "tgg (core)"
label: "tgg (core)"
description: "Core tgg.* script helpers (state, settings, logging, frame numbers, random numbers, and mod interop) plus editor type definitions."
---

Every script loads the runtime API with `local tgg = require("@tgg")`.

> [!TIP]
> Download [`tgg.luau`](../../mods/api/tgg.luau) for Luau autocomplete, type checking, and hover documentation in `luau-lsp`. `tgg mod new` and `tgg mod dev` copy it into `build/tgg.luau` automatically.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.state`](#state) | `sim.luau` or `view.luau` | Declares `sim.luau`'s rolled-back state with its starting values. Call once at the top of `sim.luau` with numbers, booleans, strings... |
| [`tgg.settings`](#settings) | `sim.luau` or `view.luau` | The mod's settings table, keyed by the names declared in `manifest.json` under `"settings"`: toggles are booleans, integers are numbers... |
| [`tgg.log`](#log) | `sim.luau` or `view.luau` | Writes a line to the game's log under your mod's id. Suppressed while frames are re-run after a rollback. |
| [`tgg.f32`](#f32) | `sim.luau` or `view.luau` | Rounds `x` to a 32-bit IEEE float, matching the precision of the game's internal floats. |
| [`tgg.post`](#post) | `sim.luau` | Sends `value` to `view.luau`'s `tgg.on.posted` once the current frame is final. Use it to report simulation events to presentation code... |
| [`tgg.random`](#random) | `sim.luau` | A roll of the game's random numbers: 0 to `n` - 1 (`n` from 1). Rolls back with the match. |
| [`tgg.random_float`](#random_float) | `sim.luau` | A roll of the game's random numbers: at least 0 and below 1. Rolls back with the match. |
| [`tgg.in_match`](#in_match) | `sim.luau` or `view.luau` | True from the `match_start` event until the `match_end` event, so while a match scene is running. Use it in `tick` to skip the menus. |
| [`tgg.frame`](#frame) | `sim.luau` or `view.luau` | The current match's frame: how many logic frames the match ran before this one, so 0 is its first. |
| [`tgg.frame_final`](#frame_final) | `view.luau` | The newest frame that is final: it and every frame before it will never run again, either confirmed (tgg_rollback_confirm) or older than... |
| [`tgg.mod`](#mod) | `view.luau` | The mod `id` when it's loaded and on, or nil: a table of the functions it offers scripts (a native mod's `assets/script-api.json`), empty... |

## Functions and properties

### state

```luau
tgg.state<T>(defaults: T): T
```

`sim.luau` or `view.luau` · since `1.0`

Declares `sim.luau`'s rolled-back state with its starting values. Call once at the top of `sim.luau` with numbers, booleans, strings, handles, and tables of those (up to 64 KB). The port saves it on every snapshot and rebuilds it on every restore. In `view.luau`, call with the same defaults to read a copy of `sim.luau`'s state on each shown frame.

### settings

```luau
tgg.settings: { [string]: any }
```

`sim.luau` or `view.luau` · since `1.0`

The mod's settings table, keyed by the names declared in `manifest.json` under `"settings"`: toggles are booleans, integers are numbers, choices and text are strings. Settings only change between matches.

### log

```luau
tgg.log(text: string): ()
```

`sim.luau` or `view.luau` · since `1.0`

Writes a line to the game's log under your mod's id. Suppressed while frames are re-run after a rollback.

### f32

```luau
tgg.f32(x: number): number
```

`sim.luau` or `view.luau` · since `1.0`

Rounds `x` to a 32-bit IEEE float, matching the precision of the game's internal floats.

### post

```luau
tgg.post(value: any): ()
```

`sim.luau` · since `1.0`

Sends `value` to `view.luau`'s [`tgg.on.posted`](events.md#posted) once the current frame is final. Use it to report simulation events to presentation code without duplicates across rollbacks. Accepts the same types as `tgg.state`, up to 4 KB per post (kept 600 frames, 256 at a time).

### random

```luau
tgg.random(n: number): number
```

`sim.luau` · `write` · `sim` · `changes a match` · from any sim event · since `1.0` · C: `int tgg_random(int n)`

A roll of the game's random numbers: 0 to `n` - 1 (`n` from 1). Rolls back with the match.

### random_float

```luau
tgg.random_float(): number
```

`sim.luau` · `write` · `sim` · `changes a match` · from any sim event · since `1.0` · C: `float tgg_random_float(void)`

A roll of the game's random numbers: at least 0 and below 1. Rolls back with the match.

### in_match

```luau
tgg.in_match(): boolean
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_in_match(void)`

True from the `match_start` event until the `match_end` event, so while a match scene is running. Use it in `tick` to skip the menus.

### frame

```luau
tgg.frame(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_frame(void)`

The current match's frame: how many logic frames the match ran before this one, so 0 is its first. In simulation code it's the frame being run, re-runs included; in the advance event (and other presentation code) it's the next frame to run. -1 outside a match, or when rollback is off. It counts every logic frame, the game's own pause included, and is the same on every machine that plays the match.

### frame_final

```luau
tgg.frame_final(): number
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_frame_final(void)`

The newest frame that is final: it and every frame before it will never run again, either confirmed (tgg_rollback_confirm) or older than the frames kept. INT_MAX when rollback isn't on in this match, or outside a match: then every frame is final once it has run. For presentation code that reports on frames for good, such as a mod that writes a replay: call it from the advance event, before the next frame runs.

### mod

```luau
tgg.mod(id: string): { [string]: (...any) -> any }?
```

`view.luau` · since `1.0`

The mod `id` when it's loaded and on, or nil: a table of the functions it offers scripts (a native mod's `assets/script-api.json`), empty for a mod that offers none. Its functions are called as presentation code, from view.luau. A mod that needs another lists it in its manifest's "depends"; one that only uses it when it's there checks for nil.

## C only

These functions are part of the C API and are not exposed to Luau scripts. See [Getting started with C mods](../native/quickstart.md) and [Using the curated API in C](../native/writing.md).

### tgg_rollback_init

```c
int tgg_rollback_init(int frames);
```

`write` · `present` · since `1.0` · header [`tgg/rollback.h`](../../mods/include/tgg/rollback.h)

Turns rollback on: from the next match on, the port saves the simulation's state before every logic frame of a match and keeps the last `frames` (1 to TGG_ROLLBACK_MAX), so a rollback can go back that far. 0 turns it off from the next match on. A frame is saved by the pages of the game's memory it writes, about 200 (800 KB), in about 0.15 ms. Call it from TGG_INIT, or any time outside a match, such as when a netplay session starts, so matches without it run as they always do. The last call wins. Returns the frames kept.

### tgg_rollback

```c
int tgg_rollback(int frame);
```

`write` · `present` · since `1.0` · header [`tgg/rollback.h`](../../mods/include/tgg/rollback.h)

Rolls back to `frame`: before the next frame runs, the port restores the state saved before `frame` ran and runs `frame` and every frame after it again, up to the frame before the next one, within the same displayed frame. Each re-run calls pad_read, with tgg_resim() nonzero, where the mod gives the frame its corrected input. Call it from the advance event; if it is called more than once before a frame, the oldest frame wins. Returns 0, or a TGG_ROLLBACK_* value when it can't (and nothing happens).

### tgg_rollback_confirm

```c
void tgg_rollback_confirm(int frame);
```

`write` · `present` · since `1.0` · header [`tgg/rollback.h`](../../mods/include/tgg/rollback.h)

Says the input of every frame up to `frame` is final: they will never be rolled back. The port can then report on them for good (the replay check compares a frame with the console only once it's final), and holds the end of a match until its last frame is confirmed, since a corrected input could still change how it ends. A mod that turns rollback on confirms frames as it learns their input. Calls with an older frame do nothing.

### tgg_frame_checksum

```c
int tgg_frame_checksum(int frame, uint64_t* sum);
```

`read` · `present` · since `1.0` · header [`tgg/rollback.h`](../../mods/include/tgg/rollback.h)

The checksum of the simulation after `frame` ran, from its latest run, for two machines to compare: the frame counter, the RNG seed, each fighter's and each item's state, and every TGG_STATE variable (as synctest checks). Sets `*sum` and returns 0 while the port still has it (the last 256 frames), else returns -1. Compare a frame's checksum once it's confirmed: before that, a rollback can still change it.

### tgg_frame_checksum_parts

```c
int tgg_frame_checksum_parts(int frame, tgg_frame_parts* out);
```

`read` · `present` · since `1.0` · header [`tgg/rollback.h`](../../mods/include/tgg/rollback.h)

The parts of the checksum tgg_frame_checksum gives for `frame`. Fills `*out` and returns 0 while the port still has the frame, else returns -1.

### tgg_setting_store_

```c
int tgg_setting_store_(const void* self, const void* var);
```

`write` · `present` · since `1.0` · header [`tgg/settings.h`](../../mods/include/tgg/settings.h)


