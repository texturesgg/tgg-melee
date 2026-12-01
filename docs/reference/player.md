---
title: "Player"
label: "player"
description: "Read a player's kind, team, stocks, and HUD coordinates."
---

A player: its slot, 0 to 5. The same number on every machine, and safe to keep in state.

C handle type: `tgg_player` (`TGG_NO_PLAYER` represents `nil`).

## Summary

| Member | Kind | Side | Summary |
| --- | --- | --- | --- |
| [`tgg.player.at`](#at) | function | `sim.luau` or `view.luau` | Look up a `Player` handle by number (0 to 5). |
| [`player.number`](#number) | property | `sim.luau` or `view.luau` | The handle's numeric id (0 to 5). |
| [`player.kind`](#kind) | property | `sim.luau` or `view.luau` | Who plays player `player` in the match now: `tgg.player.HUMAN`, `_CPU`, `_DEMO` or `_NONE` (`tgg/match.h`). |
| [`player.team`](#team) | property | `sim.luau` or `view.luau` | The player's team in a team match: 0 red, 1 blue, 2 green. |
| [`player.stocks`](#stocks) | property | `sim.luau` or `view.luau` | The player's stocks left. |
| [`player.hud_x`](#hud_x) | property | `view.luau` | The center of the player's percent on screen, in the coordinates drawing uses; -1 when the player has no HUD (check hud_y < 0 on... |
| [`player.hud_y`](#hud_y) | property | `view.luau` | The bottom of the player's HUD on screen, in 640 by 480 screen units; -1 when the player has no HUD. |

## Lookup

### at

```luau
tgg.player.at(n: number): Player?
```

`sim.luau` or `view.luau` · `read` · since `1.0`

Returns the `Player` handle with number `n` (0 to 5), or `nil` if out of range.

## Properties

### number

```luau
player.number: number
```

`sim.luau` or `view.luau` · `read` · since `1.0`

The handle's number (0 to 5), matching the integer value of `tgg_player` in C.

### kind

```luau
player.kind: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_player_kind(tgg_player player)`

Who plays player `player` in the match now: `tgg.player.HUMAN`, `_CPU`, `_DEMO` or `_NONE` (`tgg/match.h`).

### team

```luau
player.team: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_player_team(tgg_player player)`

The player's team in a team match: 0 red, 1 blue, 2 green.

### stocks

```luau
player.stocks: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_player_stocks(tgg_player player)`

The player's stocks left.

### hud_x

```luau
player.hud_x: number
```

`view.luau` · `read` · `present` · since `1.0` · C: `float tgg_player_hud_x(tgg_player player)`

The center of the player's percent on screen, in the coordinates drawing uses; -1 when the player has no HUD (check hud_y < 0 on ultrawide, where valid x values can be negative).

### hud_y

```luau
player.hud_y: number
```

`view.luau` · `read` · `present` · since `1.0` · C: `float tgg_player_hud_y(tgg_player player)`

The bottom of the player's HUD on screen, in 640 by 480 screen units; -1 when the player has no HUD.
