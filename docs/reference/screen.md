---
title: "Screen"
label: "screen"
description: "Register, open, and close custom full-screen menus and shared online screens."
---

A mod's own screens (`TGG_SCREEN`): opened from the Mods page or a menu entry, drawn and driven each displayed frame, and matches chosen and started from them.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.screen.add`](#add) | `sim.luau` or `view.luau` | Adds a screen, `id` a-z, 0-9, '.', '-' and '_'. Called while the file loads. With a `title` it's a row on the Mods page; open it from code... |
| [`tgg.screen.open`](#open) | `view.luau` | Shows `screen` (one a mod declared with TGG_SCREEN) in place of the current one: from the main menu, the Mods page or another screen. |
| [`tgg.screen.close`](#close) | `sim.luau` or `view.luau` | Leaves the shown screen for where the player came from: the Mods page for a screen opened from it, else the main menu. |

## Types

### type Screen

```luau
type Screen = typeof(newproxy())
```

An opaque handle returned by `tgg.screen.add`.

### type ScreenSpec

```luau
type ScreenSpec = {
    title: string?,
    enter: ((from_match: boolean) -> ())?,
    frame: (() -> ())?,
    draw: (() -> ())?,
    leave: (() -> ())?,
}
```

Callbacks and metadata passed to `tgg.screen.add`.

| Field | Type | Description |
| --- | --- | --- |
| `title` | `string?` | Row label on the Mods page; omit to keep the screen off the Mods page. |
| `enter` | `((from_match: boolean) -> ())?` | Called when the screen opens (`from_match` is true when returning from a match it started). |
| `frame` | `(() -> ())?` | Called once per frame while shown. |
| `draw` | `(() -> ())?` | Called during `hud_draw` while shown. |
| `leave` | `(() -> ())?` | Called when the screen closes. |

## Functions

### add

```luau
tgg.screen.add(id: string, screen: ScreenSpec): Screen
```

`sim.luau` or `view.luau` · since `1.0`

Adds a screen, `id` a-z, 0-9, '.', '-' and '_'. Called while the file loads. With a `title` it's a row on the Mods page; open it from code with tgg.screen.open, or from a menu entry. In sim.luau it's a shared screen: its `enter`, `frame` and `leave` run in step on every game in a session, and view.luau adds the same id with `draw` only.

### open

```luau
tgg.screen.open(screen: Screen): boolean
```

`view.luau` · `write` · `present` · since `1.0` · C: `int tgg_screen_open(const tgg_screen* screen)`

Shows `screen` (one a mod declared with TGG_SCREEN) in place of the current one: from the main menu, the Mods page or another screen. The switch happens at the end of the displayed frame. In a session, a shared screen the host opens opens on every game, and the other games can't open one themselves. Returns 0, or -1 when the game isn't on one of those (in a match, say) or it's another game's to open, and nothing happens.

### close

```luau
tgg.screen.close(): ()
```

`sim.luau` or `view.luau` · `write` · `shared` · `changes a match` · in `sim.luau` only from a shared screen · since `1.0` · C: `void tgg_screen_close(void)`

Leaves the shown screen for where the player came from: the Mods page for a screen opened from it, else the main menu. Does nothing when no screen is shown.

## C only

These functions are part of the C API and are not exposed to Luau scripts. See [Getting started with C mods](../native/quickstart.md) and [Using the curated API in C](../native/writing.md).

### tgg_screen_shown

```c
const tgg_screen* tgg_screen_shown(void);
```

`read` · `present` · since `1.0` · header [`tgg/screen.h`](../../mods/include/tgg/screen.h)

The screen shown now, or NULL (the Mods page is the port's own and reads as NULL).

### tgg_screen_play_match

```c
int tgg_screen_play_match(const tgg_match* match);
```

`write` · `present` · since `1.0` · header [`tgg/screen.h`](../../mods/include/tgg/screen.h)

From a screen: leaves it for a VS match set up as `match` says (as tgg_boot_match takes one: rules, stage, players), loading its fighters and stage as the character and stage selects would. After the match ends (GAME!, a quit, or tgg_match_finish) the screen is shown again, with no results screen in between, and its `enter` gets from_match nonzero. The port copies `match`. Returns 0, or -1 when no screen is shown.
