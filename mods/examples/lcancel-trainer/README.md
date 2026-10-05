# L-cancel trainer

Logs whether each aerial landing was L-canceled. It shows:

- an after hook: `TGG_AFTER(ftCo_LandingAir_IASA, ...)` runs after the game's own function,
  with the same argument, every frame of an aerial landing
- reading fighter state and the controller from the game's own structs
- `TGG_INIT`, which runs once before the game starts

It only reads, but like every mod with code it counts toward the mod-set id.

## Build and run

From a `nix develop` shell of tgg-melee ([getting started](../../../docs/getting-started.md)),
in this folder:

```sh
cmake -S . -B build -G Ninja -DTGG_SDK=$HOME/tgg-melee/build/tgg-melee-sdk
cmake --build build
TGG_MODS_DIR=$PWD/build/mods ~/tgg-melee/build/tgg-melee ~/melee.iso
```

## What to look for

`tgg.lcancel-trainer: online` at startup. Then go to Training mode and land some aerials:

```text
tgg.lcancel-trainer: P1 aerial landing, frame 1.37: missed
tgg.lcancel-trainer: P1 aerial landing, frame 1.37: L-cancel
```

The frame is fractional because the landing animation doesn't play at speed 1. The mod
only logs on the landing's first frames, so you get about one line per landing.
