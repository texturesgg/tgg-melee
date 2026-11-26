---
title: "Stage"
label: "stage"
description: "Read the current stage id, blast zones, camera bounds, and spawn points."
---

The stage of the match being played: which one, as a content id, and its own starting points.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.stage.current`](#current) | `sim.luau` or `view.luau` | The stage being played, as a content id ("melee/battlefield"), or nil outside a match. |
| [`tgg.stage.spawn_x`](#spawn_x) | `sim.luau` or `view.luau` | Where the stage's own starting point `index` (0 to 3) is, across; 0 outside a match. |
| [`tgg.stage.spawn_y`](#spawn_y) | `sim.luau` or `view.luau` | Where the stage's own starting point `index` (0 to 3) is, up; 0 outside a match. |
| [`tgg.stage.camera_left`](#camera_left) | `sim.luau` or `view.luau` | The camera's bounds: how far left it goes, in stage units; 0 outside a match. |
| [`tgg.stage.camera_right`](#camera_right) | `sim.luau` or `view.luau` | How far right the camera goes, in stage units; 0 outside a match. |
| [`tgg.stage.camera_top`](#camera_top) | `sim.luau` or `view.luau` | How high the camera goes, in stage units; 0 outside a match. |
| [`tgg.stage.camera_bottom`](#camera_bottom) | `sim.luau` or `view.luau` | How low the camera goes, in stage units; 0 outside a match. |
| [`tgg.stage.blast_zone_left`](#blast_zone_left) | `sim.luau` or `view.luau` | The left blast zone: a fighter past it is KO'd. In stage units; 0 outside a match. |
| [`tgg.stage.blast_zone_right`](#blast_zone_right) | `sim.luau` or `view.luau` | The right blast zone: a fighter past it is KO'd. In stage units; 0 outside a match. |
| [`tgg.stage.blast_zone_top`](#blast_zone_top) | `sim.luau` or `view.luau` | The top blast zone: a fighter knocked up past it is KO'd (one that only jumps or flies up there isn't). In stage units; 0 outside a match. |
| [`tgg.stage.blast_zone_bottom`](#blast_zone_bottom) | `sim.luau` or `view.luau` | The bottom blast zone: a fighter below it is KO'd. In stage units; 0 outside a match. |

## Functions

### current

```luau
tgg.stage.current(): string?
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `const char* tgg_stage(void)`

The stage being played, as a content id ("melee/battlefield"), or nil outside a match.

### spawn_x

```luau
tgg.stage.spawn_x(index: number): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_spawn_x(int index)`

Where the stage's own starting point `index` (0 to 3) is, across; 0 outside a match.

### spawn_y

```luau
tgg.stage.spawn_y(index: number): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_spawn_y(int index)`

Where the stage's own starting point `index` (0 to 3) is, up; 0 outside a match.

### camera_left

```luau
tgg.stage.camera_left(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_camera_left(void)`

The camera's bounds: how far left it goes, in stage units; 0 outside a match.

### camera_right

```luau
tgg.stage.camera_right(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_camera_right(void)`

How far right the camera goes, in stage units; 0 outside a match.

### camera_top

```luau
tgg.stage.camera_top(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_camera_top(void)`

How high the camera goes, in stage units; 0 outside a match.

### camera_bottom

```luau
tgg.stage.camera_bottom(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_camera_bottom(void)`

How low the camera goes, in stage units; 0 outside a match.

### blast_zone_left

```luau
tgg.stage.blast_zone_left(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_blast_zone_left(void)`

The left blast zone: a fighter past it is KO'd. In stage units; 0 outside a match.

### blast_zone_right

```luau
tgg.stage.blast_zone_right(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_blast_zone_right(void)`

The right blast zone: a fighter past it is KO'd. In stage units; 0 outside a match.

### blast_zone_top

```luau
tgg.stage.blast_zone_top(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_blast_zone_top(void)`

The top blast zone: a fighter knocked up past it is KO'd (one that only jumps or flies up there isn't). In stage units; 0 outside a match.

### blast_zone_bottom

```luau
tgg.stage.blast_zone_bottom(): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_stage_blast_zone_bottom(void)`

The bottom blast zone: a fighter below it is KO'd. In stage units; 0 outside a match.
