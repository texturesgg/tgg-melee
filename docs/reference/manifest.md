---
title: Manifest and packaging
label: Manifest
description: Fields of manifest.json, including ids, versions, dependencies, content, settings, and netplay rules.
---

# Manifest and packaging

Every mod has a `manifest.json` at its root:

```json
{
  "api": "tgg-melee/1",
  "id": "me.combo-counter",
  "name": "Combo counter",
  "version": "1.2.0",
  "script": true,
  "depends": { "me.combo-core": "^1.0" },
  "description": "Counts combos.",
  "license": "MIT"
}
```

| Field | Meaning |
|---|---|
| `api` | `tgg-melee/1`, always |
| `id` | mod id: 1 to 64 characters of `a-z`, `0-9`, `.`, `-`, `_` |
| `name` | display name shown to players |
| `version` | [semantic version](https://semver.org) (for example, `1.2.0`) |
| `script` | `true` for a [Luau script mod](../concepts/sim-and-view.md) (`scripts/`, no native library) |
| `depends` | required mods mapped to version ranges |
| `class` | optional: `offline` disables the mod during netplay ([offline mods](#offline-mods)). `display` is assigned by review, not set by hand |
| `tier` | optional (C mods): `stable` or `game` pins the mod's [tier](../native/tiers.md) |
| `experimental` | optional (C mods): `true` opts into [experimental APIs](../native/tiers.md#experimental-parts), pinning the mod to one API minor |
| `content` | custom fighters, stages, and costumes ([content](#content)) |
| `settings` | script mod settings ([scripts](../concepts/sim-and-view.md#settings)); C mods declare settings in code |
| `slippi` | Slippi gecko codes this mod implements ([Slippi codes](#slippi-codes)) |
| `description`, `license` | optional metadata |
| `icon`, `screenshots`, `tags`, `homepage` | optional registry listing metadata ([store listing](#store-listing)) |

The game reads `api`, `id`, `version`, `script`, `depends`, `content`, and `settings`. Legacy `netplay` and `entry` fields are refused. Native C libraries are always named `mod.so` (Linux/macOS) or `mod.dll` (Windows).

## Content

Declare added fighters, stages, and costumes under `content`, with their files in `assets/`:

```json
"content": {
  "fighters": [
    { "id": "heavy-mario", "name": "Heavy Mario", "base": "melee/mario",
      "attributes": { "weight": 140, "run_speed": 1.2 },
      "icon": "icon.png", "portrait": "portrait.png", "stock_icon": "stock.png",
      "result_name": "name.png" }
  ],
  "stages": [
    { "id": "pink-fd", "name": "Pink FD", "base": "melee/final-destination",
      "file": "GrNLa-pink.dat", "music": ["melee/final-destination"], "random": true,
      "icon": "icon.png", "name_art": "name.png" }
  ],
  "costumes": [ ... ]
}
```

- **Fighters** inherit from `base` (`melee/<name>` or a mod fighter) and override lowercase [`tgg.attribute`](constants.md#tggattribute) fields (`weight`, `gravity`, `fall_speed`, `fast_fall_speed`, `walk_speed`, `dash_speed`, `run_speed`, `traction`, `air_speed`, `air_friction`, `jump_speed`, `short_hop_speed`, `air_jump_multiplier`).
- **Stages** inherit from `base`, optionally swap `file`, specify up to two `music` tracks (`melee/<song>` or an `assets/` file), and set `random: false` to exclude from random stage select.
- **Costumes** are covered in [files](../native/files.md#adding-costumes).

Added content receives ids of the form `<mod id>/<id>`. Art paths are PNGs; omitted art falls back to the base entry.

## Slippi codes

Declare matching Slippi gecko codes so replays and rulesets can map to the mod:

```json
"slippi": [
  { "code": "0x801D45EC", "name": "Frozen Pokemon Stadium", "versions": "*" }
]
```

`code` is a gecko address or Game Start flag (such as `frozen-stadium`), `versions` lists applicable Slippi versions (`*` for all), and `unless` lists conflicting codes.

## Ids

The installed folder name must match `id` or the loader refuses it. Prefix ids with your handle (`yourname.my-mod`) to avoid collisions.

Mods load in byte-order of their ids, with dependencies always loaded first. Load order governs `TGG_INIT` order, hook and event order, and which mod wins when two replace the same file.

## Store listing

Used by the textures.gg registry, desktop app, and in-game browser (ignored by the game runtime):

```json
{
  "icon": "icon.png",
  "screenshots": ["screenshots/menu.png", "screenshots/match.png"],
  "tags": ["competitive", "quality-of-life"],
  "homepage": "https://example.com/combo-counter"
}
```

| Field | Rules |
|---|---|
| `icon` | square PNG under `assets/`, up to 512 KiB |
| `screenshots` | up to 8 PNGs under `assets/` in display order, up to 4 MiB each |
| `tags` | up to 5 of `competitive`, `netplay`, `mode`, `replays`, `training`, `hud`, `visual`, `audio`, `quality-of-life`, `stage`, `fighter` |
| `homepage` | `http` or `https` URL |

Images must be at most 4096px per side and are served in-game at `/mods/<id>/<path>`.

The mod page description comes from `README.md` at the repo root, and release notes come from matching headings in `CHANGELOG.md` (`## 1.2.0` or `## [1.2.0] - 2026-11-07`). Neither file ships in the zip. `tgg mod build` and the registry reject invalid image paths or unknown tags.

## What counts for netplay

The game computes which mods must match between netplay peers automatically. Adding a `netplay` field to `manifest.json` is an error.

- **Gameplay scripts and native code mods count.** A Luau script counts if it modifies match state ([script classes](../concepts/sim-and-view.md#what-a-script-uses-and-its-class)); a display-only script does not. Native C mods always count unless approved as display-only or marked `offline`.
- **File-only mods are free unless a file can affect gameplay.** Menu and trophy archives (`Mn*.dat`, `Mn*.usd`, `Ty*.dat`, `Ty*.usd`) are always free. Fighter costume files (`Pl*.dat`) are compared against the disc: if the joint tree (hierarchy, flags, rest transforms, references) matches and only meshes, materials, textures, colors, or material animations changed, the costume is free; otherwise it counts ([files and assets](../guides/skins-and-files.md#files-and-netplay)). All other disc replacements count.
- **Dependencies of a counted mod count too**, except offline mods.

### Offline mods

Single-player mods (save states, CPU trainers) can set `"class": "offline"`. During a netplay session, the loader turns offline mods off automatically: their hooks, events, screens, and menu entries are suspended until the session ends, and they never affect the mod-set id.

```text
mods: me.save-states 1.0.0 (free: an offline mod: off in netplay)
```

Startup logs report each mod's classification:

```text
mods: tgg.damage-log 0.2.0 (counted: code)
mods: me.menu-art 1.0.0 (free: data only)
mods: me.mario-recolor 1.0.0 (free: costume looks only)
mods: me.stage-skin 1.0.0 (counted: files that can affect play)
mods: me.big-mario 1.0.0 (counted: costume changes PlMrNr.dat's joint transforms (joint 1))
```

## The mod-set id

The loader hashes every counted mod (id, version, scripts/library, non-local settings, and counted files) in load order to produce the **mod-set id** that netplay peers compare:

```text
mods: mod-set id f4e09d0aaee168b4, from tgg.damage-log, tgg.landing-lag-x2 and 0 counted files
```

Free mods are excluded. Rebuilding a counted C mod changes its binary hash and therefore the mod-set id. Use [synctest](../native/state-and-rollback.md#checking-a-mod-with-synctest) to check whether a mod alters simulation state.

## Dependencies

`depends` maps required mod ids to version ranges:

| Range | Matches |
|---|---|
| `1.2.3` | exact version `1.2.3` |
| `1.2` | any `1.2.x` |
| `^1.2` | `>=1.2.0` and `<2.0.0` (for `^0.3`, `<0.4.0`) |
| `~1.2` | `>=1.2.0` and `<1.3.0` |
| `>=1.2` | `1.2.0` or newer |
| `*` | any version |

Pre-release and build suffixes (`-beta`, `+build`) are ignored during range matching. A mod is refused if any dependency is missing, refused, or out of range. C mods importing functions from another mod ([writing mods](../native/writing.md#mods-that-build-on-each-other)) must list it in `depends`.

## Installed layout

The game loads every subfolder with a `manifest.json` in the mods folder (`~/.local/share/tgg-melee/mods` on Linux, `~/Library/Application Support/tgg-melee/mods` on macOS, `%LOCALAPPDATA%\tgg-melee\mods` on Windows, or `TGG_MODS_DIR`):

```text
mods/
  me.combo-counter/      loaded
    manifest.json
    scripts/             Luau scripts (when "script": true)
    mod.so               or mod.dll on Windows (for C mods)
    files/               optional disc file replacements
    assets/              optional new assets
  .me.old-thing/         disabled (leading dot is skipped)
```

## Packages

`tgg mod build` zips the mod folder (`manifest.json`, `scripts/` or the native library, plus `files/`, `assets/`, and `include/` when present) along with metadata checked by installers and the registry. See [Package format](../native/package-format.md) for the exact format.
