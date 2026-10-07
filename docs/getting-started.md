# Getting started

This gets you from nothing to your own mod running in the game. You don't build the port
for this. The `tgg` command line installs a release of it, and builds and runs your mod.
(If you want to work on the port itself, that's [building the port](building-the-port.md).)

## What you need

- Linux on x86-64 with glibc 2.34 or later (Ubuntu 22.04, Debian 12, Fedora 35 and newer).
  Windows and macOS aren't supported yet.
- A Melee disc image: NTSC 1.02 (`GALE01`, revision 2). Nothing from the game is shipped
  with the port, it reads your disc.
- A controller. Anything SDL knows works, including the official GameCube adapter. There's
  no keyboard mapping.
- GCC 12 or later and CMake 3.25 or later to build mods. Ninja is optional but faster. You
  probably have these already, and `tgg doctor` below tells you what to install if not.
- X11 or Wayland and a Vulkan driver, which any desktop has. On NixOS, see
  [running on NixOS](debugging.md#running-on-nixos).

## Get tgg

```sh
curl -fsSL https://textures.gg/install.sh | sh
```

It puts `tgg` in `~/.local/bin`, so make sure that's on your `PATH`. Then install the game
and the SDK mods build against, and tell it where your disc is:

```sh
tgg port install 0.1.0-rc.5
tgg sdk install
tgg config set iso ~/melee.iso
```

`tgg port install` with no version gets the latest release, but right now there are only
release candidates, so you have to name one. `0.1.0-rc.5` is the newest.

Then run the check:

```sh
tgg doctor
```

It lists what's there and what isn't, and prints the command that fixes each missing thing
for your system. Once everything's `ok` you're set.

## Your first mod

```sh
tgg mod new my-mod --id me.my-mod --name "My mod"
cd my-mod
```

That copies the SDK's template into `my-mod`, gives it your id and name, runs `git init`
and builds it once. An id is 1 to 64 characters of `a-z`, `0-9`, `.`, `-` and `_`, like
`yourname.my-mod`. You get:

```text
manifest.json    the mod's id, name and version
src/mod.c        the code
CMakeLists.txt   builds src/ against the SDK, if you'd rather use CMake than tgg
.clangd          points clangd at the build's compile_commands.json
```

Now run it:

```sh
tgg mod dev
```

That builds the mod (with debug info, no optimizing) and starts the game with it loaded. The
mod is only there for that session. Close the game, or press Ctrl-C, and `tgg mod dev`
takes it out again.

The first time, the game converts your disc's files for the port, which takes a few
seconds. It keeps them in `~/.local/share/tgg-melee/native.pack`. A fresh data folder also
has no save, and the game asks to create one at the memory card prompt. Press A through it.
Saves are in `~/.local/share/tgg-melee/USA/`.

Everything the game prints goes to the terminal. That's the log, and it's where your mod's
lines show up. At startup it lists every mod it loaded, and the template says hello:

```text
mods: loading from /home/you/.local/share/tgg-melee/mods
mods: tgg.ucf 0.84.0 (built in, counted: code)
mods: tgg.unlocks 1.0.0 (built in, counted: code)
mods: me.my-mod 0.1.0 (counted: code)
mods: ftCo_8009980C: 0 before, 0 after, replaced by tgg.ucf
mods: ftCo_80099794: 0 before, 0 after, replaced by tgg.ucf
mods: gmMainLib_8015FA34: 0 before, 1 after
mods: gmMainLib_8015F600: 0 before, 1 after
mods: 3 of 3 loaded, 0 files in use (0 with archives), 0 left out, 0.00 s
me.my-mod: hello
mods: mod-set id 2aef62ae7e99828a, from tgg.ucf, tgg.unlocks, me.my-mod and 0 counted files
```

`tgg.ucf` and `tgg.unlocks` are built into the port and load the same way your mod does.
Start a VS match and you get a line per fighter:

```text
me.my-mod: P1 spawned
me.my-mod: P2 spawned
```

If a mod doesn't load, the log says why. [Debugging](debugging.md#refused-mods) goes
through the messages.

## Change something

Open `src/mod.c` and make it log each hit. Add this at the end:

```c
static void on_damaged(Fighter_GObj* gobj, const tgg_damage* dmg)
{
    tgg_log("P%d took %.1f%%", GET_FIGHTER(gobj)->player_idx + 1, (double) dmg->amount);
}
TGG_ON(fighter_damaged, on_damaged);
```

Run `tgg mod dev` again and hit someone:

```text
me.my-mod: P2 took 7.0%
```

You can leave it running instead. `tgg mod dev --watch` rebuilds every time you save a
file (`src/`, `include/`, `files/`, `assets/` or the manifest) and restarts the game when the
build works. Ctrl-C ends it.

## Build it for real

```sh
tgg mod build
```

That compiles with optimizing on, checks the mod the way the game will when it loads it,
and packs it into `build/me.my-mod-0.1.0.zip`. The check catches a mod that calls
something the game doesn't have, so you hear about it here and not at startup. To install
the package yourself:

```sh
tgg mod install build/me.my-mod-0.1.0.zip
tgg mod list
```

`tgg mod disable me.my-mod` turns an installed mod off without removing it, and `enable`
turns it back on. An installed mod is a folder in `~/.local/share/tgg-melee/mods`, and a
folder that starts with a dot is off. Set `TGG_MODS_DIR` to use another mods folder.

## Reading the docs and the game's code

```sh
tgg docs writing-mods
```

opens a page of these docs for the game you have installed, and works offline too. The
pages are also in `$(tgg sdk path)/docs`. The SDK has the game's own source in
`$(tgg sdk path)/game`, which is what you read to find what to hook, and a few small mods
in `$(tgg sdk path)/examples`. Start one of those with `tgg mod new dmg --example
damage-log`.

If your editor uses clangd, the first build writes `build/compile_commands.json`, and the
template's `.clangd` points at it, so you get completion and go-to-definition into the
game's headers.

## Using CMake directly

`tgg mod build` and `tgg mod dev` don't need the template's `CMakeLists.txt`. They write
their own small CMake project for your `manifest.json` and `src/**/*.c`, so a mod builds
the same way here and on textures.gg. If you'd rather drive CMake yourself, the template's
`CMakeLists.txt` does the same with the SDK's `TggMod.cmake`:

```sh
cmake -S . -B build/cmake -G Ninja -DTGG_SDK=$(tgg sdk path)
cmake --build build/cmake
```

The mod lands in `build/cmake/mods/me.my-mod/`. To try it, put that folder in the mods
folder, or point the game at the folder that holds it: `TGG_MODS_DIR=$PWD/build/cmake/mods
tgg port run`.

## Next

- [Writing mods](writing-mods.md): events, hooks and state, and when to use which
- [State and rollback](state-and-rollback.md): what simulation code can read and keep
- [Examples](../mods/examples/): an event logger, an after hook, a replacement
- [Debugging](debugging.md): the log, refused mods, gdb, running without a controller
