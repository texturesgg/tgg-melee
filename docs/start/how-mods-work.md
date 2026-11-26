---
title: How mods work
label: How mods work
description: How tgg-melee loads mods, splits simulation from presentation, assigns netplay classes, and orders files and events.
---

Before building a larger mod, it helps to know the four pieces tgg-melee uses to run mods safely across platforms and online matches.

## Anatomy of a mod

Every mod is a folder named after its `id` containing a `manifest.json` and whichever folders it uses:

```text
me.my-mod/
  manifest.json      id, name, version, settings, content, dependencies
  scripts/
    sim.luau         optional: simulation code (runs on every logic frame)
    view.luau        optional: presentation code (runs once per displayed frame)
    *.luau           optional helper modules loaded with require("./name")
  files/             optional replacements for existing Melee disc files
  assets/            optional new PNGs, sounds, or .dat archives
```

A mod does not need code: a costume, stage, or added fighter mod can ship only `manifest.json`, `files/`, and `assets/`. Native C mods replace `scripts/` with `src/` and compile to `mod.so` or `mod.dll` ([Native C](../native/index.md)).

## Simulation vs presentation

Rollback netplay restores saved simulation memory and re-runs logic frames whenever a remote player's input arrives late. Luau script mods separate code into two files so simulation stays deterministic without forcing UI code to roll back:

- **`scripts/sim.luau`** runs during logic frames and rollback re-runs. It subscribes to match events (`match_setup`, `fighter_damage`, `tick`), edits game decisions with `tgg.change.*`, and stores all mutable values in `tgg.state(...)`.
- **`scripts/view.luau`** runs once per displayed frame on the local machine and never re-runs during rollback. It draws overlays (`hud_draw`), builds local menus and screens, reads local keyboard/controller input (`tgg.input`), and saves data across launches (`tgg.data`).

`view.luau` reads `sim.luau`'s `state` as a read-only table, and `sim.luau` sends confirmed one-shot events to `view.luau` with `tgg.post(value)`. See [Sim and view](../concepts/sim-and-view.md) and [State and rollback](../concepts/state.md).

## Netplay classes

To prevent desyncs without blocking harmless HUDs or skins from matchmaking, the loader classifies every mod into one of three classes:

| Class | What it does | Must match online? | Active online? |
| --- | --- | --- | --- |
| `gameplay` | Changes match rules, shared screens, or game-affecting files | Yes | Yes |
| `display` | Draws overlays, local screens, or looks-only costumes | No | Yes |
| `offline` | Single-player drills (`"class": "offline"` in `manifest.json`) | No | No (suspended) |

For script mods, `gameplay` vs `display` is computed automatically by statically scanning every `tgg.*` call at load time. Every `gameplay` mod hashes into a single 64-bit **mod-set id** that online peers compare before starting a match. See [Netplay classes](../concepts/netplay-classes.md).

## Load order and dependencies

Mods load in alphabetical byte-order of their `id`, with any mod listed in `depends` loaded first:

- **Event handlers** run in load order, so a later mod sees edits an earlier mod made in `tgg.change.*`.
- **Replaced disc files** (`files/`) resolve in load order, so a later mod wins if two mods replace the same disc file.
- **Disabling a mod** locally without deleting it: prefix its folder name with a dot (`.me.my-mod`) or run `tgg mod off me.my-mod`.

## Development vs shipping

- **`tgg mod dev`** links your working folder into the game's mods folder, writes `build/tgg.luau` for editor completion, and enables hot reload so saving any `.luau` file applies on the next frame.
- **`tgg mod build`** runs the same static checks as the game (`tgg-script pack`) and writes a distributable `.zip` under `build/`.
- **`tgg mod publish`** verifies your clean git commit builds, tags `v<version>`, and pushes it to textures.gg for players to install with `tgg mod install` or sets.

## Next

- [Quickstart](quickstart.md): get your first script mod running in five minutes.
- [Editor and agents](editor.md): set up `luau-lsp`, strict typing, and coding agents.
- [Publish a mod](publish.md): push a release to textures.gg.
- [Guides](../guides/examples.md): browse 13 runnable starters.
