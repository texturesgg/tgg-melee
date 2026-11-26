---
title: Rollback
description: Drive rollback netplay frames, frame confirmation, and checksums.
---

# Rollback

Rollback netplay runs the game ahead on a guess of the other player's input, and when the
real input arrives and differs, it puts the game back to the frame the guess was first used
on and runs the frames since again. The port does the saving, restoring and re-running; a
netplay mod decides when, from what it hears on the network. [`tgg/rollback.h`](../../mods/include/tgg/rollback.h)
is the API, and the [`advance`](../reference/events.md#advance) event is where a mod uses it.

Your simulation code has to follow the [rules for simulation code](state-and-rollback.md)
for any of this to work. This page is for the mod that drives rollback.

## Turning it on

```c
#include "tgg/rollback.h"

static void init(void)
{
    tgg_rollback_init(8);
}
TGG_INIT(init);
```

From the next match on, the port saves the simulation's state before every logic frame of a
match and keeps the last 8, so a rollback can go back 8 frames. Outside a match nothing is
saved.

It can also be called any time outside a match, and `tgg_rollback_init(0)` turns it off from
the next match on. A netplay mod turns it on when a session starts and off when it ends, so
the matches played offline don't pay for saving (and synctest, which skips a match with
rollback on, checks them). The last call wins.

What it costs, measured on a Ryzen 7 9800X3D over whole matches:

- Saving a frame takes about 0.15 ms. The state is the game's memory, about 34 MB (24 MB of it
  is MEM1, the game's heaps), but a frame writes only about 200 of its pages: the port keeps
  the pages read-only, and the first write to one after a save keeps a copy of it. 8 frames
  kept is a few MB of copies.
- Restoring takes well under a millisecond (0.7 ms back 7 frames), plus the frames run
  again, each cheaper than a normal frame since nothing is drawn.

Every match, with rollback on or off, runs on the same timing, so the simulation comes out the
same on every machine, in every re-run, and in a replay of a match played online or offline:

- **The frame boundary.** Disc reads, ARAM copies and memory card calls the game starts are
  finished, and their completions delivered, at the boundary before the next logic frame,
  whatever the disc's speed. Alarms fire at the boundary too, not in the middle of a frame.
  The game sees a file it streams (a Stadium transformation, a sound bank) finish loading
  sooner than on a console; the frame it finishes on is the same on every machine.
- **Sound.** The game's sound code decides things the simulation reads (whether a voice is
  free, a random pan), so the mixer runs at each boundary, as many 5 ms mixer frames as the
  logic frames so far call for, instead of following the wall clock. A re-run mixes again
  without playing. What's heard is then kept in step with the device on the output side
  only, after the mix: logic frames come at the game's 60 Hz poll rate, a little faster than the
  59.94 Hz fields the mixer counts them in, and the device plays at its own rate besides, so
  the sound waiting for the device is kept near 12 ms (about 25 ms on average, plus the
  device's own buffer) by playing up to 0.5% faster or slower, and whole 5 ms frames are
  dropped only when far over, as after a hitch or at a speed above 1. The game's sound code
  never sees any of it. `TGG_AUDIO_LATENCY=1` logs how much is waiting once a second.
- **The RNG.** Presentation code (particles, effects drawn on screen) draws from the game's
  RNG too, a different number of times on each machine. Each frame starts from the seed the
  frame before it left, so those draws never reach the simulation.
- **ARAM.** The game streams files into ARAM and copies them back as it needs them. Each copy
  into ARAM keeps what it overwrote, and a rollback puts that back.
- **One logic frame per displayed frame.** The game's drawing writes a little state the
  simulation reads, so each logic frame is drawn once, as on a console. A game running behind
  runs slower instead of running several frames before one drawing (and faster than 1,
  `tgg_set_speed` has no effect); the other machine waits for it. With rollback off, a
  displayed frame can run several logic frames (a speed above 1, catching up after a slow
  frame), each drawn without being shown before the next runs.
- **Drawing.** The game's drawing writes a little state the next frame reads (the camera,
  whether a fighter is on screen), so every logic frame is drawn once on every machine. A
  re-run frame is drawn without being shown. A displayed frame that runs no logic frame
  (held, below) still draws, and what that drawing writes is put back after it.

`TGG_JITTER=<seed>` checks this: now and then, picked from the seed, it moves the game's clock on
at a frame's start as a slow frame would (so the controller poll comes due more than once before
the next draw) and sleeps in the GPU thread's draw-done callback, so two runs' timing differ. A match must come out the same, the RNG
included, with any seed (the golden set's clones run uses it, [the harness](../../tools/replay-harness/README.md)).

## Frames

`tgg_frame()` is the match's frame: how many logic frames the match ran before this one, so 0
is the first. It counts every logic frame, the game's pause included, and it is the same on
every machine playing the match, so it's what two machines talk about.

- In simulation code (`pad_read`, `tick`, hooks), it's the frame being run, re-runs included.
- In the `advance` event and other presentation code, it's the next frame to run.
- It's -1 outside a match, and when rollback is off.

## The advance event

```c
static void on_advance(tgg_advance* adv)
{
    ...
}
TGG_ON(advance, on_advance);
```

`advance` comes before each logic frame, in every scene, outside the simulation: it never runs
during a re-run, and nothing it does is rolled back. It's where a netplay mod reads the
network, rolls back and confirms frames. `adv->frame` is `tgg_frame()`.

Set `adv->hold` to keep the frame from running. The game draws the scene again, and `advance`
comes again for the same frame on the next displayed frame. Hold when the other machine is too
far behind to guess for (more frames than you can roll back), and now and then when you are
ahead of it, so both run at the same pace. Before a match, holding keeps the game where it is,
which is how a mod waits for the other side's hello.

When the game is running behind, several logic frames run in one displayed frame, each with
its own `advance`.

## Rolling back

```c
int r = tgg_rollback(frame);
```

Before the next frame runs, the port restores the state saved before `frame` ran, then runs
`frame` and every frame after it again, up to the one about to run, all within the current
displayed frame. Each re-run calls `pad_read`, where the mod hands the frame the input it now
knows; `tgg_resim()` is nonzero, and present events don't run. A rollback asked for runs
even when the frame is then held.

Call it from `advance`. If you call it more than once before a frame, the oldest frame wins.
It returns 0, or a reason nothing happened:

| Value | Why |
|---|---|
| `TGG_ROLLBACK_OFF` | rollback isn't on, or no match is running |
| `TGG_ROLLBACK_NOT_NOW` | called outside `advance` |
| `TGG_ROLLBACK_NOT_RUN` | the frame hasn't run yet |
| `TGG_ROLLBACK_TOO_OLD` | older than the frames kept, already confirmed, or before a frame that waited for the display |

A frame that waits for the display (a load that runs the screen while it waits, which the
game does at a match's start) can't be run again, so a rollback can't go back past it. In the
matches tested no frame did.

During a re-run a mod gives each frame its input from what it knows by frame number, not from
anything it counts as frames run: the same frame can run several times.

The controller reports a frame read the first time are kept, and a re-run reads the same
ones, so a port no mod plays gets the same input every time.

## Confirming frames

```c
tgg_rollback_confirm(frame);
```

Tells the port the input of every frame up to `frame` is final: those frames will never be
rolled back. Confirm a frame once you have every player's input for it. The port then:

- counts the frame for good in its own reports (the [replay check](../ship/debugging.md) compares a
  frame with the console only once it's confirmed);
- holds the end of a match until its last frame is confirmed. A corrected input could still
  change how the match ends, and once the scene leaves, nothing can be rolled back. While it
  waits, `advance` keeps coming for the frame after, so you can keep reading the network;
  leave the frame held while you wait.

## Final frames

```c
int final = tgg_frame_final();
```

Any mod can ask which frames are final, not only the one that confirms them: a mod that
reports on frames for good (writes a replay, keeps stats) waits for it. Every frame up to
`final` will never run again, because it was confirmed or is older than the frames kept.
Call it from `advance`, before the next frame runs. With rollback off, and outside a match,
it's `INT_MAX`: every frame is final once it has run.

Keep what a frame did by its `tgg_frame()` number while it runs, since a re-run writes it
again, and act on it once it's final.

## Checksums

```c
uint64_t sum;
if (tgg_frame_checksum(frame, &sum) == 0) {
    ...
}
```

The checksum of the simulation after `frame` ran, from its latest run: the frame counter, the
RNG seed, each fighter's position, velocity, percent, action and animation frame, each item's
kind, state, position and velocity, and every `TGG_STATE` variable. The port keeps the last 256
frames. Two machines that played the same frame with the same inputs have the same checksum;
the first frame that differs is a desync.

Compare a frame once it's confirmed and has run on its final input. A rollback asked for in
this `advance` hasn't run yet, so a frame you confirm now may still change: compare frames you
confirmed at an earlier `advance`.

Once two checksums differ, the parts say where:

```c
tgg_frame_parts parts;
if (tgg_frame_checksum_parts(frame, &parts) == 0) {
    ...
}
```

`parts.part` holds the frame counter's, the RNG seed's, the fighters', the items' and the mods'
state hashes, in that order, and `parts.mod_id` and `parts.mod_sum` the mods' state one mod at a
time (`parts.mods` of them). A desync whose only differing part is one mod's state is that
mod's: it computed something differently on the two machines.

## What peers compare

Two games only play the same match if they run the same code and the same mods. Before a match:

- `tgg_game_build()` is the game's build: its version and layout id.
- `tgg_mod_set_id()` is the mod-set id, 16 hex digits over every mod that counts for netplay
  (each one's id, version and library hash) and every file
  that can affect play. `tgg_mod_set_names()` lists those mods, for telling a player what's
  different.
- `tgg_mod_set_versions()` is the same id without the libraries' own hashes: each counted mod's
  id, version, source and settings, and the counted files. A mod built for Linux and the same mod
  built for macOS are different libraries, so players on different platforms (`TGG_TARGET`)
  compare this one, and the game's version, instead of the build and the mod-set id. A mod's
  source is the commit of the reviewed source textures.gg built it from (the manifest's
  `source`), so every system's build of one release matches and anything else doesn't; a mod
  built anywhere else has none, and then only its version vouches for it. The checksums show it
  if two builds still play differently.
- Display mods don't count: a mod textures.gg's review marked as only changing what a player
  sees (the manifest's `class`, `display`) stays out of both ids while its library replaces no
  game function and doesn't use `pad_read`, where input could be rewritten before it's sent.
  `tgg_mod_set_display()` lists them. `tgg_mod_set_all()` covers every mod that loaded,
  display mods too, for games where the host wants every mod to match. A display mod's
  `TGG_STATE` is saved and restored but not in the checksum, since only one game may have it.
- Offline mods (the manifest's `class`, `offline`, see [the manifest](../reference/manifest.md#offline-mods))
  are in neither id, not even `tgg_mod_set_all()`: the game switches them off for the whole
  session.
- The match's setup (a `tgg_match`, from [`match_setup`](../reference/events.md#match_setup)) and the
  seed it starts from, which one side picks and the other takes.

Settings a mod reads from the environment aren't in the mod-set id; peers have to agree on
those too.

## Testing

`TGG_ROLLBACK_TEST=<n>` rolls back `n` frames before every frame of a match and runs them again
on the same input, and compares each re-run's checksum with the frame's first run. With the
replay check, the match must still end as the console's did:

```sh
TGG_REPLAY=game.slp TGG_ROLLBACK_TEST=7 TGG_UNPACED=1 TGG_HEADLESS=1 "$(tgg port path)/tgg-melee" ~/melee.iso
```

```text
replay: MATCH
rollback: 11819 rollbacks, 82733 frames re-run, deepest 7; 196 pages written per frame and 24 KB copied, save 0.155 ms, restore 0.683 ms on average; 0 frames waited for the display
rollback test: 72569 frames re-run, 0 mismatched, 72569 compared
```

`compared` counts the re-runs checked against a first run. With `guess`, a frame's first run
played guessed input, so the first re-run with the real input becomes the frame's reference and
later re-runs are compared with it; a test that compared nothing proved nothing.

Two more letters test what netplay does: `TGG_ROLLBACK_TEST=4,guess` plays each port's input of
the frame before on a frame's first run, as netplay guesses a remote player's, so the re-runs
have to correct it; `TGG_ROLLBACK_TEST=4,hold` holds every seventh frame for a displayed frame.
`TGG_ROLLBACK_TEST=2,sparse` rolls back only every fifth frame, so frames run once and frames run
again mix, as they do on two machines. Together they are the closest one process gets to a
match over a network.

`TGG_ROLLBACK_KEEP=<n>` turns rollback on without a mod, to see what it costs.
`TGG_ROLLBACK_COPY=1` saves the whole state every frame instead of the pages written, as the
Windows build does: it can't watch pages yet.
`TGG_ROLLBACK_SUMS=<file>` writes each confirmed frame's checksum, part by part and with each
`TGG_STATE` variable's own, one line per frame: run two machines with it and the first line
that differs says what desynced first. Each match's frames count from 0. With rollback off it writes every frame of every
match, for comparing two offline runs (an input script with and without `TGG_JITTER`).
