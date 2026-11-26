---
title: Netplay classes
label: Netplay classes
description: How gameplay, display, and offline classes work and what hashes into the netplay mod-set id.
---

Two players can play online together only if their simulations stay in sync. Every loaded mod falls into one of three netplay classes so harmless overlays never block matchmaking while rule changes require every player in the room to match.

## The three classes

| Class | Meaning | Must match online? | Active in netplay? |
| --- | --- | --- | --- |
| `gameplay` | Changes match simulation, shared screens, or game-affecting files | Yes (hashed into mod-set id) | Yes |
| `display` | Read-only observation, HUD overlays, local screens, or looks-only assets | No | Yes |
| `offline` | Single-player tools (save states, CPU trainers, frame stepping) | No | No (suspended automatically) |

## Automatic classification for scripts

You do not declare `gameplay` or `display` in `manifest.json` for a script mod. Before running your scripts, the loader statically scans every `tgg.*` call, event subscription, and handle method and prints the class and reason at startup:

```text
mods: me.double-damage: gameplay (changes fighter_damage, sim.luau:4)
mods: me.combo-counter: display
```

A script mod is classified as **`gameplay`** if it does any of:

- subscribes to a `tgg.change.<event>` handler;
- calls any match-mutating API (such as `fighter:set_percent`, `fighter:set_attribute`, `tgg.random`, or `tgg.session.random`);
- registers a shared screen in `sim.luau` (`tgg.screen.add`).

A script mod that only reads events, tracks rolled-back `state`, draws with `tgg.draw.*`, opens local screens in `view.luau`, or saves local data in `tgg.data` is classified as **`display`**.

Native C mods cannot be statically scanned the same way: they count as `gameplay` by default unless approved as `display` during registry review or marked `offline`.

## Offline mods

Mods built for single-player practice (using `tgg.snapshot.*`, `tgg.control.pause`, or CPU drills) declare `"class": "offline"` in `manifest.json`:

```json
{
  "api": "tgg-melee/1",
  "id": "me.lcancel-drill",
  "name": "L-cancel drill",
  "version": "1.0.0",
  "script": true,
  "class": "offline"
}
```

When a netplay session begins, the port automatically turns offline mods off: their events, screens, and menu entries pause until the session ends, and they never enter the mod-set id.

> [!NOTE]
> `tgg.snapshot.save()` returns `nil` and `tgg.snapshot.load()` returns `tgg.snapshot.ONLINE` during netplay even if `"class": "offline"` is omitted. Marking a training mod `offline` ensures it does not block matchmaking when players keep it installed.

## Settings and netplay

Every setting on a `gameplay` mod hashes into the mod-set id by default so two players with different rule values (such as mirrored controls for P1 vs everyone) cannot desync.

Mark presentation-only settings `"local": true` in `manifest.json` so players can pick different HUD sizes or toggles without changing the mod-set id:

```json
"settings": [
  { "key": "show", "label": "Show overlay", "default": true, "local": true }
]
```

Only mark a setting `local` if `sim.luau` never uses it to change gameplay.

## Files and skins

For mods with disc replacements in `files/`:

- **Menu and trophy files** (`Mn*.dat`, `Mn*.usd`, `Ty*.dat`, `Ty*.usd`) are always free because they never enter a match.
- **Fighter costumes** (`Pl*.dat`, `Pl*.usd`) are compared against the clean disc: if the joint tree (skeleton hierarchy, flags, rest transforms, constraints) is unchanged and only meshes, textures, materials, or colors differ, the costume is free (`free: costume looks only`). Otherwise it counts.
- **Stages, fighter data, animations, and other files** in `files/` always count.

See [Skins and files](../guides/skins-and-files.md#files-and-netplay) for the full asset comparison rules.

## The mod-set id

At startup (and whenever a non-local setting changes), the loader hashes every counted mod in load order (id, version, scripts or binary, non-local settings, and counted files) into one 64-bit **mod-set id**:

```text
mods: mod-set id f4e09d0aaee168b4, from tgg.damage-log, tgg.landing-lag-x2 and 0 counted files
```

Dependencies of a counted mod count too, except `offline` mods. Free (`display` and `offline`) mods are excluded.

## Related

- [The sandbox](sandbox.md): how static scanning works and what it refuses.
- [Settings](../guides/settings.md): declaring gameplay vs `local` settings.
- [Manifest](../reference/manifest.md#what-counts-for-netplay): manifest fields and dependency ranges.
