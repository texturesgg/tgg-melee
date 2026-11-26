---
title: Menus and screens
label: Menus and screens
description: Add entries to Melee's menus, build custom full-screen UIs, read viewer input, and launch matches.
---

Add an entry to Melee's main menu, open a full-screen custom UI drawn over the menu background, read local controller and keyboard input, and launch VS matches from it.

![Custom screen showing press counter over Melee's menu background](../images/screens-custom.webp)

## The mod

Start from the `screen` template (`script-screen` example):

```sh
tgg mod new my-screen --template screen
cd my-screen
```

Local menus and screens live entirely in `scripts/view.luau`:

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "my-mod",
  "name": "My mod",
  "version": "0.1.0",
  "script": true
}
```

```luau tab="scripts/view.luau" title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }
local presses = 0

local screen = tgg.screen.add("my-mod", {
	frame = function()
		local pressed = tgg.input.menu()
		if bit32.btest(pressed, tgg.menu.ACCEPT) then
			presses += 1
			tgg.sound.menu(tgg.sound.ACCEPT)
		elseif bit32.btest(pressed, tgg.menu.BACK) then
			tgg.sound.menu(tgg.sound.BACK)
			tgg.screen.close()
		end
	end,
	draw = function()
		tgg.draw.text(320, 200, 24, WHITE, tgg.align.CENTER, `A pressed {presses} times`)
		tgg.draw.text(320, 260, 16, WHITE, tgg.align.CENTER, "B goes back")
	end,
})

tgg.menu.add("main/my-mod", {
	label = "My mod",
	description = "Opens My mod's screen.",
	after = "main/vs",
	screen = screen,
})
```

## Run it

```sh
tgg mod dev
```

The terminal logs `display`. Open Melee's main menu, move down to **My mod** right below **VS. Mode**, and press **A** (or **Enter**). Press **A** to increment the counter and **B** (or **Escape**) to return to the main menu.

## Screen callbacks and opening screens

Register screens at top-level load with `tgg.screen.add(id, spec)`. Every callback is optional:

| Callback | When it runs |
| --- | --- |
| `enter(from_match)` | When the screen opens (`false` from a menu, `true` when returning from a match it started) |
| `frame()` | Once per displayed frame while shown, before `tgg.on.frame` |
| `draw()` | Once per displayed frame while shown, during `hud_draw` |
| `leave()` | When the screen closes, switches to another screen, or launches a match |

Players can reach a screen in three ways:

- **Menu entry:** pass `screen = screen` to `tgg.menu.add("main/my-mod", ...)` (or `submenu` / `action`).
- **Mods page:** give the screen a `title` in `tgg.screen.add` and it appears as a row on the in-game Mods page (`Y` on the main menu, or `Options > Mods`). Omit `title` to keep it off the Mods page.
- **Code:** call `tgg.screen.open(screen)` from the main menu, the Mods page, or another screen.

## Choosing and playing a match

`tgg.match.choose(how, done)` opens Melee's own character select (and stage select unless `how.stage` fixes a stage id) and passes the chosen `tgg.Match` table (or `nil` if backed out) to `done`. Call `tgg.match.play(match)` to launch the match; when it ends, the game skips the results screen and returns to your screen with `enter(true)` (as in `script-one-stock`):

```luau title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }
local picked: tgg.Match? = nil
local played = 0
local problem = ""

local function play()
	local match = picked
	if match == nil then
		return
	end
	match.stocks, match.time, match.items = 1, 120, -1
	local ok, why = tgg.match.play(match)
	problem = if ok then "" else `Can't start it: {why}`
end

local function choose()
	tgg.match.choose(nil, function(match)
		if match == nil then
			tgg.screen.close()
			return
		end
		picked = match
		play()
	end)
end

local screen = tgg.screen.add("one-stock", {
	enter = function(from_match)
		if from_match then
			played += 1
		else
			picked, played = nil, 0
			choose()
		end
	end,
	frame = function()
		local pressed = tgg.input.menu()
		if bit32.btest(pressed, tgg.menu.ACCEPT) then
			tgg.sound.menu(tgg.sound.ACCEPT)
			play()
		elseif bit32.btest(pressed, tgg.menu.Y) then
			choose()
		elseif bit32.btest(pressed, tgg.menu.BACK) then
			tgg.sound.menu(tgg.sound.BACK)
			tgg.screen.close()
		end
	end,
	draw = function()
		tgg.draw.text(320, 160, 30, WHITE, tgg.align.CENTER, `{played} played`)
		tgg.draw.text(320, 230, 18, WHITE, tgg.align.CENTER, "A plays again, Y picks again, B goes back")
		if problem ~= "" then
			tgg.draw.text(320, 290, 16, WHITE, tgg.align.CENTER, problem)
		end
	end,
})

tgg.menu.add("main/one-stock", {
	label = "One stock",
	description = "One-stock matches, again and again.",
	after = "main/vs",
	screen = screen,
})
```

## Reading input

All local input APIs live in `tgg.input.*` (`view.luau` only). They sample the local player's controllers and keyboard once per displayed frame, even while paused or watching a replay.

### Menu navigation

`tgg.input.menu()` merges every connected controller and the keyboard into a bitmask of `tgg.menu.*` flags. Buttons fire on the frame pressed; directions repeat while held at Melee's menu repeat rate:

| Bit (`tgg.menu.*`) | Controller | Keyboard |
| --- | --- | --- |
| `UP`, `DOWN`, `LEFT`, `RIGHT` | control stick or D-pad | arrow keys |
| `ACCEPT` | A | Enter |
| `BACK` | B | Escape, Backspace |
| `START` | Start | Space |
| `X`, `Y`, `Z`, `L`, `R` | those buttons | |

### Controllers and keyboard

- **`tgg.input.controller(port)`** (`0`..`3`): returns a table with `held`, `pressed`, `released` (`tgg.button.*` bitmasks), `stick_x`, `stick_y`, `cstick_x`, `cstick_y` (`-1..1`), and `trigger_l`, `trigger_r` (`0..1`), or `nil` when disconnected.
- **`tgg.input.key_down(key)`** and **`tgg.input.key_pressed(key)`**: check physical keys (`tgg.key.*`: `A`, `DIGIT_1`, `DIGIT_0`, `RETURN`, `ESCAPE`, `BACKSPACE`, `TAB`, `SPACE`, `F1`, `PERIOD`, arrow keys, and offsets like `tgg.key.F1 + 1` for F2; see [`tgg.key`](../reference/constants.md#tggkey)) while the game window has focus.

```luau title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }
local visible = true

tgg.on.frame(function()
	if tgg.input.key_pressed(tgg.key.F1) then
		visible = not visible
	end
end)

tgg.on.hud_draw(function()
	if visible and tgg.in_match() then
		tgg.draw.text(24, 24, 16, WHITE, tgg.align.LEFT, "F1 toggles this overlay")
	end
end)
```

For short text input (up to four ASCII characters such as a room code), call `tgg.menu.keyboard(done)` from a submenu action to open Melee's Name Entry keyboard.

## Rules to know

- **Display class for local screens.** Screens registered only in `view.luau` keep your mod in `display` and run locally without affecting netplay. To build a screen synchronized across online peers, register its logic in `sim.luau` as shown in [Online modes](online-modes.md).
- **Load-time registration.** Call `tgg.screen.add`, `tgg.menu.add`, and `tgg.menu.change` at top-level load. Adding new screens or menu entries requires restarting `tgg mod dev`.
- **Viewer input is presentation only.** `tgg.input.*` is refused in `sim.luau`; simulation code uses `fighter_input` instead.
- **Screen transitions apply at frame end.** `tgg.screen.open`, `tgg.screen.close`, and `tgg.match.play` take effect once `frame()` finishes.

## Reference

- [Screen reference](../reference/screen.md): `tgg.screen.add`, `open`, and `close`.
- [Menu reference](../reference/menu.md): `tgg.menu.add`, `change`, `back`, and `keyboard`.
- [Input reference](../reference/input.md): `tgg.input.menu`, `controller`, `key_down`, and `key_pressed`.
- [Match reference](../reference/match.md): `tgg.match.new`, `choose`, `play`, and `Match` fields.
- [HUD overlays](hud.md): 640x480 coordinates, drawing primitives, and sounds.
