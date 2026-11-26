---
title: Examples
label: Examples
description: Browse all 13 starter and example Luau script mods you can scaffold with tgg mod new.
---

Every Luau example in the SDK is a complete, runnable mod you can copy with `tgg mod new <dir> --example <name>` and run immediately with `tgg mod dev`.

![Landing counter HUD overlay from script-hud](../images/hud-overlay.webp)

## Starter templates

`tgg mod new` offers four Luau starter templates (plus `--template native` for C):

| Command | Example | Class | What it shows |
| --- | --- | --- | --- |
| `tgg mod new my-mod --template rule` | `script-rule` | `gameplay` | Scales every attack's damage by 1.5x in `fighter_damage` ([Gameplay rules](rules.md)) |
| `tgg mod new my-mod --template hud` | `script-hud` | `display` | Counts landings in rolled-back `state` and draws above each player's HUD ([HUD overlays](hud.md)) |
| `tgg mod new my-mod --template screen` | `script-screen` | `display` | Adds a main menu entry and a custom screen reading `tgg.input.menu()` ([Menus and screens](screens.md)) |
| `tgg mod new my-mod --template mode` | `script-first-to-3` | `gameplay` | Multi-round online mode with lockstep shared screen and scoreboard ([Online modes](online-modes.md)) |

## Gameplay rules

| Example | Class | Teaches |
| --- | --- | --- |
| `script-rule` | `gameplay` | Editing `damage.amount` with `tgg.change.fighter_damage` ([Gameplay rules](rules.md)) |
| `script-no-shield` | `gameplay` | Stripping `L`, `R`, and analog triggers in `tgg.change.fighter_input` ([Blocking inputs](rules.md#blocking-inputs-fighter_input)) |
| `script-mirror` | `gameplay` | Inverting horizontal sticks with a gameplay setting in `manifest.json` ([Settings](settings.md)) |
| `script-moon` | `gameplay` | Lowering gravity/fall speed per fighter in `fighter_spawn` + scaling knockback ([Changing fighter attributes](rules.md#changing-fighter-attributes-script-moon)) |
| `script-slow-fall` | `gameplay` | Checking `fighter.behaves_as` and `fighter.action` each frame in `fighter_update` ([Targeting one character](rules.md#targeting-one-character-or-action-script-slow-fall)) |

## HUD overlays and visuals

| Example | Class | Teaches |
| --- | --- | --- |
| `script-hud` | `display` | Splitting `sim.luau` rolled-back `state` and `view.luau` `hud_draw` ([HUD overlays](hud.md)) |
| `script-damage-log` | `display` | Sharing a typed `log.luau` helper module between `sim.luau` and `view.luau` ([State and rollback](../concepts/state.md)) |
| `script-hit-marks` | `display` | Loading `assets/mark.png` with `tgg.image.asset`, projecting world coordinates, drawing expanding rings, and playing panned game sounds ([Skins and files](skins-and-files.md)) |
| `script-blast-zones` | `display` | Drawing `world_box` blast zones, camera bounds, and a widescreen-aware corner minimap with fighter dots ([Training tools](training.md)) |

## Menus, modes, and saved data

| Example | Class | Teaches |
| --- | --- | --- |
| `script-screen` | `display` | Registering a local screen and main menu entry with `tgg.screen.add` and `tgg.menu.add` ([Menus and screens](screens.md)) |
| `script-one-stock` | `display` | Using `tgg.match.choose` and `tgg.match.play` to replay chosen matchups ([Choosing and playing a match](screens.md#choosing-and-playing-a-match)) |
| `script-first-to-3` | `gameplay` | Building a shared online mode with `sim.luau` screen callbacks, `tgg.session.menu_input`, and `tgg.session.random` ([Online modes](online-modes.md)) |
| `script-play-time` | `display` | Tracking total match time across launches with `tgg.data.read` / `write`, `tgg.on.quit`, and a `"local": true` setting ([Saved data](saved-data.md)) |

## Trying any example

Scaffold any example from the table above and start it in one step:

```sh
tgg mod new blast-zones --example script-blast-zones
cd blast-zones
tgg mod dev
```

Every example is checked automatically with `tgg-script check`, `tgg-script run`, and `luau-lsp --platform standard` in the port's test suite.

> [!NOTE]
> Looking for C hook or native library examples (`template`, `damage-log`, `lcancel-trainer`, `landing-lag-x2`, `multi-file`)? Start with [Getting started with C mods](../native/quickstart.md).
