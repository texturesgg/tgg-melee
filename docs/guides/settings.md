---
title: Settings
description: Add player-configurable options shown on the in-game Mods page.
---

# Settings

Settings let players configure a mod (a number, toggle, choice, or string). They are saved in the port's data folder and edited on the in-game Mods page (`Y` on the main menu or `Options > Mods`; see [screens](screens.md#getting-there-the-mods-page)).

Settings change only between matches, never mid-match, so simulation code always sees one value for the whole match.

## Luau scripts

Declare settings in `manifest.json` and read them from `tgg.settings.<key>` in `sim.luau` or `view.luau`:

```json
"settings": [
  { "key": "turns", "label": "Turns", "default": 10, "min": 1, "max": 50 },
  { "key": "items", "label": "Items", "default": true },
  { "key": "order", "label": "Order", "choices": ["Newest first", "Oldest first"], "default": "Newest first", "local": true }
]
```

```lua
--!strict
local tgg = require("@tgg")

if tgg.settings.items then
	local limit = tgg.settings.turns
end
```

A boolean default creates a toggle, a number creates a `min`..`max` integer, and `choices` creates a list (read as the chosen string). Setting `"local": true` keeps the setting out of the netplay mod-set id.

## C mods

In C, declare settings with macros from [`tgg/settings.h`](../../mods/include/tgg/settings.h). The port populates each variable from the saved file (or its default) before `TGG_INIT` runs:

```c
#include "tgg/settings.h"

static int turns;
TGG_SETTING_INT(turns, "turns", "Turns", 10, 1, 50);

static int items;
TGG_SETTING_BOOL(items, "items", "Items", 1);

static int order;
TGG_SETTING_CHOICE(order, "order", "Order", 0, "Newest first", "Oldest first");

static char folder[512];
TGG_SETTING_TEXT(folder, "folder", "Replay folder", "");
```

| Macro | Variable | Value |
|---|---|---|
| `TGG_SETTING_BOOL(var, key, label, def)` | `int` | 0 or 1, shown as Off and On |
| `TGG_SETTING_INT(var, key, label, def, min, max)` | `int` | `min` to `max` |
| `TGG_SETTING_CHOICE(var, key, label, def, ...)` | `int` | index of one of the choice strings |
| `TGG_SETTING_TEXT(var, key, label, def)` | `char[N]` | string (such as a path), truncated to fit |

Keys are unique within the mod and use mod-id characters (`a-z`, `0-9`, `.`, `-`, `_`).

## Where values live

Values are stored by mod id and key in `settings.json` inside the port's data folder (`~/.local/share/tgg-melee/` on Linux, `~/Library/Application Support/tgg-melee/` on macOS, `%LOCALAPPDATA%\tgg-melee\` on Windows):

```json
{
  "tgg.replay-browser": {
    "sort": "Newest first",
    "folder": "/home/me/Slippi"
  }
}
```

Choices save as text so reordering options keeps existing picks intact. Out-of-range or unknown values fall back to the default (logged at load). Settings for unloaded mods stay untouched in the file.

`TGG_SET` overrides settings for one run without saving (`<mod id>:<key>=<value>`, semicolon-separated):

```sh
TGG_SET="tgg.replay-browser:folder=$HOME/Slippi;tgg.replay-browser:sort=Oldest first" tgg mod dev
```

## Changing a setting

On the Mods page, left/right (or `A`) updates bools, numbers, and choices immediately, `X` resets a single setting, and `Y` resets all modified settings for the selected mod.

Text settings are displayed on the Mods page and updated by the mod itself from presentation code outside a match:

```c
snprintf(folder, sizeof folder, "%s", shown_folder);
tgg_setting_store(folder);
```

`tgg_setting_store` validates the value and writes `settings.json`. Calling it during a match returns `-1` and restores the saved value.

## Netplay

Every setting on a counted mod feeds into the [mod-set id](../reference/manifest.md#what-counts-for-netplay), so players with different rule settings do not desync. Changing a setting recomputes the id.

Settings that only affect the local player (input delay, HUD visibility, last host address) should be marked local so players with different preferences can still match:

- **Luau:** `"local": true` in the manifest entry.
- **C:** use `TGG_SETTING_BOOL_LOCAL`, `TGG_SETTING_INT_LOCAL`, `TGG_SETTING_CHOICE_LOCAL`, or `TGG_SETTING_TEXT_LOCAL`.

Only mark a setting local if it can never affect match simulation.
