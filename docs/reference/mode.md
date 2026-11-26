---
title: "Mode"
label: "mode"
description: "Read the current game mode, pause screen state, and single-player status."
---

The game mode the game is in: VS, Training, a 1P mode, the menus. `tgg.control.boot_mode` takes the same numbers.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.mode.current`](#current) | `sim.luau` or `view.luau` | The game mode now, a `tgg.mode.*`. |
| [`tgg.mode.pause_screen`](#pause_screen) | `sim.luau` or `view.luau` | True while a match is on its pause screen. |
| [`tgg.mode.single_player`](#single_player) | `sim.luau` or `view.luau` | True in a 1P mode: Classic, Adventure, All-Star, the Stadium modes, Training and the special VS that are played alone. |

## Functions

### current

```luau
tgg.mode.current(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_mode(void)`

The game mode now, a `tgg.mode.*`.

### pause_screen

```luau
tgg.mode.pause_screen(): boolean
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_mode_pause_screen(void)`

True while a match is on its pause screen.

### single_player

```luau
tgg.mode.single_player(): boolean
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_mode_single_player(void)`

True in a 1P mode: Classic, Adventure, All-Star, the Stadium modes, Training and the special VS that are played alone.
