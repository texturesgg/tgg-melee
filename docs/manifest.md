# Manifest and packaging

Every mod has a `manifest.json` in its folder:

```json
{
  "api": "tgg-melee/0",
  "id": "me.combo-counter",
  "name": "Combo counter",
  "version": "1.2.0",
  "netplay": "cosmetic",
  "depends": { "me.combo-core": "^1.0" },
  "description": "Counts combos.",
  "license": "MIT"
}
```

| Field | Meaning |
|---|---|
| `api` | `tgg-melee/0`, always |
| `id` | the mod's id: 1 to 64 of `a-z`, `0-9`, `.`, `-` and `_` |
| `name` | the name players see |
| `version` | a [semantic version](https://semver.org), like `1.2.0` |
| `netplay` | `gameplay` or `cosmetic`; missing means gameplay |
| `depends` | the mods this one needs, each with a version range |
| `entry` | the library's file name, when it isn't `mod.so`. Leave it out |
| `description`, `license` | optional |

The game reads `api`, `id`, `version`, `entry`, `netplay` and `depends`, and ignores any
other field.

## Ids

The id is the mod's name for the game and for other mods. The installed folder has to be
named by it: a folder whose manifest says another id is refused. Pick something nobody
else will, like your name or handle and the mod's (`me.combo-counter`).

Mods load in the order of their ids, compared byte by byte, except that a mod always loads
after the mods it depends on. Load order decides the order hooks and event subscribers run
in, which mod's `TGG_INIT` runs first, and which mod wins a file two of them replace.

## Cosmetic or gameplay

A **gameplay** mod changes how a match plays. Players can only play each other with the
same gameplay mods, at the same versions and builds. A **cosmetic** mod doesn't change the
match, so it doesn't need to match: a costume, a trainer that only logs, a HUD.

Set `netplay` to what the mod is. The game counts a mod as gameplay, whatever its manifest
says, if it:

- replaces a game function (`TGG_REPLACE`),
- subscribes to an event it can change (`fighter_input`, `fighter_turn`, `fighter_check`,
  `fighter_damage`),
- replaces a fighter, stage or item file ([files and assets](files-and-assets.md)), or
- is something a gameplay mod depends on.

The game can't see what a before or after hook does, so it trusts the manifest there. If a
hook changes anything the match uses, say `gameplay`.

The log lists each mod with its class:

```text
mods: tgg.ucf 0.84.0 (built in, gameplay)
mods: tgg.damage-log 0.2.0 (cosmetic)
mods: tgg.landing-lag-x2 0.1.0 (gameplay)
```

## The mod-set id

From the gameplay mods, the game computes a mod-set id: a hash of each gameplay mod's id,
version and library, in load order, plus every fighter, stage and item file a mod replaces.
It's what two players compare to know they're running the same game. Cosmetic mods aren't
in it. The log prints it after loading:

```text
mods: mod-set id 7ce87f6b0cc15a83, from tgg.ucf, tgg.landing-lag-x2 and 0 gameplay files
```

UCF is in it, so players with UCF on and off don't match. Rebuilding a gameplay mod changes
its library, and so the id, even if the code is the same.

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
    mod.so
    files/               optional: replacements of disc files
    assets/              optional: new files
  .me.old-thing/         skipped: starts with a dot, so it's off
```

`tgg_add_mod` builds a mod into exactly this shape, in `build/mods/<id>/`.

## Packages

A package is a zip of that folder's contents: `manifest.json`, the library, and the
`files/`, `assets/` and `include/` folders when the mod has them. Tools that pack mods add
fields read from the library (its hooks, layout id, state size and file hashes), so an
installer can check conflicts and compatibility without running anything.
[Package format](package-format.md) has every field and the bytes behind them.
