---
title: "Control"
label: "control"
description: "Boot straight into a mode or match, pause, step frames, set speed, and fast-forward offline."
---

Running the game: a match or mode at boot, pause, single steps, speed and fast forward, offline.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.control.boot_match`](#boot_match) | `view.luau` | Starts the game straight into `match`, with no opening, title or menus. |
| [`tgg.control.boot_mode`](#boot_mode) | `view.luau` | Starts the game in game mode `mode` (a `tgg.mode.*`, tgg/mode.h) instead of the opening and the title: `tgg.mode.MENU` is the main menu... |
| [`tgg.control.pause`](#pause) | `view.luau` | Pauses the simulation (nonzero) or lets it go on (0). |
| [`tgg.control.paused`](#paused) | `view.luau` | True while tgg.control.pause holds the simulation. |
| [`tgg.control.step`](#step) | `view.luau` | While paused, runs `frames` more logic frames, one per displayed frame, then holds again. Steps add up. Does nothing while not paused. |
| [`tgg.control.set_speed`](#set_speed) | `view.luau` | Runs the game at `speed` times real time, from 1/16 to 4: 0.5 is half speed, 2 twice as fast. Faster than 1 runs several logic frames per... |
| [`tgg.control.speed`](#speed) | `view.luau` | The speed tgg.control.set_speed set. |
| [`tgg.control.fast_forward`](#fast_forward) | `view.luau` | Runs the next `frames` logic frames as fast as the machine can, offline: a replay player skipping to minute 6. |
| [`tgg.control.fast_forwarding`](#fast_forwarding) | `view.luau` | The logic frames a fast forward has left to run, 0 for none. |

## Functions

### boot_match

```luau
tgg.control.boot_match(match: Match): (boolean, string?)
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_boot_match(const tgg_match* match)`

Starts the game straight into `match`, with no opening, title or menus. Call it from tgg.on.init: once the game has started it does nothing. Gives true, or false and why (a character or stage that isn't installed). After the match the game goes on to its results and menus as usual.

### boot_mode

```luau
tgg.control.boot_mode(mode: number): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_boot_mode(int mode)`

Starts the game in game mode `mode` (a `tgg.mode.*`, tgg/mode.h) instead of the opening and the title: `tgg.mode.MENU` is the main menu, `tgg.mode.VS` VS mode's character select, `tgg.mode.TRAINING` Training mode's. The game goes there as it would after Start on the title: the unlock checks run, and a waiting challenger comes first. `tgg.mode.TITLE` skips only the opening. A home with no save makes one without a button press; a save is loaded as usual. It applies to every boot, a reset's too. Call it from TGG_INIT; once the game has started it does nothing. If more than one mod calls it, the last call wins, and a boot match wins over it.

### pause

```luau
tgg.control.pause(paused: boolean): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_pause(int paused)`

Pauses the simulation (nonzero) or lets it go on (0). While paused, no logic frame runs, so nothing in the game moves, but the game keeps drawing the scene and the frame event keeps running, once per displayed frame. Not the game's own pause: no pause screen, and nothing a replay or a peer could see.

### paused

```luau
tgg.control.paused(): boolean
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_paused(void)`

True while tgg.control.pause holds the simulation.

### step

```luau
tgg.control.step(frames: number): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_step(int frames)`

While paused, runs `frames` more logic frames, one per displayed frame, then holds again. Steps add up. Does nothing while not paused.

### set_speed

```luau
tgg.control.set_speed(speed: number): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_set_speed(float speed)`

Runs the game at `speed` times real time, from 1/16 to 4: 0.5 is half speed, 2 twice as fast. Faster than 1 runs several logic frames per displayed frame, as the game does to catch up after a slow frame; slower spaces them out. Sound effects play at their own speed. 1 is the default.

### speed

```luau
tgg.control.speed(): number
```

`view.luau` · `read` · `present` · since `1.0` · C: `float tgg_speed(void)`

The speed tgg.control.set_speed set.

### fast_forward

```luau
tgg.control.fast_forward(frames: number): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_fast_forward(int frames)`

Runs the next `frames` logic frames as fast as the machine can, offline: a replay player skipping to minute 6. Each is drawn without being shown, as a re-run is, over as many displayed frames as it takes (about 12 ms of each); `advance` comes before each, `frame` once per displayed frame, and snapshots asked for on the way are taken. Replaces a fast forward under way; 0 stops one. Does nothing during a netplay session, or outside a match. See [../native/game-control](../native/game-control.md#fast-forward)

### fast_forwarding

```luau
tgg.control.fast_forwarding(): number
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_fast_forwarding(void)`

The logic frames a fast forward has left to run, 0 for none.

## C only

These functions are part of the C API and are not exposed to Luau scripts. See [Getting started with C mods](../native/quickstart.md) and [Using the curated API in C](../native/writing.md).

### tgg_save_hold

```c
void tgg_save_hold(int hold);
```

`write` · `present` · since `1.0` · header [`tgg/control.h`](../../mods/include/tgg/control.h)

Holds the game's saves to the memory card (`hold` nonzero), or lets them go (0). Holding first finishes a save being written; while any mod holds, a save the game makes waits, and the last hold let go makes it. Holds add up: let go of each one. For a mod that changes the save in memory for a while (a session's unlocks) and puts it back before the game writes it.

### tgg_match_start_fresh

```c
void tgg_match_start_fresh(int fresh);
```

`write` · `present` · since `1.0` · header [`tgg/control.h`](../../mods/include/tgg/control.h)

Asks that matches start the same wherever they're played (`fresh` nonzero), or lets go (0). The game carries a little stage state from one match to the next: Princess Peach's Castle's wind and Kongo Jungle's log bridge. While any mod asks, a match starts with them as a freshly booted game has them, as Slippi does. A session (and any match with rollback on) always does. For a mod that records matches or plays them back. Asks add up: let go of each one.
