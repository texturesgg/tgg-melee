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

To run it, extract the disc's files to `game/orig/GALE01/files`, then from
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
