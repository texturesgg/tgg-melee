---
title: Manifest
label: Manifest
description: Schema reference for manifest.json: ids, versions, dependencies, content, settings, Slippi mappings, and store listings.
---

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

## Fields

| Field | Required | Meaning |
| --- | --- | --- |
| `api` | Yes | Always `"tgg-melee/1"` |
| `id` | Yes | 1 to 64 characters of `a-z`, `0-9`, `.`, `-`, `_` (must match folder name) |
| `name` | Yes | Display name shown to players |
| `version` | Yes | [Semantic version](https://semver.org) (for example, `"1.2.0"`) |
| `script` | Script mods | `true` for a [Luau script mod](../concepts/sim-and-view.md) (`scripts/`, no native library) |
| `depends` | No | Map of required mod ids to [version ranges](#dependencies) |
| `class` | No | `"offline"` suspends the mod during netplay ([Netplay classes](../concepts/netplay-classes.md)). `gameplay` and `display` are computed automatically for scripts (or assigned by review for C mods) |
| `settings` | No | Array of player-configurable toggles, integers, and choices ([Settings](../guides/settings.md)); C mods declare settings in code |
| `content` | No | Added `fighters`, `stages`, and `costumes` ([Fighters, stages, and costumes](../guides/fighters-and-stages.md)) |
| `slippi` | No | Slippi gecko codes this mod implements ([Slippi codes](#slippi-codes)) |
| `tier` | No (C mods) | `"stable"` or `"game"` pins a C mod's [tier](../native/tiers.md) |
| `experimental` | No (C mods) | `true` opts into [experimental C APIs](../native/tiers.md#experimental-parts) |
| `description`, `license` | No | Optional metadata shown in listings |
| `icon`, `screenshots`, `tags`, `homepage` | No | Optional registry [store listing](#store-listing) fields |

The game runtime reads `api`, `id`, `version`, `script`, `depends`, `class`, `content`, and `settings`, ignoring unknown fields. Native C libraries are named `mod.so` (Linux/macOS) or `mod.dll` (Windows).

## Ids and load order

The installed folder name must match `id` or the loader refuses the mod. Prefix ids with your handle (`yourname.my-mod`) to avoid collisions; `tgg.*` is reserved for official textures.gg mods.

Mods load in alphabetical byte-order of their `id`, with every mod loaded after its `depends`. Load order controls event and hook execution order, `TGG_INIT` order, and which mod wins when two replace the same file in `files/`.

## Dependencies

`depends` maps required mod ids to semver ranges:

| Range | Matches |
| --- | --- |
| `1.2.3` | exact version `1.2.3` |
| `1.2` | any `1.2.x` |
| `^1.2` | `>=1.2.0` and `<2.0.0` (for `^0.3`, `<0.4.0`) |
| `~1.2` | `>=1.2.0` and `<1.3.0` |
| `>=1.2` | `1.2.0` or newer |
| `*` | any version |

Pre-release and build suffixes (`-beta`, `+build`) are ignored during range matching. A mod is refused if any dependency is missing, refused, or out of range. C mods importing functions from another mod ([Writing C mods](../native/writing.md#mods-that-build-on-each-other)) must list it in `depends`.

## Content

Added roster entries live under `"content"` with their `.dat` and PNG files in `assets/`:

```json
"content": {
  "fighters": [
    {
      "id": "heavy-mario",
      "name": "Heavy Mario",
      "base": "melee/mario",
      "attributes": { "weight": 140, "run_speed": 1.2 },
      "icon": "icon.png",
      "portrait": "portrait.png",
      "stock_icon": "stock.png",
      "result_name": "name.png"
    }
  ],
  "stages": [
    {
      "id": "pink-fd",
      "name": "Pink FD",
      "base": "melee/final-destination",
      "file": "GrNLa-pink.dat",
      "music": ["melee/final-destination"],
      "random": true,
      "icon": "icon.png",
      "name_art": "name.png"
    }
  ],
  "costumes": [
    {
      "id": "gold",
      "fighter": "melee/mario",
      "file": "PlMr-gold.dat",
      "name": "Gold",
      "like": 0,
      "portrait": "gold-portrait.png",
      "stock_icon": "gold-stock.png"
    }
  ]
}
```

Added entries receive content ids of the form `<mod id>/<id>`. See [Fighters, stages, and costumes](../guides/fighters-and-stages.md) for attribute names, stage options, and online costume behavior.

## Slippi codes

Declare matching Slippi gecko codes so replays and profiles can map to your mod:

```json
"slippi": [
  { "code": "0x801D45EC", "name": "Frozen Pokemon Stadium", "versions": "*" }
]
```

`code` is a gecko address or Game Start flag (such as `frozen-stadium`), `versions` lists applicable Slippi versions (`*` for all), and optional `unless` lists conflicting codes.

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
| --- | --- |
| `icon` | Square PNG under `assets/`, up to 512 KiB, max 4,096 px per side |
| `screenshots` | Up to 8 PNGs under `assets/` in display order, up to 4 MiB each, max 4,096 px per side |
| `tags` | Up to 5 of `competitive`, `netplay`, `mode`, `replays`, `training`, `hud`, `visual`, `audio`, `quality-of-life`, `stage`, `fighter` |
| `homepage` | `http` or `https` URL |

The mod page description comes from `README.md` at the repo root, and release notes come from matching headings in `CHANGELOG.md` (`## 1.2.0` or `## [1.2.0] - 2026-12-01`). Neither file ships in the game `.zip`. `tgg mod build` and the registry reject invalid image paths or unknown tags.

## What counts for netplay

Netplay classification (`gameplay`, `display`, `offline`) and the 64-bit mod-set id are computed automatically from your scripts, settings, native binary, and `files/`. See [Netplay classes](../concepts/netplay-classes.md) for the full rules and [Skins and files](../guides/skins-and-files.md#files-and-netplay) for costume comparison details.

### Offline mods

Set `"class": "offline"` for single-player training and replay tools so tgg-melee automatically turns them off during netplay and excludes them from the mod-set id.

## Installed layout

The game loads every subfolder containing `manifest.json` in the mods folder (`~/.local/share/tgg-melee/mods` on Linux, `~/Library/Application Support/tgg-melee/mods` on macOS, `%LOCALAPPDATA%\tgg-melee\mods` on Windows, or `TGG_MODS_DIR`):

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

`tgg mod build` zips the mod folder with build metadata checked by installers and the registry. See [Package format](../native/package-format.md) for the binary and archive specification.
