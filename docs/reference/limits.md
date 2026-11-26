---
title: Limits and budgets
label: Limits
description: Consolidated runtime budgets, storage quotas, asset caps, and manifest limits across tgg-melee.
---

Hard limits enforced by the Luau sandbox, runtime APIs, mod loader, and textures.gg registry.

## Luau script sandbox

| Resource | Limit | Scope |
| --- | --- | --- |
| `sim.luau` execution budget | 5,000 interpreter safepoints (~0.25 ms, deterministic) | per logic frame |
| Top-level script load budget | 2,000,000 interpreter safepoints | per script load |
| `view.luau` execution budget | 2 ms wall clock | per event |
| Luau VM memory (`sim.luau`) | 4 MB | per mod |
| Luau VM memory (`view.luau`) | 16 MB | per mod |
| Single `.luau` source file size | 1 MB | per file |
| Serialized `tgg.state` size | 64 KB | per mod |
| `tgg.post` payload size | 4 KB | per post |
| `tgg.post` queue | 256 queued posts across 600 frames | per mod |
| String argument length (to runtime APIs) | 4,096 bytes (no embedded NUL) | per call |

Exceeding a budget or raising an unhandled error in `sim.luau` disables the mod for the rest of the match (synchronized across netplay peers). See [The sandbox](../concepts/sandbox.md).

## Drawing, screens, and menus

| Resource | Limit | Notes |
| --- | --- | --- |
| Shapes per frame (`tgg.draw.MAX_SHAPES`) | 2,000 | per mod per frame (lines, rects, circles, rings, polygons) |
| Polygon vertices (`tgg.draw.MAX_POINTS`) | 64 | 3 to 64 convex corners in `tgg.draw.polygon` |
| Custom image dimensions (`tgg.image.asset`) | 1,024 x 1,024 px | PNG under `assets/` |
| Loaded custom images | 256 images / 64 MB total | shared across all loaded mods |
| Menu entries shown in one menu | 10 | game + mod entries combined |
| Menu entry label width | ~16 characters | rendered in Melee's menu font |
| Name Entry keyboard (`tgg.menu.keyboard`) | 4 ASCII characters | |

## Snapshots and rollback

| Resource | Limit | Notes |
| --- | --- | --- |
| Live snapshots (`tgg.snapshot.save`) | 32 | per mod; free in `match_end` or when leaving a match |
| First live snapshot memory | ~50 MB | subsequent snapshots share unchanged 4 KB pages |
| Frame checksum history | last 256 frames | `tgg_frame_checksum` (C) |
| Frame pacing speed (`tgg.control.set_speed`) | `1/16` to `4` | real-time multiplier |

## Mod storage (`tgg.data`)

| Resource | Limit | Notes |
| --- | --- | --- |
| Single file size | 1 MB | atomic write via rename |
| Total storage per mod | 16 MB | inside `mod-data/<id>/` |
| Total files per mod | 1,024 | flat directory (no subdirectories) |
| Filename length and characters | 1 to 64 of `a-z`, `0-9`, `.`, `-`, `_` | no `/`, no trailing `.`, no Windows device names (`con`, `nul`, ...) |

## Manifest, packages, and loader

| Resource | Limit | Notes |
| --- | --- | --- |
| Mod `id` | 1 to 64 of `a-z`, `0-9`, `.`, `-`, `_` | must match folder name; `tgg.*` reserved for official mods |
| `manifest.json` file size | 64 KB | |
| Native library (`mod.so` / `mod.dll`) size | 64 MB | |
| Native mod `script-api.json` exports | up to 4 parameters | `int`, `bool`, `float`, `string`, `void` return; `display`/`offline` native mods only |
| Store listing `icon` | square PNG under `assets/`, up to 512 KiB, max 4,096 px/side | |
| Store listing `screenshots` | up to 8 PNGs under `assets/`, up to 4 MiB each, max 4,096 px/side | |
| Store listing `tags` | up to 5 | from the fixed tag list in [Manifest](manifest.md#store-listing) |
| Added stage `music` entries | up to 2 | `"melee/<song>"` or an `assets/` audio file |

## Native C networking (`tgg/net.h`)

| Resource | Limit | Notes |
| --- | --- | --- |
| Open sockets (`TGG_NET_MAX_SOCKETS`) | 16 | UDP sockets and TCP connections combined, per mod |
| UDP datagram size (`TGG_NET_MAX_DATAGRAM`) | 65,507 bytes | keep under ~1,200 bytes to avoid IP fragmentation |

## Registry source browser

| Resource | Limit | Notes |
| --- | --- | --- |
| Files / folders listed per release | 5,000 files / 500 folders | truncated beyond limit |
| Single source file preview | 1 MiB | UTF-8 text; binary files show size only |
| Changed files in review diff | 500 | truncated beyond limit |
| Push token lifetime (`tgg mod publish`) | 1 hour | minted per push |
