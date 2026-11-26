---
title: Settings
label: Settings
description: Add toggles, numbers, and choices in manifest.json that players configure on the in-game Mods page.
---

Expose player-configurable toggles, numbers, and choice lists in `manifest.json` so players can edit them on the in-game Mods page without touching files.

![In-game Mods page showing the Mirror mod and its Mirrored setting](../images/settings-mods-page.webp)

## The mod

Start from the `script-mirror` example:

```sh
tgg mod new my-mirror --example script-mirror
cd my-mirror
```

Declare settings in `manifest.json` and read them from `tgg.settings.<key>`:

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "tgg.script-mirror",
  "name": "Mirror",
  "version": "0.1.0",
  "script": true,
  "settings": [
    {
      "key": "who",
      "label": "Mirrored",
      "choices": ["Everyone", "Player 1"],
      "default": "Everyone"
    }
  ]
}
```

```luau tab="scripts/sim.luau" title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

tgg.change.fighter_input(function(fighter, input)
	if tgg.settings.who == "Player 1" and fighter.port ~= 0 then
		return
	end
	input.stick_x = -input.stick_x
	input.cstick_x = -input.cstick_x
end)
```

## Run it

```sh
tgg mod dev
```

Press **Y** on the main menu (or open **Options > Mods**) to open the Mods page. Move left or right (or press **A**) on **Mirrored** to switch between `Everyone` and `Player 1`. Press **X** to reset one setting, or **Y** to reset every modified setting on the selected mod.

## Setting types

Each entry in `"settings"` needs a unique `"key"` (`a-z`, `0-9`, `.`, `-`, `_`), a `"label"` shown on the Mods page, and a `"default"`:

| Type | Manifest fields | Value in `tgg.settings.<key>` |
| --- | --- | --- |
| Toggle | `"default": true` (or `false`) | `boolean` |
| Integer | `"default": 20, "min": 10, "max": 40` | `number` |
| Choice | `"choices": ["Small", "Large"], "default": "Small"` | `string` (the selected choice) |

Add `"local": true` to settings that only affect presentation in `view.luau`:

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "me.hud-options",
  "name": "HUD options",
  "version": "0.1.0",
  "script": true,
  "settings": [
    { "key": "show", "label": "Show counter", "default": true, "local": true },
    { "key": "size", "label": "Text size", "default": 18, "min": 12, "max": 32, "local": true },
    { "key": "corner", "label": "Corner", "choices": ["Top left", "Top right"], "default": "Top left", "local": true }
  ]
}
```

```luau tab="scripts/view.luau" title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }

tgg.on.hud_draw(function()
	if not tgg.in_match() or not tgg.settings.show then
		return
	end
	local b = tgg.draw.bounds()
	if tgg.settings.corner == "Top right" then
		tgg.draw.text(b.x + b.w - 20, 20, tgg.settings.size, WHITE, tgg.align.RIGHT, "HUD")
	else
		tgg.draw.text(b.x + 20, 20, tgg.settings.size, WHITE, tgg.align.LEFT, "HUD")
	end
end)
```

## Overriding settings for a run (`TGG_SET`)

Values save to `settings.json` inside the port's data folder (`~/.local/share/tgg-melee/` on Linux, `~/Library/Application Support/tgg-melee/` on macOS, `%LOCALAPPDATA%\tgg-melee\` on Windows). Choices save by name, so reordering `"choices"` keeps existing player selections intact.

For scripts, automated tests, or quick experiments, override settings for a single run without touching `settings.json` using `TGG_SET`:

```sh
TGG_SET="tgg.script-mirror:who=Player 1" tgg mod dev
```

Separate multiple overrides with semicolons (`mod-a:size=24;mod-b:show=false`).

## Rules to know

- **Constant during a match.** Settings change only between matches on the Mods page, never mid-match, so simulation code always sees one value for the whole match.
- **Gameplay vs local settings.** Every setting on a `gameplay` mod hashes into the netplay [mod-set id](../concepts/netplay-classes.md#settings-and-netplay) unless marked `"local": true`. Only mark a setting `local` if `sim.luau` never changes match behavior based on it.
- **Static key checks.** Referencing `tgg.settings.<key>` for a key not declared in `manifest.json` is refused at load.
- **Out-of-range fallback.** Invalid or out-of-range saved values fall back to `"default"` and log a warning at startup.

## Reference

- [tgg.settings](../reference/tgg.md#settings): runtime types and behavior.
- [Netplay classes](../concepts/netplay-classes.md#settings-and-netplay): how settings affect matchmaking.
- [Manifest](../reference/manifest.md): full `manifest.json` field reference.
