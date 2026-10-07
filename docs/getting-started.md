# Getting started

This takes you from nothing to your own mod running in the game: build the port, run it,
then build and install a mod.

## What you need

- Linux on x86-64. Windows and macOS aren't supported yet.
- [Nix](https://nixos.org/download/) with flakes turned on. It brings the compiler, CMake
  and every library the port uses, so there's nothing else to install.
- Your own Melee disc image: NTSC 1.02 (`GALE01`, revision 2). The port reads the game's
  data from it, and nothing from the game is in this repository.
- A controller. Anything SDL knows works, including the official GameCube adapter. There's
  no keyboard mapping.

The commands below put the port in `~/tgg-melee` and use `~/melee.iso` for the disc image.
Swap in your own paths.

## Build the port

```sh
git clone --recurse-submodules https://github.com/texturesgg/tgg-melee ~/tgg-melee
cd ~/tgg-melee
nix develop
```

`nix develop` opens a shell with the toolchain. Everything from here on runs in it (or
use [direnv](https://direnv.net), which the repository is set up for). Then:

```sh
cmake -S . -B build -G Ninja
ninja -C build dwarf
ninja -C build
```

`ninja -C build dwarf` builds the decomp once more for its type information, which is
how the port converts the game's files. The first build of both takes a while.

You get `build/tgg-melee`, and `build/tgg-melee-sdk`, the SDK mods build against.

## Run it

```sh
build/tgg-melee ~/melee.iso
```

The first run converts the disc's files for the port and keeps them in
`~/.local/share/tgg-melee/native.pack`, which takes a few seconds. Saves go in
`~/.local/share/tgg-melee/USA/`. Set `TGG_MELEE_ISO=~/melee.iso` to leave the path off.

Everything the game prints goes to the terminal. That's the log, and it's where your mod's
lines show up too.

## Your first mod

A mod is its own folder, outside the port's repository. Start from the template:

```sh
cp -r ~/tgg-melee/mods/examples/template ~/my-mod
cd ~/my-mod
```

It's a `manifest.json` (the mod's id, name and version), a `CMakeLists.txt` and
`src/mod.c`. Build it against the SDK, still in the `nix develop` shell:

```sh
cmake -S . -B build -G Ninja -DTGG_SDK=$HOME/tgg-melee/build/tgg-melee-sdk
cmake --build build
```

The built mod is the folder `build/mods/my-mod`. Mods are installed by putting their folder
in `~/.local/share/tgg-melee/mods`. A link means every rebuild is installed too:

```sh
mkdir -p ~/.local/share/tgg-melee/mods
ln -s ~/my-mod/build/mods/my-mod ~/.local/share/tgg-melee/mods/my-mod
```

Run the game again:

```sh
~/tgg-melee/build/tgg-melee ~/melee.iso
```

At startup the log lists every mod it loaded, and the template says hello:

```text
mods: loading from /home/you/.local/share/tgg-melee/mods
mods: tgg.ucf 0.84.0 (built in, counted: code)
mods: tgg.unlocks 1.0.0 (built in, counted: code)
mods: my-mod 0.1.0 (counted: code)
mods: ftCo_8009980C: 0 before, 0 after, replaced by tgg.ucf
mods: ftCo_80099794: 0 before, 0 after, replaced by tgg.ucf
mods: gmMainLib_8015FA34: 0 before, 1 after
mods: gmMainLib_8015F600: 0 before, 1 after
mods: 3 of 3 loaded, 0 files in use (0 with archives), 0 left out, 0.00 s
my-mod: hello
mods: mod-set id 2aef62ae7e99828a, from tgg.ucf, tgg.unlocks, my-mod and 0 counted files
```

`tgg.ucf` and `tgg.unlocks` are built into the port and load the same way your mod does.
Start a VS match and you get a line per fighter:

```text
my-mod: P1 spawned
my-mod: P2 spawned
```

## Change something

Open `src/mod.c` and make it log each hit. Add this at the end:

```c
static void on_damaged(Fighter_GObj* gobj, const tgg_damage* dmg)
{
    tgg_log("P%d took %.1f%%", GET_FIGHTER(gobj)->player_idx + 1, (double) dmg->amount);
}
TGG_ON(fighter_damaged, on_damaged);
```

Rebuild with `cmake --build build`, restart the game, and hit someone.

To turn a mod off without removing it, rename its folder in the mods folder to start with
a dot (`.my-mod`).

## Next

- [Writing mods](writing-mods.md): events, hooks and state, and when to use which
- [Examples](../mods/examples/): an event logger, an after hook, a replacement
- [Debugging](debugging.md), when the log says your mod was refused
