---
title: Fighters, stages, and costumes
label: Fighters and stages
description: Add new playable fighters, stages, and extra costumes through manifest.json without replacing vanilla slots.
---

Add new fighters, stages, and extra costumes alongside Melee's roster using `manifest.json` and `assets/`, with no code required and vanilla slots left intact.

![Added Heavy Mario fighter playing on Yoshi's Story](../images/fighters-and-stages.webp)

## The mod

Create a folder named after your mod id (`me.heavy-mario`) with `manifest.json` and optional PNG art or `.dat` files under `assets/`:

```text
me.heavy-mario/
  manifest.json
  assets/
    icon.png
    portrait.png
    stock.png
    name.png
```

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "me.heavy-mario",
  "name": "Heavy Mario",
  "version": "1.0.0",
  "content": {
    "fighters": [
      {
        "id": "heavy-mario",
        "name": "Heavy Mario",
        "base": "melee/mario",
        "attributes": {
          "weight": 140,
          "run_speed": 1.2
        },
        "icon": "icon.png",
        "portrait": "portrait.png",
        "stock_icon": "stock.png",
        "result_name": "name.png"
      }
    ]
  }
}
```

## Run it

```sh
tgg mod dev
```

Or boot straight into a match with your added fighter by its content id (`<mod id>/<entry id>`):

```sh
TGG_BOOT_MATCH=me.heavy-mario/heavy-mario,fox:cpu,8 tgg mod dev
```

Every omitted art path (`icon`, `portrait`, `stock_icon`, `result_name`) falls back to the `base` fighter's art, so you can test attribute changes before making images.

## Adding fighters

A fighter entry under `content.fighters` inherits moveset, animations, and visuals from `"base"` (`"melee/<name>"` or another mod's fighter `<mod id>/<id>`, which you list in `depends`):

- **`id` and `name`:** content id becomes `<mod id>/<id>`; `name` appears on the character select and results screens.
- **`attributes`:** overrides lowercase [`tgg.attribute`](../reference/constants.md#tggattribute) fields: `weight`, `gravity`, `fall_speed`, `fast_fall_speed`, `walk_speed`, `dash_speed`, `run_speed`, `traction`, `air_speed`, `air_friction`, `jump_speed`, `short_hop_speed`, `air_jump_multiplier`.
- **Art (`assets/` PNGs):** `icon` (CSS icon), `portrait` (CSP), `stock_icon`, and `result_name`.

Pair `content.fighters` with a `scripts/sim.luau` script that checks `fighter.character == "melee/..."` or `"me.heavy-mario/heavy-mario"` to add custom moveset or per-frame mechanics.

## Adding stages

Declare extra stages under `content.stages` with their `.dat` archive and optional PNG art in `assets/`:

```json
"content": {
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
  ]
}
```

- **`base`:** vanilla stage id (`"melee/battlefield"`, `"melee/final-destination"`, `"melee/yoshis-story"`, `"melee/dream-land"`, `"melee/fountain-of-dreams"`, `"melee/pokemon-stadium"`, etc.) whose stage logic it inherits.
- **`file`:** `.dat` stage archive inside `assets/` (converted automatically to 64-bit layout at load).
- **`music`:** up to two music tracks (`"melee/<song>"` or an audio file in `assets/`).
- **`random`:** set `false` to exclude the stage from random stage select.
- **Art:** `icon` (stage select preview PNG) and `name_art` (stage name plate PNG).

## Adding extra costumes

Declare extra costumes under `content.costumes` to add slots next to a fighter's existing colors instead of replacing one in `files/`:

```json
"content": {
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

- **`fighter`:** `"melee/<name>"` or an added fighter `"<mod id>/<fighter id>"` (listed in `depends`).
- **`like`:** index of the base fighter's costume (`0..5`) this costume stands on. A match always plays with `like` as the costume slot, so players with different extra costumes still match online and replays remain readable.
- **Online behavior:** other players see your added costume if they also have the mod installed, and fall back to `like` if they do not. Added costumes are checked against `like` using the [looks-only check](skins-and-files.md#files-and-netplay); a costume that modifies bones falls back to `like` while rollback is active.

## Inspecting installed content in scripts

Use `tgg.content.*` from `sim.luau` or `view.luau` to list installed fighters and stages (both vanilla and mod-added):

```luau title="scripts/view.luau"
--!strict
local tgg = require("@tgg")

tgg.on.init(function()
	local characters = tgg.content.characters()
	local stages = tgg.content.stages()
	tgg.log(`{#characters} fighters, {#stages} stages installed`)
end)
```

## Rules to know

- **Content ids are stable; numbers are not.** Always store and pass content ids like `"me.heavy-mario/heavy-mario"` or `"melee/battlefield"` in `tgg.Match`, `state`, and saved files. Numeric ids shift depending on which mods are loaded.
- **Netplay class.** Adding fighters or stages counts toward the netplay mod-set id (`counted: adds fighters` / `adds stages`). Adding looks-only costumes is free online.
- **Lowercase `.dat` / `.usd`.** Give archive files under `assets/` lowercase `.dat` or `.usd` extensions so the converter processes them.

## Reference

- [Content reference](../reference/content.md): `tgg.content.characters`, `stages`, `costume`, and `stage_name`.
- [Skins and files](skins-and-files.md): replacing disc files, DAT conversion, and costume skeleton checks.
- [Manifest reference](../reference/manifest.md#content): full schema for `manifest.json`.
