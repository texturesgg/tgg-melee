# Manifest and packaging

Every mod has a `manifest.json` in its folder:

```json
{
  "api": "tgg-melee/1",
  "id": "me.combo-counter",
  "name": "Combo counter",
  "version": "1.2.0",
  "depends": { "me.combo-core": "^1.0" },
  "description": "Counts combos.",
  "license": "MIT"
}
```

| Field | Meaning |
|---|---|
| `api` | `tgg-melee/1`, always |
| `id` | the mod's id: 1 to 64 of `a-z`, `0-9`, `.`, `-` and `_` |
| `name` | the name players see |
| `version` | a [semantic version](https://semver.org), like `1.2.0` |
| `depends` | the mods this one needs, each with a version range |
| `class` | optional: `offline` for a mod that's off in netplay (see [offline mods](#offline-mods)). `display` is given by textures.gg's review, not written by hand |
| `script` | `true` for a [script mod](scripts.md): Luau in `scripts/`, no library |
| `tier` | optional: `stable` or `game` pins a C mod's [tier](tiers.md), so the build refuses one that doesn't match |
| `experimental` | optional: `true` lets a C mod use the API's [experimental parts](tiers.md#experimental-parts). It then loads only on the API minor it was built for |
| `content` | fighters, stages and costumes the mod adds (see [content](#content)) |
| `settings` | a script mod's settings ([scripts](scripts.md#settings)). A C mod declares its own in code |
| `slippi` | the Slippi gecko codes the mod does the same as, for matching Slippi replays and rules (see [Slippi codes](#slippi-codes)) |
| `description`, `license` | optional |
| `icon`, `screenshots`, `tags`, `homepage` | optional: what a mod store shows. See [store listing](#store-listing) |

The game reads `api`, `id`, `version`, `script`, `depends`, `content` and `settings`, and
ignores any other field, except `netplay` and `entry`. Those are gone, and a manifest that
still has one is refused. The library is always `mod.so` (`mod.dll` on Windows).

## Content

A mod adds fighters, stages and costumes in `content`, with their files in `assets/`:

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

A fighter plays as its `base` (`melee/<name>`, or a fighter this mod or one it depends on
adds), with its own name and art. `attributes` change the base's, by the names
[`tgg.attribute`](curated.md) has, in lower case: `weight`, `gravity`, `fall_speed`,
`fast_fall_speed`, `walk_speed`, `dash_speed`, `run_speed`, `traction`, `air_speed`,
`air_friction`, `jump_speed`, `short_hop_speed` and `air_jump_multiplier`.

A stage stands on its `base`, with its own `file` when it has one, up to two songs in
`music` (`melee/<song>`, or a file in `assets/`), and `random` false to keep it out of
random stage select. Costumes are in [files](files.md#adding-costumes).

Their content ids are `<mod id>/<id>`. Art is PNG files; left out, the base's shows.

## Slippi codes

A mod that does what a Slippi gecko code does says so, so a Slippi replay or ruleset that
used the code can be matched with the mod:

```json
"slippi": [
  { "code": "0x801D45EC", "name": "Frozen Pokemon Stadium", "versions": "*" }
]
```

`code` is the code's address (or a fact from the replay's Game Start, like
`frozen-stadium`), `versions` the Slippi versions it holds for (`*`, every one), and
`unless` the codes that, run alongside it, make it not apply.

## Ids

The id is the mod's name for the game and for other mods. The installed folder has to be
named by it: a folder whose manifest says another id is refused. Pick something nobody
else will, like your name or handle and the mod's (`me.combo-counter`).

Mods load in the order of their ids, compared byte by byte, except that a mod always loads
after the mods it depends on. Load order decides the order hooks and event subscribers run
in, which mod's `TGG_INIT` runs first, and which mod wins a file two of them replace.

## Store listing

The textures.gg registry, the app's Mods place and the in-game mod browser show a mod with
these fields. The game doesn't read them.

```json
{
  "icon": "icon.png",
  "screenshots": ["screenshots/menu.png", "screenshots/match.png"],
  "tags": ["competitive", "quality-of-life"],
  "homepage": "https://example.com/combo-counter"
}
```

| Field | Meaning |
|---|---|
| `icon` | a square PNG under `assets/`, by its path there; up to 512 KiB |
| `screenshots` | up to 8 PNGs under `assets/`, in the order shown; up to 4 MiB each |
| `tags` | up to 5 of `competitive`, `netplay`, `mode`, `replays`, `training`, `hud`, `visual`, `audio`, `quality-of-life`, `stage`, `fighter` |
| `homepage` | an `http` or `https` URL |

Images are at most 4096 pixels a side. Since they're in `assets/`, they ship in the package,
and the game serves them at `/mods/<id>/<path>` like any asset.

The page itself comes from the mod's source: `README.md` at its root is the description, and
the section of `CHANGELOG.md` whose heading names a version (`## 1.2.0` or
`## [1.2.0] - 2026-11-07`) is that release's changelog. Neither ships in the package.
`tgg mod build` refuses a manifest whose images aren't PNGs in `assets/`, or whose tags
aren't on the list, and the registry fails the release the same way.

## What counts for netplay

Two players can only play each other when they run the same game, so the game works out
what has to match. You don't say anything in the manifest, and the game doesn't take your
word for it: a manifest with a `netplay` field is refused, with a message that says to
remove it.

**Every mod with code counts.** Native code can do anything, and even a mod that only
displays things can give one player an edge, like showing an opponent's missed L-cancels.
So players have to run the same code mods, at the same versions and builds. The unlocks
module built into the port counts the same way: it only writes save data, but
nothing proves a save can't reach a match.

**A mod of files alone doesn't count, unless one of its files can affect play.** The files
that can differ between players are the menu and trophy archives (`Mn*.dat`, `Mn*.usd`,
`Ty*.dat`, `Ty*.usd`, in the disc's root). Only menu code loads them, outside a match, and
what the menus pick reaches a match as fighter, stage and costume numbers. Every other file
counts, and so does the mod that replaces it.

The one exception is a costume that only changes how the fighter looks. A costume file
(`PlMrNr.dat`) holds the fighter's skeleton, and the bones are where hit and hurt boxes are
measured from, so the game compares each costume you replace with the disc's. If the joint
tree is the same (its shape, each joint's flags and rest transform, its reference objects)
and only meshes, materials, textures, colors and material animation differ, nothing in a
match can read the difference, and the costume is free. If anything else differs, or the game
can't read something, the costume counts. See [files and assets](files-and-assets.md#files-and-netplay).

**A mod that a counted mod depends on counts too**, since its code may read what it
provides. Not an offline mod: it never counts.

### Offline mods

A mod for playing alone, like save states or a trainer that drives a CPU, can say so with
`"class": "offline"`. You may write it yourself, because the game enforces it: while a netplay
session is on, an offline mod is off. Its hooks don't run (a function it replaces runs the
game's own), its events don't come, its screens close and can't open, and its menu entries
hide. It never counts toward the mod-set id or `tgg_mod_set_all()`, so a player with it can
play a player without it. It comes back when the session ends. Its exported functions still
answer another mod that calls them, and its `TGG_STATE` is saved with rollback but not
compared.

```text
mods: me.save-states 1.0.0 (free: an offline mod: off in netplay)
```

The log says which each mod is and why:

```text
mods: tgg.damage-log 0.2.0 (counted: code)
mods: me.menu-art 1.0.0 (free: data only)
mods: me.mario-recolor 1.0.0 (free: costume looks only)
mods: me.stage-skin 1.0.0 (counted: files that can affect play)
mods: me.big-mario 1.0.0 (counted: costume changes PlMrNr.dat's joint transforms (joint 1))
mods: me.combo-art 1.0.0 (counted: a dependency of me.combo-counter)
```

## The mod-set id

From the counted mods, the game computes a mod-set id: a hash of each one's id, version
and library, in load order, plus every file that counts (and every file of a counted mod).
It's what two players compare to know they're running the same game. Free mods aren't in
it. The log prints it after loading:

```text
mods: mod-set id f4e09d0aaee168b4, from tgg.damage-log, tgg.landing-lag-x2, me.lcancel-trainer and 0 counted files
```

The built-in unlocks are in it, so players with it on and off don't match. Rebuilding a
counted mod changes its library, and so the id, even if the code is the same.

To see which of your mods changes the game while it runs, use the per-mod check in
[synctest](state-and-rollback.md#checking-a-mod-with-synctest). It's a tool for you, not a
rule: every code mod counts either way.

## Dependencies

`depends` maps each mod this one needs to a version range:

| Range | Matches |
|---|---|
| `1.2.3` | exactly 1.2.3 |
| `1.2` | any 1.2.x |
| `^1.2` | 1.2 or later, before 2.0 (for `^0.3`, before 0.4) |
| `~1.2` | 1.2 or later, before 1.3 |
| `>=1.2` | 1.2 or later |
| `*` | any version |

Pre-release and build suffixes (`-beta`, `+build`) are ignored when comparing. A mod is
refused when a dependency isn't installed, was refused itself, or is outside the range. A
mod that imports another mod's functions ([writing mods](writing-mods.md#mods-that-build-on-each-other))
has to list it here.

## Installed layout

The game loads every folder in its mods folder (`~/.local/share/tgg-melee/mods`, or
`TGG_MODS_DIR`) that has a `manifest.json`:

```text
mods/
  me.combo-counter/      loaded
    manifest.json
    mod.so               (mod.dll on Windows)
    files/               optional: replacements of disc files
    assets/              optional: new files
  .me.old-thing/         skipped: starts with a dot, so it's off
```

`tgg_add_mod` builds a mod into exactly this shape, in `mods/<id>/` of its build folder, and
`tgg mod install` puts a package in the mods folder in this shape.

## Packages

A package is a zip of that folder's contents: `manifest.json`, the library, and the
`files/`, `assets/` and `include/` folders when the mod has them. Tools that pack mods add
fields read from the library (its hooks, layout id, state size and file hashes), so an
installer can check conflicts and compatibility without running anything.
[Package format](package-format.md) has every field and the bytes behind them.
