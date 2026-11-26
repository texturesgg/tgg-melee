# tgg-melee

A native PC port of Super Smash Bros. Melee (NTSC 1.02), built from the
[doldecomp/melee](https://github.com/doldecomp/melee) decompilation to be easy to mod. It
has a mod loader built in: mods are Luau scripts, or C code written against its API or the
game's own source, plus game files. You need your own disc image; no game data is in this
repository.

To play or make mods, see [textures.gg](https://textures.gg) and the
[mod documentation](https://textures.gg/docs/mods) (source in [docs/](docs/index.md)).

## What you need

- Linux or Windows on x86-64, with a CPU from 2013 or later (one with FMA instructions:
  Intel Haswell, AMD Piledriver or newer), or macOS on Apple silicon
- a Melee NTSC 1.02 disc image (`GALE01`, revision 2)

## Building

To play or make mods you don't build anything. Install `tgg`, run `tgg port install`, and
see [the quickstart](docs/start/quickstart.md). To work on the port itself you need
[Nix](https://nixos.org/download/) with flakes turned on, which brings the compiler and
every library. It's all in [BUILDING.md](BUILDING.md); in short, in
`nix develop`:

```sh
cmake -S . -B build -G Ninja && ninja -C build dwarf && ninja -C build
build/tgg-melee ~/melee.iso
```

The first run converts the disc's archives for the port (a few seconds) and keeps them in
`~/.local/share/tgg-melee/` (`native-*.pack`). Saves are in `~/.local/share/tgg-melee/USA/`.
Controllers go through SDL, the official GameCube adapter included. The game's log goes
to the terminal.

## Windows (cross-compiled)

`nix develop .#windows` has MinGW-w64 GCC (the game needs GCC, so one MinGW toolchain builds
everything), a Rust toolchain with the `x86_64-pc-windows-gnu` target, and Wine. Dawn, SDL3
and nod are prebuilt DLLs, used through their C interfaces.

```sh
nix develop .#windows --command bash -c '
  cmake -S . -B build-win -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/mingw-w64-x86_64.cmake \
    -DTGG_TYPES_FILE=<types.bin from a Linux build> &&
  ninja -C build-win'
```

`build-win/tgg-melee.exe` runs with the DLLs beside it, with the mod runtime: script mods,
and C mods built as `mod.dll` against the SDK in `build-win/tgg-melee-sdk`.
`scripts/windows-smoke.sh <build dir> <disc image>` runs it under Wine on an X display
(`TGG_BACKEND=null` draws nothing, `vulkan` goes through Wine's winevulkan). `ctest --test-dir
build-win` runs the mod runtime's tests and builds the example mods under Wine
(`scripts/wine-run.sh` is ctest's emulator). A scripted match needs a save card in Wine's
`%LOCALAPPDATA%` (the `drive_c/users/<you>/AppData/Local/tgg-melee/USA` folder of the prefix),
as the Linux harness's seed card has, or the new-save prompts shift the menu inputs.

## macOS (Apple silicon)

`nix develop` on an Apple silicon Mac has the tools: GCC for the game (it needs GCC), the
shell's clang for C++ and Objective-C (aurora and its Metal binding), the macOS 15 SDK, SDL3
and Rust. Dawn and nod come prebuilt. The converter's types come from the decomp's DWARF
build, which only builds on Linux: copy `game/build/melee-dwarf/melee.elf` from a Linux build
and point at it, or pass a `types.bin` with `-DTGG_TYPES_FILE`.

```sh
nix develop --command bash -c '
  cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/macos.cmake \
      -DMELEE_DWARF_ELF=<melee.elf from a Linux build> &&
  ninja -C build && ctest --test-dir build'
build/tgg-melee ~/melee.iso
```

Without Nix, Homebrew and Xcode do the same (`brew install cmake ninja gcc@15 sdl3 rustup`,
then `rustup-init`); the toolchain file finds Homebrew's GCC and Xcode's clang.

It draws with Metal and keeps its pack and saves in `~/Library/Application Support/tgg-melee`.
The mod runtime works as on Linux (mods are `mod.so` bundles built against
`build/tgg-melee-sdk`, with the same toolchain file), and Slippi replays play frame for frame
as they do on Linux. What's particular to it:

- The game is assembled through `mods/tools/macos-as.sh`, which drops the table of entry pads
  GCC writes (Apple's assembler refuses its section name) and makes float-to-unsigned
  conversions wrap as they do on x86-64 instead of stopping at 0. Mods built against the SDK
  go through it too.
- The executable links with `-no_deduplicate`, so the linker doesn't fold identical
  functions into one body that a hook on any of them would take.
- Its code pages can't be made writable, so hooking a function maps a changed copy of its
  page over it. The hooks' stubs live in memory set aside above the executable as the
  process starts.
- Rollback watches 16 KB pages, and the write faults arrive as SIGBUS.

## Releases

A release is a build for Linux x86-64, Windows x86-64 and macOS arm64 that runs without Nix
or any other tool. Players get it through `tgg port install`. `scripts/release.sh` makes one
platform's files in `dist/`; CI makes all three for every `v*` tag and attaches them to a draft
GitHub release (`.github/workflows/release.yml`):

```sh
nix develop --command scripts/release.sh                                    # Linux
nix develop .#windows --command scripts/release.sh --target windows \
    --types build-release/types.bin                                         # Windows
nix develop --command scripts/release.sh --target macos --types types.bin   # macOS, on a Mac
```

The converter's types come from the decomp's DWARF build, which only builds on Linux, so the
Windows and macOS builds take the `types.bin` of a Linux build of the same commit.

For each platform (`x86_64-linux`, `x86_64-windows`, `aarch64-macos`) a release has:

- `tgg-melee-<version>-<platform>.tar.gz`: the game. Unpack it anywhere and run
  `tgg-melee <disc image>`. It holds the executable, `types.bin`, `dat_symbols.txt`, its
  libraries and `default-mods/`.
- `tgg-melee-sdk-<version>-<platform>.tar.gz`: the SDK for that build, with the game's
  source in `game/` and the mod docs in `docs/`. Mods build against it with
  `-DTGG_SDK=<the unpacked folder>` (on macOS also `-DCMAKE_TOOLCHAIN_FILE=<it>/toolchain.cmake`).
- `release-<target>.json`: the version, layout id, the GCC and nixpkgs revision it was built
  with, and each archive's size and SHA-256. `<target>` is `x86_64-linux-gnu`,
  `x86_64-windows-gnu` or `aarch64-apple-darwin`.

The game's and the SDK's archives also have `LICENSE`, `LICENSES.md`, `SOURCE.txt` (where this
build's source is) and `THIRD-PARTY-NOTICES.txt`, which `scripts/notices.py` writes from
`licenses/third-party.json` ([LICENSES.md](LICENSES.md)).

Linux also has `tgg-melee-<version>-x86_64-linux-debug.tar.gz`, the debug info
(`tgg-melee.debug`; unpack it over the game and gdb finds it), and `release.json`, a copy of
its `release-x86_64-linux-gnu.json` for older `tgg`. `SHA256SUMS` covers every file.

What each platform needs:

- Linux: glibc 2.34 or later (Ubuntu 22.04, Debian 12, Fedora 35 and newer) and what any
  desktop has: X11 or Wayland, a Vulkan driver, PulseAudio or ALSA, and udev. zlib and zstd
  come with it, in `lib/`. The build is the Nix build with `-DTGG_PORTABLE=ON`: the C++
  runtime is linked in, calls to glibc functions newer than 2.34 go to their older versions
  (`host/glibc_compat.c`), and the script points the executable at the system's
  `/lib64/ld-linux-x86-64.so.2` and its own `lib/`. It refuses a build that needs a newer
  glibc or names the Nix store. Mods are held to the same glibc by the SDK.
- Windows 10 or 11. Every DLL is beside `tgg-melee.exe`, including the Microsoft Visual C++
  runtime that Dawn and its shader compiler need (the release workflow takes it from a
  Windows runner and passes it as `TGG_VC_RUNTIME`). The script refuses a DLL import that is
  neither bundled nor part of Windows.
- macOS 13 or later on Apple silicon. The libraries are in `lib/`, named through
  `@executable_path`, and everything is signed ad hoc. The script refuses a library loaded
  from the Nix store or Homebrew.

`default-mods/` holds the mods `tgg port install` installs with the game, each as
`TggMod.cmake` installs a mod: `<id>/` with its manifest, library and folders.
`TGG_DEFAULT_MODS` names their source folders, separated by spaces, and the script builds
them against the packaged SDK; without it a release has none.

Before it writes `release-<target>.json`, the script unpacks the archives, builds the SDK's
examples and a mod with a static hook against the unpacked SDK, and runs the unpacked game
headless with them, then with the default mods, failing if any isn't loaded. It needs a disc
image (`TGG_MELEE_ISO`), and bwrap on Linux, Wine and bwrap for Windows; without them the
check is skipped, loudly.

Versions are the tags, `vX.Y.Z`. A release that changes the layout id is a new minor
version, and a patch release keeps it, so mods built for 1.0.0 load on 1.0.1.
`tgg-melee --version` prints the version and layout id.

## License

The port's own code is under the GNU General Public License, version 3 or later
([LICENSE](LICENSE)). `game/` is doldecomp/melee's decompilation, which carries no license, and
the code in `extern/` and `game/tools/` is under its own licenses. [LICENSES.md](LICENSES.md)
lists everything.

## Environment variables

Mod settings live in **Options > Mods** in-game. Runtime paths and overrides can be set with
environment variables:

| Variable | Meaning |
| --- | --- |
| `TGG_MELEE_ISO` | the disc image, if not given as an argument |
| `TGG_MODS_DIR` | the mods folder, default `~/.local/share/tgg-melee/mods` |
| `TGG_SETTINGS` | the mods' settings file, default `~/.local/share/tgg-melee/settings.json` |
| `TGG_NATIVE_PACK` | the converted archives, default `native-<version>-<fingerprint>.pack` in `~/.local/share/tgg-melee/` |
| `TGG_CACHE_DIR` | the cache, default `~/.cache/tgg-melee` |
| `TGG_TYPES`, `TGG_SYMBOLS` | the converter's inputs, default beside the executable |
| `TGG_THREADS` | threads for conversion, default one per CPU |
| `TGG_AUDIO_DUMP` | a `.wav` path: writes the game's audio there instead of playing it |

The data and cache folders
follow `XDG_DATA_HOME` and `XDG_CACHE_HOME`. Variables for scripted and off-screen runs are
in [docs/ship/testing.md](docs/ship/testing.md#headless-runs).

## Mods

Each folder in the mods folder with a `manifest.json` is a mod. Nothing is built into the
port: UCF is the `tgg.ucf` mod, and unlocking everything is `tgg.unlocks`.
[docs/](docs/index.md) covers writing, building and installing mods, and [mods/](mods/README.md)
is the runtime itself.

## How it works

`game/` is doldecomp/melee as a git subtree. Changes to it are ordinary commits, and
`git subtree pull --prefix=game https://github.com/doldecomp/melee master --squash` brings
in upstream. The port's own code is `host/`, on top of
[aurora](https://github.com/texturesgg/aurora) (`extern/aurora`), which provides the
GameCube SDK on PC.

### Archives in the native layout

The game reads its `.dat` archives in place as C structs. The port converts each archive
to the layout a 64-bit little-endian build reads, using the decomp's own types:
`melee-dat convert` (in `game/tools/dat-cli`) walks an archive from its root symbols,
byte-swaps every typed scalar, widens every pointer to 8 bytes, reorders bitfields and
moves fields to their native offsets. Bytes no type describes are copied as they are, so
how much of an archive the decomp types decides how much of it converts.

The converter is a library (`melee_dat::project`, `convert_file`: a file's name and bytes
in, its converted archives and their hashes out, including the archives packed inside it).
The port links it as a Rust staticlib (`host/convert`, a C ABI in `tgg_convert.h`), so
players convert from their own disc and their mods with no build step, and
`melee-dat convert` is the same code run over a directory.

`types.bin` holds the decomp's types in the compact form `melee-dat types export` writes,
made from this tree's DWARF build of `game/`. CMake builds `melee-dat` and exports again
whenever the DWARF build changes. `-DMELEE_DWARF_ELF=<path>/melee.elf` (or
`$MELEE_DWARF_ELF`) uses another ELF, and `-DTGG_TYPES_FILE=<types.bin>` an export you
have. `dat_symbols.txt` is copied from `game/config/GALE01`. CMake builds the converter
with a custom target that runs `cargo` (the toolchain comes from the root flake, at the
nixpkgs revision `game/flake.lock` pins).

### The pack

The pack holds every archive of the disc in the native layout. The port makes it
itself, from the disc, the first time it runs and whenever its converter version or types
change. It is named after both (`native-<version>-<fingerprint>.pack`), so a game with
another converter makes its own pack beside it and never replaces one a running game has
mapped; the port deletes the older ones once they aren't open. It converts the disc's
~900 archive files on every CPU, printing progress.
`melee-dat convert --types types.bin --pack native.pack` (from `game/`) writes the same
bytes.

Mods' archives go through the same library at startup and are cached in
`<cache>/mods/` by the SHA-256 of the file ([docs/guides/skins-and-files.md](docs/guides/skins-and-files.md)).

### Running the converter by hand

To run `melee-dat` yourself, extract the disc's files to `game/orig/GALE01/files`, then
from `game/`:

```sh
nix build .#melee-dwarf -o build/melee-dwarf   # the types, as PowerPC DWARF
export MELEE_DWARF_ELF=$PWD/build/melee-dwarf/melee.elf
nix shell nixpkgs#cargo nixpkgs#rustc nixpkgs#gcc --command \
  cargo build --release -p melee-dat
build/cargo/release/melee-dat convert -a PlCo.dat -o build/native
build/cargo/release/melee-dat symbols coverage --by owner -a PlCo.dat
```

`convert` prints, per archive, the bytes it converted and copied, the pointers it
converted, and what it could not: relocated words outside any typed object (`rawrel`),
pointers into the middle of an object (`inter`), non-zero pointer fields that are not
relocated (`unrel`), unions with pointers it could not choose a member of (`ambig`),
overlapping objects (`ovrlp`) and types whose computed GameCube layout differs from the
DWARF (`layout`).

### Audio

The game plays sound through its own synth (`.ssm` sample banks, the `.sem` effect
scripts, `.hps` music streams) on top of the GameCube's AX voice mixer. The disc's files
are big-endian with 32-bit offsets, so on PC the synth reads a bank or stream header with
byte swaps and builds native structures from it (`synth.c` and `axdriver.c`, under
`TARGET_PC`). Sample data goes to ARAM as it is, through the same disc and ARAM transfer
path the console uses.

`host/sdk/audio.c` implements AX: voices decode DSP-ADPCM and PCM out of ARAM, resample,
apply the volume envelope, the L/R mix, ITD and the two auxiliary buses (the game's
standard reverb and delay), and the game's frame callback runs every 5 ms of audio. It
mixes on the game thread, where the console would take the AX interrupt, and plays
through SDL. `TGG_AUDIO_DUMP=<path.wav>` writes the mix to a 32 kHz stereo WAV instead of
opening an audio device.
