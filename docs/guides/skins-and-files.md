---
title: Skins and files
label: Skins and files
description: Replace disc files, bundle new assets, handle DAT conversion, and keep costume skins free for netplay.
---

Replace existing Melee disc files with `files/`, bundle new images or archives in `assets/`, and ship GameCube `.dat` costumes that convert automatically and stay netplay-compatible.

![Custom hit mark asset drawn with a ring over a Fountain of Dreams match](../images/skins-and-files.webp)

## The mod

A skin or file-replacement mod needs no code: only `manifest.json` and `files/` or `assets/`:

```text
me.mario-recolor/
  manifest.json
  files/PlMrNr.dat      replaces Mario's default costume
  assets/mark.png       a new file, at /mods/me.mario-recolor/mark.png
```

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "me.mario-recolor",
  "name": "Mario recolor",
  "version": "1.0.0"
}
```

## Run it

Drop the folder into your mods folder (`~/.local/share/tgg-melee/mods/me.mario-recolor` on Linux, `~/Library/Application Support/tgg-melee/mods/` on macOS, `%LOCALAPPDATA%\tgg-melee\mods\` on Windows), or pack and install it with `tgg`:

```sh
tgg mod build
tgg mod install build/me.mario-recolor-1.0.0.zip
```

## Replacing the game's files: files/

A file at `files/<path>` replaces the disc file at `<path>`: `files/PlMrNr.dat` replaces Mario's default costume, `files/GrNBa.dat` replaces Battlefield, and `files/audio/` replaces music. Paths compare case-insensitively, matching Melee's own lookups.

Every path in `files/` must exist on the NTSC 1.02 disc. Unknown paths are refused (the rest of the mod still loads):

```text
mods: my-costume/files/PlMrNew.dat: not a file on the disc, refused (new files go in assets/)
```

Inspect the disc layout in Dolphin (right-click the ISO -> Properties -> Filesystem), HSDRaw, or DAT Texture Wizard.

## New files: assets/

A file at `assets/<path>` is mounted at `/mods/<id>/<path>` on the game's virtual disc, isolated per mod so two mods never collide.

- **For Luau scripts:** load PNG images from `assets/` with `tgg.image.asset("mark.png")` (up to 1024 px per side; see `script-hit-marks` and [HUD overlays](hud.md#pictures-from-the-game-and-assets)).
- **For added content:** reference `assets/` files from `content.fighters`, `content.stages`, and `content.costumes` ([Fighters, stages, and costumes](fighters-and-stages.md)).
- **Archive extensions:** give new archives a lowercase `.dat` or `.usd` extension so the converter processes them.

## DAT files

Ship standard GameCube `.dat` files from HSDRaw, DAT Texture Wizard, or other Melee tools. Because tgg-melee runs a 64-bit native build, it converts each `.dat` and `.usd` in `files/` and `assets/` at startup and caches the converted output by SHA-256 in `~/.cache/tgg-melee/mods/`.

The converter uses the decomp's struct types to relocate every pointer and value. Unmapped trailing data is copied verbatim. Watch the log for two warnings:

```text
mods: my-costume/files/PlMrNr.dat: converts worse than the disc's file: 41 unconverted places (rawrel 41, inter 0, unrel 0, ambig 0, ovrlp 0) against 12
mods: my-mod/assets/thing.dat: no archives in it that the converter knows how to read
```

The first means your file has more unmapped data than the disc original; parts of it may not behave as expected. The second means no recognized HSD archive was found in the file.

### What gets refused

When a file fails conversion outright (not a valid archive or damaged):

- **Play-affecting files and `assets/` archives** (costumes, fighters, stages, items, or any archive in `assets/`): the entire mod is refused.
- **Menu and trophy files** (`Mn*.dat`, `Mn*.usd`, `Ty*.dat`, `Ty*.usd`): only that file is left out and the disc original stays in use.

```text
mods: my-stage: refused, my-stage/files/GrNBa.dat didn't convert: ...
mods: my-menu/files/MnSlChr.usd: ...; left out
```

## When two mods replace the same file

The mod later in load order (alphabetical by `id`, with dependencies first) wins, and the log names which mod lost:

```text
mods: /PlMrNr.dat: aaa.mario-red/files/PlMrNr.dat lost to zzz.mario-blue/files/PlMrNr.dat
```

Both mods stay loaded. Disable a mod by prefixing its folder name with a dot (`.zzz.mario-blue`).

## An edited disc

The first time tgg-melee sees an ISO, it compares every file against a clean NTSC 1.02 disc and caches clean copies of costume, stage, and effect files (~150 MB in `clean/` inside the data folder). If you later install Dolphin/Slippi skins directly into that ISO:

- edited costume, stage, and effect files play from the clean copies automatically;
- edited menu and trophy files play as they are (they never enter a match);
- any other edited file plays as is and counts toward the netplay mod-set id so peers see a mod mismatch instead of desyncing.

Run tgg-melee once on a clean ISO before editing it so every skinnable file is cached.

## Files and netplay

A file-only mod stays free in netplay unless one of its files can affect simulation:

- **Menu and trophy files** (`Mn*.dat`, `Mn*.usd`, `Ty*.dat`, `Ty*.usd` in the disc root): always free (`free: data only`).
- **Fighter costumes** (`Pl*.dat`, `Pl*.usd` in the disc root, excluding fighter data/animation files like `PlMr.dat` and `PlMrAJ.dat`): compared against the clean disc skeleton.
  - **Free (`free: costume looks only`):** identical joint tree; only meshes (display lists, vertices, weights), materials, textures, palettes, colors, material animations, skinning flags/inverse bind matrices, or draw-only joint flags differ. Covers recolors and model imports that preserve the skeleton.
  - **Counted:** changed joint tree shape, rest translation/rotation/scale, constraints, IK references, non-draw flags, root list, or unreadable pointers/splines.
- **Stages, effects, animations, fighter data, and audio in `files/`:** always counted.

```text
mods: me.mario-recolor 1.0.0 (free: costume looks only)
mods: me.big-mario 1.0.0 (counted: costume changes PlMrNr.dat's joint transforms (joint 1))
```

Test a costume file from the command line without launching a match:

```sh
"$(tgg port path)/tgg-melee" --check-costume PlFxOr.dat skin.dat /path/to/melee.iso
```

It prints `looks only`, `counts: <what differs>`, or `not a costume`.

> [!TIP]
> To add a costume alongside existing slots instead of overwriting one, use `content.costumes` in [Fighters, stages, and costumes](fighters-and-stages.md#adding-extra-costumes).

## Reference

- [Fighters, stages, and costumes](fighters-and-stages.md): adding new content slots in `manifest.json`.
- [Netplay classes](../concepts/netplay-classes.md): how files and code affect the mod-set id.
- [Manifest reference](../reference/manifest.md): `id`, `depends`, and store listing fields.
