---
title: HUD overlays
label: HUD overlays
description: Draw text, shapes, pictures, and world-space markers over a match from view.luau.
---

Draw a live landing counter above each player's HUD using `tgg.draw`, without affecting simulation state or netplay compatibility.

![Landing counter HUD overlay over a Battlefield match](../images/hud-overlay.webp)

## The mod

Start from the `script-hud` example:

```sh
tgg mod new my-hud --example script-hud
cd my-hud
```

A HUD mod splits work between two files: `scripts/sim.luau` tracks rolled-back counts during the simulation, and `scripts/view.luau` draws them on every displayed frame.

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "my-mod",
  "name": "My mod",
  "version": "0.1.0",
  "script": true
}
```

```luau tab="scripts/sim.luau" title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

local state = tgg.state({ landings = {} :: { number } })

tgg.on.match_start(function(match)
	state.landings = table.create(#match.players, 0)
end)

tgg.on.fighter_land(function(fighter)
	local slot = fighter.port + 1
	if state.landings[slot] ~= nil and not fighter.follower then
		state.landings[slot] += 1
	end
end)
```

```luau tab="scripts/view.luau" title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local state = tgg.state({ landings = {} :: { number } })

local WHITE = { r = 255, g = 255, b = 255 }

tgg.on.hud_draw(function()
	if not tgg.in_match() then
		return
	end
	for p, landed in state.landings do
		local player = tgg.player.at(p - 1)
		if player ~= nil and player.kind ~= tgg.player.NONE and player.hud_x >= 0 then
			tgg.draw.text(player.hud_x, player.hud_y - 100, 18, WHITE, tgg.align.CENTER, `landed {landed}`)
		end
	end
end)
```

## Run it

```sh
tgg mod dev
```

The terminal logs `display` as the mod's class because `sim.luau` only reads events and writes its own `state`. Start a VS match and land an aerial: the counter above each player's HUD increments and hot reloads whenever you edit `scripts/view.luau`.

## Screen coordinates

Draw calls use the game's 640x480 coordinate space with `(0, 0)` at the top-left, regardless of window size. Widescreen aspect ratios expose extra space on the left and right; call `tgg.draw.bounds()` to anchor elements to the window edges:

```luau title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local BG = { r = 0, g = 0, b = 0, a = 160 }
local WHITE = { r = 255, g = 255, b = 255 }

tgg.on.hud_draw(function()
	local b = tgg.draw.bounds()
	tgg.draw.rect(b.x + b.w - 156, 12, 144, 32, BG)
	tgg.draw.text(b.x + b.w - 20, 18, 18, WHITE, tgg.align.RIGHT, "top right")
end)
```

Keep essential HUD inside `0..640` so it stays visible at 4:3 (`{ x = 0, y = 0, w = 640, h = 480 }`), and use `bounds()` when you want corner-anchored overlays on 16:9 (around `x = -107, w = 853`).

## Text

`tgg.draw.text(x, y, size, color, align, text)` draws one line in Melee's menu and HUD font and returns the drawn width. `size` is line height in screen units (menus use 20 to 30), `y` is the top edge, and `align` is `tgg.align.LEFT`, `tgg.align.CENTER`, or `tgg.align.RIGHT`.

Measurement helpers work anywhere, not only during `hud_draw`:

- `tgg.draw.text_width(size, text)` returns the pixel width without drawing.
- `tgg.draw.text_fit(size, width, text)` trims the end with `...` to fit `width`.
- `tgg.draw.text_fit_end(size, width, text)` keeps the end and trims the start (useful for file paths).

## Shapes

Colors are tables of 0..255 channels (`{ r = 255, g = 200, b = 80, a = 180 }`; `a` defaults to 255). Later calls and later-loaded mods draw on top.

| Function (`tgg.draw.*`) | Draws |
| --- | --- |
| `rect(x, y, w, h, color)` | Filled rectangle |
| `rect_outline(x, y, w, h, width, color)` | Rectangle outline inside the bounds |
| `line(x0, y0, x1, y1, width, color)` | Straight line of `width` |
| `triangle(x0, y0, x1, y1, x2, y2, color)` | Filled triangle |
| `polygon(points, color)` | Filled convex polygon (3 to 64 vertices as `{ x0, y0, ... }`) |
| `polygon_outline(points, width, color)` | Closed outline (convex or concave), centered on edges |
| `circle(x, y, radius, color)` | Filled circle |
| `circle_outline(x, y, radius, width, color)` | Circle outline centered on radius |

Use `tgg.draw.clip({ x = 20, y = 20, w = 200, h = 120 })` to restrict subsequent draw calls to a rectangle, and `tgg.draw.clip(nil)` to lift it. Clips reset at the end of each frame.

## Pictures from the game and assets

Load stock icons, stage previews, stage name plates, or your own PNGs from `assets/` and draw them with `tgg.draw.image(img, x, y, w, h, tint)`:

| Function (`tgg.image.*`) | Picture |
| --- | --- |
| `stock_icon(character, costume)` | Fighter stock icon (`"melee/fox"`, costume `0..5`) |
| `stage(stage)` | 64x56 stage select icon (`"melee/battlefield"`) |
| `stage_name(stage)` | 224x56 white stage name plate |
| `asset(path)` | Cached PNG from your mod's `assets/` folder (up to 1024 px per side) |

Passing white as `tint` leaves colors unchanged; lower alpha fades the image, and colored tints recolor white stage name plates. Every lookup returns `nil` if the image is missing or invalid. All mods share a budget of 256 custom images and 64 MB.

## Over a fighter

Project stage coordinates into screen space with `tgg.draw.world_to_screen(x, y)`, draw stage-space lines or boxes with `tgg.draw.world_line` and `tgg.draw.world_box`, or tint a fighter model with `tgg.draw.fighter_tint`:

```luau title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }
local FLASH = { r = 255, g = 200, b = 75, a = 140 }

tgg.on.hud_draw(function()
	local match = tgg.match.current()
	if match == nil then
		return
	end
	for port = 0, #match.players - 1 do
		local fighter = tgg.fighter.at(port, false)
		if fighter ~= nil and not fighter.out_of_play then
			if fighter.percent >= 100 then
				tgg.draw.fighter_tint(fighter, FLASH)
			end
			local sx, sy, visible = tgg.draw.world_to_screen(fighter.x, fighter.y + 20)
			if visible then
				tgg.draw.text(sx, sy - 24, 16, WHITE, tgg.align.CENTER, `{math.floor(fighter.percent)}%`)
			end
		end
	end
end)
```

`tgg.sound.play(id, volume, pan)` plays a loaded game sound effect (`bank * 10000 + index`, `volume` `0..1`, `pan` `-1..1`), and `tgg.sound.menu(kind)` plays the menu sounds (`MOVE`, `ACCEPT`, `BACK`, `ERROR`) outside a match.

## Rules to know

- **Display class and rollback.** Everything in `view.luau` runs once per displayed frame after the scene renders and never touches match simulation, so pure overlays are classified as `display` and work online without requiring other players to install them.
- **Draw only in draw callbacks.** Calling `tgg.draw.*` outside `hud_draw` or a [screen](screens.md)'s `draw` callback raises an error. Compute values in `sim.luau` or event callbacks, and issue draw calls in `hud_draw`.
- **Per-frame shape limit.** Each mod can draw up to `tgg.draw.MAX_SHAPES` (2000) shapes per frame, including rectangles. Exceeding the limit raises an error in Luau.

> [!WARNING]
> `hud_draw` runs in every scene (menus, character select, matches, and pause). Guard match-only overlays with `if not tgg.in_match() then return end`.

## Reference

- [Draw, image, and sound](../reference/draw.md): full list of `tgg.draw.*`, `tgg.image.*`, and `tgg.sound.*` functions.
- [Sim and view](../concepts/sim-and-view.md): sharing state between `sim.luau` and `view.luau`.
- [Menus and screens](screens.md): drawing full-screen custom UIs.
