# Building the port

This is for working on the port itself: the game's code, the host, the mod runtime. To make
mods you don't need any of it. `tgg port install` gets a release, and [the
quickstart](docs/start/quickstart.md) goes from there.

## What you need

- Linux on x86-64.
- [Nix](https://nixos.org/download/) with flakes turned on. It brings the compiler, CMake
  and every library the port uses, so there's nothing else to install.
- Your own Melee disc image: NTSC 1.02 (`GALE01`, revision 2).
- A controller, for playing. Anything SDL knows works.

The commands below put the port in `~/tgg-melee` and use `~/melee.iso` for the disc image.
Swap in your own paths.

## Build

```sh
git clone --recurse-submodules https://github.com/texturesgg/tgg-melee ~/tgg-melee
cd ~/tgg-melee
nix develop
```

`nix develop` opens a shell with the toolchain. Everything from here on runs in it (or use
[direnv](https://direnv.net), which the repository is set up for). Then:

```sh
cmake -S . -B build -G Ninja
ninja -C build dwarf
ninja -C build
```

`ninja -C build dwarf` builds the decomp once more for its type information
(`nix build ./game#melee-dwarf`), which is how the port converts the game's files. Rebuild
it after changing types or `DAT_*` annotations; the build warns when a game header is newer
than it. `nix build` only sees files git tracks, so `git add` new files first. The first
build of both takes a while.

You get `build/tgg-melee`, the two files it needs beside it (`types.bin` and
`dat_symbols.txt`), and `build/tgg-melee-sdk`, the SDK mods build against.

## Run

```sh
build/tgg-melee ~/melee.iso
```

The first run converts the disc's files for the port and keeps them in a pack in
`~/.local/share/tgg-melee/` (`native-*.pack`), which takes a few seconds. `tgg-melee --build-pack
<disc image>` makes the pack and exits. Saves go in `~/.local/share/tgg-melee/USA/`. Set
`TGG_MELEE_ISO=~/melee.iso` to leave the path off.

Everything the game prints goes to the terminal.

## Trying a mod against your build

A mod has to be built against the SDK of the game that runs it. With the mod's own CMake file,
point it at your build's SDK, and the game at the folder the mod lands in:

```sh
cmake -S . -B build/cmake -G Ninja -DTGG_SDK=$HOME/tgg-melee/build/tgg-melee-sdk
cmake --build build/cmake
TGG_MODS_DIR=$PWD/build/cmake/mods ~/tgg-melee/build/tgg-melee ~/melee.iso
```

`TGG_MODS_DIR` runs the game with just that mod, without installing anything. Rebuild the mod after every rebuild
of the port that changes the game's layout, or the loader refuses it
([debugging](docs/ship/debugging.md#refused-mods)).

To debug the game itself, the port builds with debug info, so
`gdb --args ~/tgg-melee/build/tgg-melee ~/melee.iso` has source lines for the game and any
mod built with `--debug`.

## Changing the mod API

`mods/api.lock` pins the mod API: its version and a hash of each header in `mods/include/tgg`
and of the mod build scripts. When they change, the build stops and names what changed, since
mods built before would still load into the game. Decide what the change is:

- An addition (a function, an event, an event field, a constant, a header): raise
  `TGG_API_MINOR` in `tgg/version.h`, and give the new entries in `mods/api/curated.json` that
  minor as their `since`. A mod built for an older minor doesn't see them, so it keeps loading,
  and `tgg mod build` builds a mod that doesn't use them for the older minor. A struct mods
  fill in or hand over in arrays never grows: a new field goes in its `reserved` room
  (`host/tests/sizes.c` holds the sizes). An event's struct grows only at its end.
- An experimental entry (`"experimental": true`) can change in any minor: mods that use them
  are built with `TGG_EXPERIMENTAL` and load only on their own minor.
- Anything a built mod would trip on (a type, a record, a signature, how mods link): raise
  `TGG_API_MAJOR`, and write `mods/renames/api-<version>.json` for `tgg mod fix`. Every mod
  has to be rebuilt.
- Neither (a doc comment's wording is already ignored; a check or a message in the build
  scripts): the version stays.

Then build once with `TGG_API_RELOCK=1` to write the lock, and commit it with the change.

## Releases

How a release is made, and what's in it, is in the [README](README.md#releases).
