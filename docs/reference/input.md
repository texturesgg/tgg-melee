---
title: "Input"
label: "input"
description: "Read local controller, menu navigation, and keyboard input from presentation code."
---

The controllers and keyboard of the person at this machine, outside the simulation: for menus and screens.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.input.controller`](#controller) | `view.luau` | Port `port`'s controller (0 is port 1) this displayed frame. Returns its `connected`; a port with nothing plugged in reads as all zeros. |
| [`tgg.input.menu`](#menu) | `view.luau` | This displayed frame's menu input from every controller and the keyboard together, as tgg.menu.* bits. A button counts on the frame it... |
| [`tgg.input.key_down`](#key_down) | `view.luau` | True while `key` is held, when the game's window has the keyboard. |
| [`tgg.input.key_pressed`](#key_pressed) | `view.luau` | True when `key` went down since the last displayed frame. |

## Types

### type Controller

```luau
type Controller = {
    held: number,
    pressed: number,
    released: number,
    stick_x: number,
    stick_y: number,
    cstick_x: number,
    cstick_y: number,
    trigger_l: number,
    trigger_r: number,
}
```

Local controller snapshot returned by `tgg.input.controller` (outside simulation).

| Field | Type | Description |
| --- | --- | --- |
| `held` | `number` | Bitmask of `tgg.button.*` flags currently held. |
| `pressed` | `number` | Bitmask of `tgg.button.*` flags pressed since the last shown frame. |
| `released` | `number` | Bitmask of `tgg.button.*` flags released since the last shown frame. |
| `stick_x` | `number` | Control stick X (-1 to 1). |
| `stick_y` | `number` | Control stick Y (-1 to 1, up positive). |
| `cstick_x` | `number` | C-stick X (-1 to 1). |
| `cstick_y` | `number` | C-stick Y (-1 to 1, up positive). |
| `trigger_l` | `number` | Analog left trigger (0 to 1). |
| `trigger_r` | `number` | Analog right trigger (0 to 1). |

## Functions

### controller

```luau
tgg.input.controller(port: number): Controller?
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_input_controller(int port, tgg_controller_state* out)`

Port `port`'s controller (0 is port 1) this displayed frame. Returns its `connected`; a port with nothing plugged in reads as all zeros.

### menu

```luau
tgg.input.menu(): number
```

`view.luau` · `read` · `present` · since `1.0` · C: `uint32_t tgg_menu_input(void)`

This displayed frame's menu input from every controller and the keyboard together, as tgg.menu.* bits. A button counts on the frame it goes down. A direction (the control stick, the D-pad, the arrow keys) counts when it goes down and then repeats while it is held, at the game's own menu pace, so a list scrolls the way the game's menus do.

### key_down

```luau
tgg.input.key_down(key: number): boolean
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_key_down(int key)`

True while `key` is held, when the game's window has the keyboard.

### key_pressed

```luau
tgg.input.key_pressed(key: number): boolean
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_key_pressed(int key)`

True when `key` went down since the last displayed frame.
