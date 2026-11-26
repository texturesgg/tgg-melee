---
title: Your first mod
label: Quickstart
description: Install tgg, create a Luau script mod, run it in tgg-melee, and watch it hot reload in five minutes.
---

Go from nothing to a running Luau mod in tgg-melee. Script mods run in the game's built-in sandbox with no compiler, and the same files work on Windows, macOS, and Linux.

## What you need

- **Windows** (x86-64, CPU with FMA), **macOS** (Apple silicon), or **Linux** (x86-64, glibc 2.34+, Vulkan).
- A **Melee NTSC 1.02 disc image** (`GALE01`, revision 2). Edited Slippi or Dolphin ISOs also work ([an edited disc](../guides/skins-and-files.md#an-edited-disc)).
- A **controller** supported by SDL, including the official GameCube adapter. Menus also accept keyboard input.

## 1. Install tgg and tgg-melee

Install the `tgg` CLI:

```sh tab="Linux / macOS"
curl -fsSL https://textures.gg/install.sh | sh
```

```powershell tab="Windows"
irm https://textures.gg/install.ps1 | iex
```

Make sure the install folder (`~/.local/bin` on Linux and macOS) is on your `PATH`, then install the latest port release, install the SDK for Luau type definitions, and point `tgg` at your Melee ISO:

```sh
tgg port install
tgg sdk install
tgg config set iso /path/to/melee.iso
```

> [!TIP]
> If you already installed tgg-melee through tgg-studio, `tgg` shares the same install. You can ignore any `tgg doctor` warnings about GCC or CMake for script mods; those are only for [C mods](../native/quickstart.md).

## 2. Create a mod

Scaffold a new rule mod:

```sh
tgg mod new my-mod --id me.my-mod --name "My mod" --template rule
cd my-mod
```

This creates three files:

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "me.my-mod",
  "name": "My mod",
  "version": "0.1.0",
  "script": true
}
```

```luau tab="scripts/sim.luau" title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

tgg.change.fighter_damage(function(fighter, damage)
	damage.amount *= 1.5
end)
```

`.luaurc` sits beside them and points `luau-lsp` at `build/tgg.luau` for autocomplete and hover docs.

## 3. Run it

Start the game with your mod loaded for this session:

```sh
tgg mod dev
```

On the first run, tgg-melee converts your ISO once (a few seconds) and creates a save if none exists. The terminal logs how the game classified your mod:

```text
mods: me.my-mod: gameplay (changes fighter_damage, sim.luau:4)
```

Start a VS match and hit another fighter: every attack deals 1.5x damage.

## 4. Watch it hot reload

Leave the game running, change `1.5` to `3` in `scripts/sim.luau`, and save the file. The game reloads the script on the next frame, and the next hit deals triple damage.

> [!NOTE]
> If a save has a syntax or runtime error, the error appears on screen with the line number and the previous working script keeps running until you fix and save. Adding a new script file (such as `scripts/view.luau`) needs a restart of `tgg mod dev`.

## 5. Build a package

When the mod works, check and pack it:

```sh
tgg mod build
```

This validates the scripts the same way the game does and writes `build/me.my-mod-0.1.0.zip`. You can install it locally to test outside `tgg mod dev`:

```sh
tgg mod install build/me.my-mod-0.1.0.zip
tgg mod list
```

## Next steps

- Draw overlays over a match in [HUD overlays](../guides/hud.md).
- Learn how `sim.luau`, `view.luau`, rolled-back `state`, and netplay classes work in [Sim and view](../concepts/sim-and-view.md).
- Add player-configurable options in [Settings](../guides/settings.md) or browse every API call in [The curated layer](../reference/curated.md).
