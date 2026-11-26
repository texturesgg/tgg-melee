---
title: Making mods for tgg-melee
label: Overview
description: Build Luau script mods, overlays, custom menus, training tools, online modes, and game assets for tgg-melee.
---

tgg-melee has a mod loader built in. Start with a **Luau script mod**: no compiler, hot reload while the game runs, and the same files work on Windows, macOS, and Linux. Write a **C mod** only when you need game function hooks, game-tier headers, sockets, or files outside the mod's data folder.

> [!NOTE]
> Playing mods instead of making them? See the [player guides](https://textures.gg/guides) for installing tgg-melee and sets.

## What you can make

- **Gameplay rules.** Change damage, knockback, inputs, or fighter attributes in [Gameplay rules](guides/rules.md) so every player in netplay stays in sync.
- **HUD overlays.** Draw text, shapes, pictures, and world-space markers over a match in [HUD overlays](guides/hud.md).
- **Menus and screens.** Add menu entries, build custom full-screen UIs, and read local input in [Menus and screens](guides/screens.md) and [Settings](guides/settings.md).
- **Training tools.** Save and load match snapshots, step frames, and draw blast zones in [Training tools](guides/training.md).
- **Online modes.** Build multi-round modes like First to 3 with lockstep shared screens in [Online modes](guides/online-modes.md).
- **Fighters, stages, and skins.** Add new roster slots or replace disc assets in [Fighters, stages, and costumes](guides/fighters-and-stages.md) and [Skins and files](guides/skins-and-files.md).

## Where to start

1. Follow the [Quickstart](start/quickstart.md) to install `tgg`, create a script mod, and watch it hot reload in five minutes.
2. Pick a guide above or browse all 13 runnable starters in [Examples](guides/examples.md).
3. Learn how `sim.luau`, `view.luau`, rolled-back `state`, and netplay classes fit together in [Sim and view](concepts/sim-and-view.md), then look up any API in the [API reference](reference/tgg.md).
