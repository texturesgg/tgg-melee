# Mod template

The smallest useful mod, to copy and start from. It logs a line when the game starts and
one each time a fighter appears.

```text
manifest.json    the mod's id, name, version and netplay class
CMakeLists.txt   builds src/ against tgg-melee's SDK
src/mod.c        the code
.clangd          points clangd at the build's compile_commands.json
```

## Make it yours

Copy the folder out of the tgg-melee repository, then give the mod an id of its own in
`manifest.json`: 1 to 64 characters of `a-z`, `0-9`, `.`, `-` and `_`. The id names the
installed folder and is how the log and other mods refer to it.

```sh
cp -r ~/tgg-melee/mods/examples/template ~/my-mod
cd ~/my-mod
```

## Build and run

From a `nix develop` shell of tgg-melee ([getting started](../../../docs/getting-started.md)):

```sh
cmake -S . -B build -G Ninja -DTGG_SDK=$HOME/tgg-melee/build/tgg-melee-sdk
cmake --build build
TGG_MODS_DIR=$PWD/build/mods ~/tgg-melee/build/tgg-melee ~/melee.iso
```

The log shows `my-mod: hello` at startup and `my-mod: P1 spawned` when a match starts.

Add `.c` files under `src/` as the mod grows: every `src/**/*.c` is built in.

Editors that use clangd (VS Code with the clangd extension, Zed, Neovim) get completion and
go-to-definition across the mod and the game after the first build.