# Multi-file

Sums each player's damage taken over a match and logs the totals at the end. It shows:

- a mod split across files: every `.c` file under `src/` is built in, here `mod.c` (the
  events) and `tally.c` (the state and the report)
- game functions used from more than one file; the build reads each file's use of the game
- state that rolls back, kept in a file of its own: `TGG_STATE` in `tally.c`

It only reads what the events give it, but like every mod with code it counts toward the
mod-set id.

## Build and run

From a `nix develop` shell of tgg-melee ([getting started](../../../docs/getting-started.md)),
in this folder:

```sh
cmake -S . -B build -G Ninja -DTGG_SDK=$HOME/tgg-melee/build/tgg-melee-sdk
cmake --build build
TGG_MODS_DIR=$PWD/build/mods ~/tgg-melee/build/tgg-melee ~/melee.iso
```

## What to look for

Play a VS match. The log shows each hit, and at the end the totals:

```text
tgg.multi-file: P2 now at 7.0%
tgg.multi-file: P2 (character 2, 3 stocks left) took 31.0% in total
```
