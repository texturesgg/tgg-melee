---
title: The viewer's input
label: Viewer input
description: Read local controller, menu, and keyboard input for overlays and custom screens.
---

# The viewer's input

`pad_read` and `HSD_PadGameStatus` carry simulation input (the replay's input during playback, or remote inputs during netplay). When a mod needs the local user's controllers or keyboard (toggling an overlay, stepping a replay, navigating a custom menu), read viewer input instead.

In Luau (`view.luau`):

```lua
--!strict
local tgg = require("@tgg")

local show_overlay = true

tgg.on.frame(function()
	if tgg.input.key_pressed(tgg.key.F1) then
		show_overlay = not show_overlay
	end
end)
```

In C ([`tgg/input.h`](../../mods/include/tgg/input.h)):

```c
#include "tgg/events.h"
#include "tgg/input.h"

static void on_frame(void)
{
    if (tgg_key_pressed(TGG_KEY_F1)) {
        show_overlay = !show_overlay;
    }
}
TGG_ON(frame, on_frame);
```

Viewer input is sampled once per displayed frame before `frame`, so it works in every scene and while paused (`tgg_pause`). Read it only from presentation code (`view.luau`, `frame`, `hud_draw`, or a [screen](screens.md)); simulation code cannot see it because remote peers and rollbacks do not have it.

## Menus

`tgg.input.menu()` (C: `tgg_menu_input()`) combines every connected controller and the keyboard into a bitmask of `tgg.menu.*` (`TGG_MENU_*`) bits:

| Bit | Controller | Keyboard |
|---|---|---|
| `UP`, `DOWN`, `LEFT`, `RIGHT` | control stick or D-pad | arrow keys |
| `ACCEPT` | A | Enter |
| `BACK` | B | Escape, Backspace |
| `START` | Start | Space |
| `X`, `Y`, `Z`, `L`, `R` | those buttons | |

Buttons fire on the frame pressed; directions fire on press and repeat while held at the game's menu repeat rate.

```lua
local input = tgg.input.menu()
if bit32.btest(input, tgg.menu.DOWN) then
	selected = (selected % count) + 1
end
if bit32.btest(input, tgg.menu.ACCEPT) then
	open(selected)
end
```

## Controllers

`tgg.input.controller(port)` returns a controller table for port `0`..`3` (or `nil` if disconnected). In C, `tgg_input_controller(port, &pad)` fills a `tgg_controller_state` and returns whether one is connected:

- `held`, `pressed`, `released`: `tgg.button.*` (`TGG_BUTTON_*`) bitmasks for currently held, newly pressed, and newly released buttons since the previous displayed frame.
- `stick_x`, `stick_y`, `cstick_x`, `cstick_y`: `-1` to `1` (up is positive).
- `trigger_l`, `trigger_r`: `0` to `1`.

Scripted input (`TGG_INPUT_SCRIPT`, see [debugging](../ship/debugging.md#running-without-a-controller)) also feeds viewer input so screens can be tested headless.

## Keyboard

`tgg.input.key_down(key)` / `tgg_key_down(key)` is true while held; `tgg.input.key_pressed(key)` / `tgg_key_pressed(key)` is true on the frame pressed. Key codes follow USB HID usage ids (SDL scancodes) by physical position, named under `tgg.key.*` and `TGG_KEY_*` (`A`..`Z`, digits, `SPACE`, `ESCAPE`, arrows, `F1`..`F12`). Keyboard input is read only while the game window is focused.
