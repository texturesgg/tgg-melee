---
title: Saved data
label: Saved data
description: Store stats, presets, and records across sessions in your mod's sandboxed data folder with tgg.data.
---

Keep match statistics, custom presets, or personal bests across launches using `tgg.data` inside `view.luau`, without affecting simulation state or netplay compatibility.

![Play time counter drawn in the top-right corner during a Final Destination match](../images/saved-data-play-time.webp)

## The mod

Start from the `script-play-time` example:

```sh
tgg mod new my-play-time --example script-play-time
cd my-play-time
```

`view.luau` reads the saved total at load, counts match frames while unpaused, and writes the file when a match ends or when the game exits:

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "tgg.script-play-time",
  "name": "Play time",
  "version": "0.1.0",
  "script": true,
  "settings": [
    {
      "key": "show",
      "label": "Show it in matches",
      "default": true,
      "local": true
    }
  ]
}
```

```luau tab="scripts/view.luau" title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local FILE = "seconds.txt"
local GREY = { r = 200, g = 200, b = 200 }

local saved = tonumber(tgg.data.read(FILE)) or 0
local frames = 0
local was_in_match = false

local function seconds(): number
	return saved + frames // 60
end

local function save()
	tgg.data.write(FILE, tostring(seconds()))
end

local function clock(total: number): string
	local hours, minutes = total // 3600, total // 60 % 60
	return if hours > 0 then `{hours}h {minutes}m` else `{minutes}m {total % 60}s`
end

tgg.on.frame(function()
	local in_match = tgg.in_match()
	if in_match and not tgg.control.paused() then
		frames += 1
	end
	if was_in_match and not in_match then
		save()
	end
	was_in_match = in_match
end)

tgg.on.quit(save)

tgg.on.hud_draw(function()
	if tgg.settings.show and tgg.in_match() then
		tgg.draw.text(616, 24, 14, GREY, tgg.align.RIGHT, `played {clock(seconds())}`)
	end
end)
```

## Run it

```sh
tgg mod dev
```

The terminal logs `display`. Play a match, watch the top-right counter tick up, then quit and launch again: the timer resumes from your previous total stored in `mod-data/tgg.script-play-time/seconds.txt`.

## Managing multiple files

Use `tgg.data.list()` and `tgg.data.remove(name)` when a mod stores multiple records (such as saved presets or per-character stats):

| Function | Behavior |
| --- | --- |
| `tgg.data.read(name)` | Returns file contents as a string, or `nil` if missing |
| `tgg.data.write(name, text)` | Atomically replaces the file (up to 1 MB); returns `boolean` |
| `tgg.data.list()` | Returns sorted filenames in this mod's data folder |
| `tgg.data.remove(name)` | Deletes a file; returns `false` if it did not exist |

## Saving confirmed simulation events with `tgg.post`

To record simulation stats (like total KOs or L-cancel streaks) without double-counting rolled-back frames, call `tgg.post(value)` from `sim.luau` and handle it in `tgg.on.posted` inside `view.luau`. Posted values only arrive once their logic frame is final:

```luau tab="scripts/sim.luau" title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

tgg.on.fighter_ko(function(fighter)
	if not fighter.follower then
		tgg.post({ port = fighter.port, percent = math.floor(fighter.percent) })
	end
end)
```

```luau tab="scripts/view.luau" title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

local FILE = "ko-count.txt"
local total = tonumber(tgg.data.read(FILE)) or 0

tgg.on.posted(function(event)
	total += 1
	tgg.data.write(FILE, tostring(total))
end)
```

## Where files live and naming rules

Files are stored in `mod-data/<id>/` inside the port's data folder (`~/.local/share/tgg-melee/` on Linux, `~/Library/Application Support/tgg-melee/` on macOS, `%LOCALAPPDATA%\tgg-melee\` on Windows). Each mod sees only its own folder.

- **Allowed characters:** `a-z`, `0-9`, `.`, `-`, `_` (up to 64 characters, no slashes, no trailing `.`, no Windows reserved device names like `con` or `nul`).
- **Quota:** up to **1 MB** per file, **16 MB** and **1,024 files** total per mod.
- **Atomic writes:** `tgg.data.write` writes to a temporary file and renames it into place so a crash never leaves a half-written file.

## Rules to know

- **`view.luau` only.** `tgg.data.*` is refused in `sim.luau` so local disk contents can never diverge between netplay peers.
- **Display class.** Reading and writing `tgg.data` keeps your mod in `display` and works online.
- **Write at boundaries, not every frame.** Flush when leaving a match (`was_in_match and not tgg.in_match()`), on `tgg.on.posted`, and on `tgg.on.quit` rather than every displayed frame.

## Reference

- [Data reference](../reference/data.md): `tgg.data.read`, `write`, `list`, and `remove`.
- [tgg.post](../reference/tgg.md#post): sending finalized values from `sim.luau` to `view.luau`.
- [Settings](settings.md): when an option belongs on the Mods page instead of a data file.
