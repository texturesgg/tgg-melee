# tgg-melee

A native port of Super Smash Bros. Melee (NTSC 1.02), built from the
[doldecomp/melee](https://github.com/doldecomp/melee) decompilation to be
easy to mod. You need your own disc image; no game data is in this
repository.

- `game/` is doldecomp/melee as a git subtree. Changes to it are ordinary
  commits, and `git subtree pull --prefix=game https://github.com/doldecomp/melee master --squash`
  brings in upstream.

## Archives in the native layout

The game reads its `.dat` archives in place as C structs. The port converts
each archive to the layout a 64-bit little-endian build reads, using the
decomp's own types: `melee-dat convert` (in `game/tools/dat-cli`) walks an
archive from its root symbols, byte-swaps every typed scalar, widens every
pointer to 8 bytes, reorders bitfields and moves fields to their native
offsets. Bytes no type describes are copied as they are, so how much of an
archive the decomp types decides how much of it converts.

The converter is a library (`melee_dat::project`, `convert_file`: a file's
name and bytes in, its converted archives and their hashes out, including the
archives packed inside it). The port links it as a Rust staticlib
(`host/convert`, a C ABI in `tgg_convert.h`), so players convert from their own
disc and their mods with no build step, and `melee-dat convert` is the same
code run over a directory.

### Building the port

The port needs two files beside the executable, which the build installs:

- `types.bin`, the decomp's types in the compact form `melee-dat types export`
  writes, made from this tree's DWARF build of `game/` (`ninja -C build
  dwarf`, which runs `nix build ./game#melee-dwarf`). CMake builds `melee-dat`
  and exports again whenever the DWARF build changes. Rebuild the DWARF after
  changing types or `DAT_*` annotations; the build warns when a game header is
  newer than it. `-DMELEE_DWARF_ELF=<path>/melee.elf` (or `$MELEE_DWARF_ELF`)
  uses another ELF, and `-DTGG_TYPES_FILE=<types.bin>` an export you have.
- `dat_symbols.txt`, copied from `game/config/GALE01`.

```sh
nix develop --command bash -c \
  'cmake -S . -B build -G Ninja && ninja -C build dwarf && ninja -C build'
```

CMake builds the converter with a custom target that runs `cargo` (the
toolchain comes from the root flake, at the nixpkgs revision `game/flake.lock`
pins). `$TGG_TYPES` and `$TGG_SYMBOLS` point the port at other copies.

### The pack

`native.pack` holds every archive of the disc in the native layout. The port
makes it itself, from the disc, the first time it runs and whenever it was
made by another converter version or other types (the pack's header records
both). It converts the disc's ~900 archive files on every CPU, printing
progress; `tgg-melee --build-pack <disc image>` makes it and exits.
`melee-dat convert --types types.bin --pack native.pack` (from `game/`)
writes the same bytes.

| Variable | Meaning |
| --- | --- |
| `TGG_MELEE_ISO` | the disc image, if not given as an argument |
| `TGG_NATIVE_PACK` | the pack, default `$XDG_DATA_HOME/tgg-melee/native.pack` (`~/.local/share/...`) |
| `TGG_MODS_DIR` | the mods directory, default `<data dir>/tgg-melee/mods` |
| `TGG_UCF` | `0` turns off the built-in UCF module (dashback and shield drop fixes), on by default |
| `TGG_UNLOCK_ALL` | `0` turns off the built-in unlocks module, which starts a new save with everything unlocked, on by default |
| `TGG_CACHE_DIR` | the cache, default `$XDG_CACHE_HOME/tgg-melee` (`~/.cache/...`) |
| `TGG_TYPES`, `TGG_SYMBOLS` | the converter's inputs, default beside the executable |
| `TGG_THREADS` | threads for conversion, default one per CPU |

### Mods

Each folder of the mods directory holding a `manifest.json` is a mod, and
its name is its id:

```text
mods/<id>/manifest.json
mods/<id>/mod.so              native code that hooks game functions
mods/<id>/files/<disc path>   replaces that disc file, e.g. files/PlMrNr.dat
mods/<id>/assets/<path>       a new file, at /mods/<id>/<path> on the disc
```

[`mods/README.md`](mods/README.md) covers writing, building and loading mods
with code; the build writes the SDK mods build against to
`<build>/tgg-melee-sdk`.

The modules built into the executable (UCF, unlocks; `mods/README.md`) load first,
by the same path, and appear in the log as `built in`. Mods load in the bytewise
order of their ids, after the mods they depend on.
When more than one replaces a file, the later one wins and the log says which
file lost. Paths compare without case; a `files/` path the disc doesn't have
is refused (new files go in `assets/`). Files are served to the game through
aurora's disc overlay.

At startup each `.dat` and `.usd` in a mod is converted through the library
and kept in `<cache>/mods/` by the SHA-256 of the file (plus the converter
version and types), in the pack format, so it converts once. The log warns when
a replacement leaves more places unconverted than the disc's file does, or
when a file holds no archives the converter reads. If a fighter, stage or
item file a mod replaces (`Pl??.dat`, `PlCo.dat`, `Pl??AJ.dat`, `Gr*`, `It*`),
or one of its own `assets/` archives, fails to convert, the whole mod is
refused, since it can't run as made. Any other file that fails to convert is
left out and the disc's file stays. Either way the log says why, and startup
goes on.

### Running the tool by hand

To run `melee-dat` yourself, extract the disc's files to `game/orig/GALE01/files`, then from
`game/`:

```sh
nix build .#melee-dwarf -o build/melee-dwarf   # the types, as PowerPC DWARF
export MELEE_DWARF_ELF=$PWD/build/melee-dwarf/melee.elf
nix shell nixpkgs#cargo nixpkgs#rustc nixpkgs#gcc --command \
  cargo build --release -p melee-dat
build/cargo/release/melee-dat convert -a PlCo.dat -o build/native
build/cargo/release/melee-dat symbols coverage --by owner -a PlCo.dat
```

`convert` prints, per archive, the bytes it converted and copied, the
pointers it converted, and what it could not: relocated words outside any
typed object (`rawrel`), pointers into the middle of an object (`inter`),
non-zero pointer fields that are not relocated (`unrel`), unions with
pointers it could not choose a member of (`ambig`), overlapping objects
(`ovrlp`) and types whose computed GameCube layout differs from the DWARF
(`layout`). `nix build` only sees files git tracks: `git add` new files
before rebuilding the DWARF.

## Audio

The game plays sound through its own synth (`.ssm` sample banks, the `.sem`
effect scripts, `.hps` music streams) on top of the GameCube's AX voice mixer.
The disc's files are big-endian with 32-bit offsets, so on PC the synth reads a
bank or stream header with byte swaps and builds native structures from it
(`synth.c` and `axdriver.c`, under `TARGET_PC`). Sample data goes to ARAM as it
is, through the same disc and ARAM transfer path the console uses.

`host/sdk/audio.c` implements AX: voices decode DSP-ADPCM and PCM out of ARAM,
resample, apply the volume envelope, the L/R mix, ITD and the two auxiliary
buses (the game's standard reverb and delay), and the game's frame callback runs
every 5 ms of audio. It mixes on the game thread, where the console would take
the AX interrupt, and plays through SDL. `TGG_AUDIO_DUMP=<path.wav>` writes the
mix to a 32 kHz stereo WAV instead of opening an audio device.
