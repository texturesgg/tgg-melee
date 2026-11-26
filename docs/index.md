---
title: Making mods for tgg-melee
label: Overview
description: Build Luau script mods, overlays, custom menus, training tools, and game assets for tgg-melee.
---

tgg-melee has a mod loader built in. Start with a **Luau script mod**: no compiler, hot reload while the game runs, and the same files work on Windows, macOS, and Linux. Write a **C mod** only when you need game function hooks, game-tier headers, sockets, or files outside the mod's data folder.

> [!NOTE]
> Playing mods instead of making them? See the [player guides](https://textures.gg/guides) for installing tgg-melee and sets.

## What you can make

- **Gameplay rules.** Change damage, knockback, stocks, blast zones, or stage mechanics in [sim.luau](concepts/sim-and-view.md) so every player in netplay stays in sync.
- **HUD overlays.** Draw text, shapes, pictures, and world-space markers over a match in [HUD overlays](guides/hud.md).
- **Menus and screens.** Build full-screen menus, replay browsers, and custom lobbies with [Menus and screens](guides/screens.md) and [Settings](guides/settings.md).
- **Training tools.** Inspect fighter state, flash models, and drive scripted runs with [HUD overlays](guides/hud.md) and [Debugging](ship/debugging.md).
- **Skins and files.** Replace disc archives or bundle new textures and assets with [Skins and files](guides/skins-and-files.md).
- **Native C mods.** Hook game functions or talk over raw sockets when the curated API is not enough in [Getting started with C mods](native/quickstart.md).

## Where to start

1. Follow the [Quickstart](start/quickstart.md) to install `tgg`, create a script mod, and watch it hot reload in five minutes.
2. Build an overlay in [HUD overlays](guides/hud.md) or read [Sim and view](concepts/sim-and-view.md) to see how rolled-back state and netplay classes work.
3. Look up functions, events, and manifest fields in [The curated layer](reference/curated.md), [Events](reference/events.md), and [Manifest](reference/manifest.md).
