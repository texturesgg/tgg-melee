# Getting started with scripts

This walks you from nothing to a Luau script mod running in tgg-melee. Script mods run directly in the game's sandbox with no compiler, no CMake, and the same files on Windows, macOS, and Linux. ([Script mods](scripts.md) is the full reference.)

## What you need

- **Windows** (x86-64, CPU from 2013+ with FMA), **macOS** (Apple silicon), or **Linux** (x86-64, glibc 2.34+, Vulkan).
- A **Melee NTSC 1.02 disc image** (`GALE01`, revision 2). Nothing from the game ships with the port; edited Slippi/Dolphin ISOs work too ([an edited disc](files-and-assets.md#an-edited-disc)).
- A **controller** (anything SDL supports, including the official GameCube adapter). Menus also accept keyboard input, and `TGG_INPUT_SCRIPT` can drive headless test runs ([debugging](debugging.md#running-without-a-controller)).
- Optional: the **Luau language server** (`luau-lsp`) in Zed or VS Code for completion, type checks, and hover docs.

## Install tgg and tgg-melee

Install the `tgg` CLI.

On Linux and macOS:

```sh
curl -fsSL https://textures.gg/install.sh | sh
```

On Windows (PowerShell):

```powershell
irm https://textures.gg/install.ps1 | iex
```

Make sure the install folder (`~/.local/bin` on Linux and macOS) is on your `PATH`. Then install the latest tgg-melee release and SDK, and point `tgg` at your Melee ISO:

```sh
tgg port install
tgg sdk install
tgg config set iso /path/to/melee.iso
tgg doctor
```

(If you already installed tgg-melee in the textures.gg desktop app, `tgg` shares the same install.) For script mods, ignore any `tgg doctor` notes about GCC or CMake; those are only for [C mods](getting-started.md).

## Your first script mod

```sh
tgg mod new my-mod --id me.my-mod --name "My mod"
cd my-mod
```

`tgg mod new` asks what the mod is for:

```text
What's it for?
  change how the game plays (a rule)
  show something on screen (HUD, trainer)
  add a menu or screen
  ...
```

Pick the rule (or pass `--template rule`, `hud`, or `screen`). You get:

```text
manifest.json      id, name, version, and "script": true
scripts/sim.luau   runs each logic frame, identical on every machine
.luaurc            points your editor at build/tgg.luau for types
```

`scripts/sim.luau` is the whole mod:

```lua
--!strict
local tgg = require("@tgg")

tgg.change.fighter_damage(function(fighter, damage)
	damage.amount *= 1.5
end)
```

## Run it

```sh
tgg mod dev
```

`tgg mod dev` loads your mod into the game for this session and removes it when you close the game or press Ctrl-C. On the first run, tgg-melee converts your ISO once (a few seconds) and creates a save if none exists; press A through the memory card prompt.

The terminal log shows how the game classified your mod:

```text
mods: me.my-mod: gameplay (changes fighter_damage, sim.luau:4)
```

A script is **gameplay** when it can affect a match (both players need it in netplay), and **display** when it only reads and draws ([What a script uses, and its class](scripts.md#what-a-script-uses-and-its-class)).

Start a VS match and hit someone: 1.5x damage.

## Hot reload

Leave the game running, change `1.5` to `3`, and save `scripts/sim.luau`. The game reloads it on the next frame, so the next hit deals triple damage. If a save has a syntax or runtime error, the error appears on screen with the line number and the previous working code keeps running until you fix and save.

## Draw on screen

Simulation rules belong in `scripts/sim.luau`. Visuals and overlays belong in `scripts/view.luau`, which runs once per displayed frame and cannot modify match state.

Close the game, create `scripts/view.luau`, and run `tgg mod dev` again (editing an existing file hot-reloads; adding a new file needs a restart):

```lua
--!strict
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }

tgg.on.hud_draw(function()
	if tgg.in_match() then
		tgg.draw.text(320, 40, 18, WHITE, tgg.align.CENTER, "Triple damage")
	end
end)
```

Before keeping per-frame values in `sim.luau`, read [Sim scripts and `state`](scripts.md#sim-scripts-and-state).

## Build and install

```sh
tgg mod build
```

This validates the scripts the same way the game does and packs `build/me.my-mod-0.1.0.zip`, ready to install locally or upload to textures.gg:

```sh
tgg mod install build/me.my-mod-0.1.0.zip
tgg mod list
```

Use `tgg mod disable me.my-mod` and `tgg mod enable me.my-mod` to toggle an installed mod.

## Next

- [Script mods](scripts.md): `state`, settings, drawing, screens, shared online modes, data files, and budgets
- [The curated layer](curated.md): everything a script can read and call
- Starter examples via `tgg mod new <dir> --example <name>`: `script-damage-log` (rolled-back state), `script-mirror` (rule with a setting), `script-play-time` (data files), `script-first-to-3` (shared online mode)
- [Manifest and packaging](manifest.md): tags, icons, screenshots, and netplay rules
