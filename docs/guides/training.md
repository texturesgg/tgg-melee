---
title: Training tools
label: Training tools
description: Build offline practice drills with save states, frame stepping, match launching, and visual feedback.
---

Build single-player practice tools that save and load match snapshots, pause or slow down time, boot directly into a stage, and draw stage geometry or fighter cues over a match.

![Blast zones, camera bounds, and fighter minimap drawn over Battlefield](../images/training-blast-zones.webp)

## The mod

Training tools use `"class": "offline"` so the port turns them off automatically during netplay. This complete save-state and frame-step mod saves a snapshot on **D-pad Left**, loads it on **D-pad Right**, toggles pause with **Space**, and steps one frame with **Period (`.`)**:

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "me.save-states",
  "name": "Save states",
  "version": "0.1.0",
  "script": true,
  "class": "offline"
}
```

```luau tab="scripts/view.luau" title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }
local GOLD = { r = 255, g = 210, b = 80 }

local saved: tgg.Snapshot? = nil
local was_in_match = false
local banner = ""
local banner_frames = 0

local function say(text: string)
	banner = text
	banner_frames = 90
end

tgg.on.frame(function()
	if banner_frames > 0 then
		banner_frames -= 1
	end
	local in_match = tgg.in_match()
	if was_in_match and not in_match then
		if saved ~= nil then
			tgg.snapshot.free(saved)
			saved = nil
		end
		tgg.control.pause(false)
	end
	was_in_match = in_match
	if not in_match then
		return
	end
	local pad = tgg.input.controller(0)
	if pad ~= nil then
		if bit32.btest(pad.pressed, tgg.button.LEFT) then
			if saved ~= nil then
				tgg.snapshot.free(saved)
			end
			saved = tgg.snapshot.save()
			say(if saved ~= nil then "Saved state" else "Could not save")
		elseif bit32.btest(pad.pressed, tgg.button.RIGHT) and saved ~= nil then
			local err = tgg.snapshot.load(saved)
			if err == tgg.snapshot.OK then
				say("Loaded state")
			end
		end
	end
	if tgg.input.key_pressed(tgg.key.SPACE) then
		tgg.control.pause(not tgg.control.paused())
	elseif tgg.input.key_pressed(tgg.key.PERIOD) and tgg.control.paused() then
		tgg.control.step(1)
	end
end)

tgg.on.hud_draw(function()
	if not tgg.in_match() then
		return
	end
	if banner_frames > 0 then
		tgg.draw.text(320, 36, 20, GOLD, tgg.align.CENTER, banner)
	end
	if tgg.control.paused() then
		tgg.draw.text(320, 64, 16, WHITE, tgg.align.CENTER, "PAUSED (. to step)")
	end
end)
```

## Run it

```sh
tgg mod dev
```

The terminal logs `offline`. Start a VS match, press **D-pad Left** to save a position, move away, and press **D-pad Right** to jump straight back to that exact frame.

## Booting directly into a drill

Skip the title screen and character select by calling `tgg.control.boot_match(match)` inside `tgg.on.init`. A `tgg.Match` is a plain table built from `tgg.match.new()`:

```luau title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

tgg.on.init(function()
	local match = tgg.match.new()
	match.stage = "melee/final-destination"
	match.stocks, match.time, match.items = 4, 0, -1
	match.players[1] = {
		kind = tgg.player.HUMAN,
		character = "melee/fox",
		costume = 0,
		team = 0,
		cpu_level = 0,
	}
	match.players[2] = {
		kind = tgg.player.CPU,
		character = "melee/marth",
		costume = 0,
		team = 0,
		cpu_level = 1,
	}
	tgg.control.boot_match(match)
end)
```

For a reusable menu of drills instead of booting directly, open matches from a [screen](screens.md#choosing-and-playing-a-match) with `tgg.match.play(match)`.

## Slow motion and fast forward

`tgg.control` controls simulation pacing without changing match determinism:

- `tgg.control.pause(true)` / `tgg.control.paused()`: freezes logic frames while `frame` and `hud_draw` keep running.
- `tgg.control.step(n)`: advances `n` logic frames while paused (one per displayed frame).
- `tgg.control.set_speed(speed)` / `tgg.control.speed()`: runs at `1/16` to `4` times real time (`0.5` is half speed).
- `tgg.control.fast_forward(frames)` / `tgg.control.fast_forwarding()`: skips `frames` logic frames as fast as the CPU can offline (works while paused too).

## Drawing stage bounds and fighter cues (`script-blast-zones`)

Combine `tgg.stage.*` bounds, `tgg.draw.world_box`, and `tgg.draw.fighter_tint` to visualize blast zones, camera limits, or frame-tight states (such as missed L-cancels or actionable frames):

```luau title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local BLAST = { r = 255, g = 70, b = 60, a = 230 }
local CAMERA = { r = 80, g = 160, b = 255, a = 220 }
local ACTIONABLE = { r = 90, g = 230, b = 130, a = 140 }

tgg.on.hud_draw(function()
	local match = tgg.match.current()
	if match == nil then
		return
	end
	tgg.draw.world_box(
		tgg.stage.blast_zone_left(),
		tgg.stage.blast_zone_bottom(),
		tgg.stage.blast_zone_right(),
		tgg.stage.blast_zone_top(),
		3,
		BLAST
	)
	tgg.draw.world_box(
		tgg.stage.camera_left(),
		tgg.stage.camera_bottom(),
		tgg.stage.camera_right(),
		tgg.stage.camera_top(),
		2,
		CAMERA
	)
	for port = 0, #match.players - 1 do
		local fighter = tgg.fighter.at(port, false)
		if fighter ~= nil and not fighter.out_of_play and fighter.action == tgg.action.WAIT then
			tgg.draw.fighter_tint(fighter, ACTIONABLE)
		end
	end
end)
```

For the full corner minimap version, see the `script-blast-zones` example (`tgg mod new my-zones --example script-blast-zones`).

## Rules to know

- **Declare `"class": "offline"`.** Snapshots (`tgg.snapshot.*`) and fast-forward refuse during netplay (`tgg.snapshot.ONLINE`), and `tgg.control.pause` is strictly local. Marking the mod `offline` ensures players can keep your drill installed without affecting online matchmaking.
- **Snapshots belong to one match.** A snapshot loads only into the match where it was saved (`tgg.snapshot.OTHER_MATCH` otherwise). Always free snapshots when leaving a match (`was_in_match and not tgg.in_match()`) so you do not leak memory or hit the 32-snapshot limit.
- **Boundary timing.** `tgg.snapshot.save()` and `tgg.snapshot.load(s)` apply at the next logic-frame boundary (or the next displayed frame while paused). `tgg.on.snapshot_loaded` fires after a restore completes.
- **Page-shared memory.** The first live snapshot takes roughly 50 MB; subsequent snapshots share unchanged 4 KB pages and only cost what changed since. Check total usage with `tgg.snapshot.bytes()`.

## Reference

- [Snapshot reference](../reference/snapshot.md): `tgg.snapshot.save`, `load`, `free`, and `bytes`.
- [Control reference](../reference/control.md): `boot_match`, `boot_mode`, `pause`, `step`, `set_speed`, and `fast_forward`.
- [Stage reference](../reference/stage.md): blast zones, camera bounds, and stage queries.
- [Netplay classes](../concepts/netplay-classes.md#offline-mods): how offline mods behave during netplay.
