---
title: Getting started with C mods
label: C quickstart
description: Set up the C SDK, compile a native mod, and run it in tgg-melee.
---

# Getting started with C mods

Most mods should be [Luau scripts](../start/quickstart.md). Write a native C mod only when you need game function hooks, game-tier headers, sockets, or filesystem access outside your mod's data folder ([when to write C](../concepts/sim-and-view.md#when-to-write-c)).

You do not need to build the port itself to write a C mod. `tgg` installs a release of the port and SDK, compiles your mod, and launches the game. (To work on the port itself, see [building the port](../../BUILDING.md).)

## What you need

- **Linux** (x86-64, glibc 2.34+, Vulkan), **Windows** (x86-64, CPU from 2013+ with FMA), or **macOS** (Apple silicon). On NixOS, see [running on NixOS](../ship/debugging.md#running-on-nixos).
- A **Melee NTSC 1.02 disc image** (`GALE01`, revision 2). Edited Dolphin/Slippi ISOs work too ([an edited disc](../guides/skins-and-files.md#an-edited-disc)).
- A **controller** (anything SDL supports, including the official GameCube adapter).
- **GCC 12 or later** and **CMake 3.25 or later** (Ninja is optional and faster). `tgg doctor` checks these and prints what to install if anything is missing.

## Get tgg

On Linux and macOS:

```sh
curl -fsSL https://textures.gg/install.sh | sh
```

On Windows (PowerShell):

```powershell
irm https://textures.gg/install.ps1 | iex
```

Install the latest tgg-melee release and SDK, point `tgg` at your ISO, and check your toolchain:

```sh
tgg port install
tgg sdk install
tgg config set iso /path/to/melee.iso
tgg doctor
```

Once every check reports `ok`, you are ready.

## Your first mod

```sh
tgg mod new my-mod --native --id me.my-mod --name "My mod"
cd my-mod
```

This creates a C mod from the SDK template, runs `git init`, and builds it once. Mod ids are 1 to 64 characters of `a-z`, `0-9`, `.`, `-`, and `_` (for example, `yourname.my-mod`).

```text
manifest.json    id, name, and version
src/mod.c        C source
CMakeLists.txt   optional standalone CMake build against the SDK
.clangd          points clangd at build/compile_commands.json
```

Run it in the game:

```sh
tgg mod dev
```

`tgg mod dev` builds with debug info, loads the mod for that session, and removes it on exit or Ctrl-C. On the first run, the port converts your ISO (stored in the data folder: `~/.local/share/tgg-melee` on Linux, `~/Library/Application Support/tgg-melee` on macOS, `%LOCALAPPDATA%\tgg-melee` on Windows) and asks to create a save card.

The terminal log prints every loaded mod and any `tgg_log` lines:

```text
mods: me.my-mod 0.1.0 (counted: code)
me.my-mod: hello
mods: mod-set id 2aef62ae7e99828a, from me.my-mod and 0 counted files
```

Start a VS match to see spawn logs. If a mod is refused, see [Debugging](../ship/debugging.md#refused-mods).

## Change something

Add a damage handler to the end of `src/mod.c`:

```c
static void on_damaged(tgg_fighter fighter, const tgg_damage* dmg)
{
    tgg_log("P%d took %.1f%%", tgg_fighter_port(fighter) + 1, (double) dmg->amount);
}
TGG_ON(fighter_damaged, on_damaged);
```

Run `tgg mod dev` again (or `tgg mod dev --watch` to rebuild and restart automatically when you save under `src/`, `include/`, `files/`, `assets/`, or `manifest.json`) and hit someone:

```text
me.my-mod: P2 took 7.0%
```

## Build it for real

```sh
tgg mod build
```

This compiles with optimization, runs the loader's symbol checks, and writes `build/me.my-mod-0.1.0.zip`. Install it locally with:

```sh
tgg mod install build/me.my-mod-0.1.0.zip
tgg mod list
```

Toggle installed mods with `tgg mod disable <id>` and `tgg mod enable <id>`. Set `TGG_MODS_DIR` to point the game at a different mods folder.

## Docs, game source, and editor setup

- `tgg docs writing-mods` opens a doc page offline for your installed version.
- `$(tgg sdk path)/game` contains the game source you inspect when writing hooks.
- `$(tgg sdk path)/examples` holds sample mods (`tgg mod new dmg --example damage-log`).
- The first build writes `build/compile_commands.json` for `clangd`.

## Using CMake directly

`tgg mod build` and `tgg mod dev` generate their own CMake project so local and registry builds match. If you prefer invoking CMake yourself, the template's `CMakeLists.txt` uses `TggMod.cmake`:

```sh
cmake -S . -B build/cmake -G Ninja -DTGG_SDK=$(tgg sdk path)
cmake --build build/cmake
```

The built mod lands in `build/cmake/mods/me.my-mod/`. Run it with `TGG_MODS_DIR=$PWD/build/cmake/mods tgg port run`.

## Next

- [Writing mods](writing.md): events, hooks, and state
- [State and rollback](state-and-rollback.md): simulation rules and synctest
- [Examples](../../mods/examples/): event loggers, hooks, and replacements
- [Debugging](../ship/debugging.md): logs, refused mods, gdb, and scripted runs
