---
title: "Pad"
label: "pad"
description: "Read deterministic per-port controller state inside simulation code."
---

The controllers as the simulation reads them, and the game's own thresholds for the stick. For the controllers outside the simulation (menus, screens) see `tgg/input.h`.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.pad.stick_x`](#stick_x) | `sim.luau` or `view.luau` | The control stick of controller `port` (0 to 3) in this frame's input, raw: -128 to 127, as the controller reports it. 0 with no controller. |
| [`tgg.pad.stick_y`](#stick_y) | `sim.luau` or `view.luau` | The control stick of controller `port` in this frame's input, raw, up positive. |
| [`tgg.pad.cstick_x`](#cstick_x) | `sim.luau` or `view.luau` | The C-stick of controller `port` in this frame's input, raw. |
| [`tgg.pad.cstick_y`](#cstick_y) | `sim.luau` or `view.luau` | The C-stick of controller `port` in this frame's input, raw, up positive. |
| [`tgg.pad.dash_threshold`](#dash_threshold) | `sim.luau` or `view.luau` | How far the stick must point, -1 to 1, for a turn to become a dash back. 0 before the game has read its fighter data (PlCo.dat). |
| [`tgg.pad.sdi_threshold`](#sdi_threshold) | `sim.luau` or `view.luau` | How far the stick must point for smash DI. 0 before the game has read its fighter data (PlCo.dat). |
| [`tgg.pad.tumble_threshold`](#tumble_threshold) | `sim.luau` or `view.luau` | How far the stick must point sideways to get out of tumble. 0 before the game has read its fighter data (PlCo.dat). |
| [`tgg.pad.spot_dodge_threshold`](#spot_dodge_threshold) | `sim.luau` or `view.luau` | How far down the stick (or C-stick) must point for a spot dodge (a negative number). 0 before the game has read its fighter data (PlCo.dat). |
| [`tgg.pad.roll_frames`](#roll_frames) | `sim.luau` or `view.luau` | Frames within which a sideways stick counts as a roll rather than a hold. 0 before the game has read its fighter data (PlCo.dat). |

## Functions

### stick_x

```luau
tgg.pad.stick_x(port: number): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_pad_stick_x(int port)`

The control stick of controller `port` (0 to 3) in this frame's input, raw: -128 to 127, as the controller reports it. 0 with no controller.

### stick_y

```luau
tgg.pad.stick_y(port: number): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_pad_stick_y(int port)`

The control stick of controller `port` in this frame's input, raw, up positive.

### cstick_x

```luau
tgg.pad.cstick_x(port: number): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_pad_cstick_x(int port)`

The C-stick of controller `port` in this frame's input, raw.

### cstick_y

```luau
tgg.pad.cstick_y(port: number): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_pad_cstick_y(int port)`

The C-stick of controller `port` in this frame's input, raw, up positive.

### dash_threshold

```luau
tgg.pad.dash_threshold(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_pad_dash_threshold(void)`

How far the stick must point, -1 to 1, for a turn to become a dash back. 0 before the game has read its fighter data (PlCo.dat).

### sdi_threshold

```luau
tgg.pad.sdi_threshold(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_pad_sdi_threshold(void)`

How far the stick must point for smash DI. 0 before the game has read its fighter data (PlCo.dat).

### tumble_threshold

```luau
tgg.pad.tumble_threshold(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_pad_tumble_threshold(void)`

How far the stick must point sideways to get out of tumble. 0 before the game has read its fighter data (PlCo.dat).

### spot_dodge_threshold

```luau
tgg.pad.spot_dodge_threshold(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_pad_spot_dodge_threshold(void)`

How far down the stick (or C-stick) must point for a spot dodge (a negative number). 0 before the game has read its fighter data (PlCo.dat).

### roll_frames

```luau
tgg.pad.roll_frames(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_pad_roll_frames(void)`

Frames within which a sideways stick counts as a roll rather than a hold. 0 before the game has read its fighter data (PlCo.dat).
