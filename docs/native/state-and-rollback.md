---
title: State and rollback
description: Declare rolled-back C state with TGG_STATE and verify determinism with synctest.
---

# State and rollback

Rollback netplay saves the game's state, and when a remote input turns out different from
the guess, it restores the state and runs those frames again. That only works if running
the same frames from the same state gives exactly the same result, on every machine. Mods
are part of the game while they run, so they follow the same rules.

Most mods only need two things: declare the variables they keep with `TGG_STATE`, and use
the game's RNG and math in simulation code. The rest of this page is the detail. A mod that
drives rollback itself, like a netplay mod, also reads [rollback](rollback.md).

## Simulation and presentation

The **simulation** is everything the game's logic frame runs: scene logic, every fighter,
item and stage object, your hooks on any of that, and sim events (all of them but
`frame`). It's saved, restored and re-run.

**Presentation** is everything else: drawing, sound, the `frame` event. It runs once per
displayed frame and never during a re-run.

The rule between them: presentation can read the simulation, but the simulation never reads
anything presentation wrote.

## What rolls back

The port saves the game's own memory: its globals, its heaps, every fighter, item and
object, and the game files it has loaded. A mod that writes to any of that (a fighter's
fields, a value in the game's tables, data reached through `TGG_GAME_SYMBOL`) rolls back
with it and needs nothing more.

A mod's own variables are outside that memory. If simulation code reads one that an earlier
frame wrote, declare it:

```c
static struct {
    int combo[TGG_MATCH_PLAYERS]; /* one for each of a match's players */
    float meter[TGG_MATCH_PLAYERS];
} state;
TGG_STATE(state);
```

The port saves and restores its bytes along with the game's memory. Declare every such
variable, one `TGG_STATE` each.

Keep plain values in it: counts, frames, floats, indexes. Its bytes are part of the
checksum that tells whether a re-run matched, and an address isn't the same on another
machine. Store a player index rather than a `Fighter*`.

Constants, lookup tables you fill once in `TGG_INIT` and never change, and variables only
presentation code uses don't need declaring.

## Rules for simulation code

Do:

- Keep state in game memory or `TGG_STATE` variables.
- Use the game's RNG for anything random: `HSD_Randi(n)` and `HSD_Randf()`, from
  `sysdolphin/baselib/random.h`. It's part of the game's state, so it rolls back. Calling it
  changes the game's own sequence of rolls. Setting its seed, `*HSD_RandSeedPtr`, from
  simulation code is fine too and rolls back the same way: a replay or netplay sets the
  match's starting seed in [`match_setup`](../reference/events.md#match_setup).
- Use the game's math. The SDK's `math.h` maps `sinf`, `cosf`, `tanf`, `atanf`, `atan2f`,
  `acosf`, `asinf`, `powf`, `expf`, `logf` and `frexp` to the game's own versions, so your
  mod gets the same results as the game on every machine. `sqrtf`, `fabsf`, `fmaf`,
  `floorf` and the like come from the C library, and IEEE arithmetic makes them exact
  everywhere.
- Build with the SDK's flags (`tgg_add_mod` does). They keep GCC from fusing or reordering
  float math in ways another machine wouldn't.

Don't:

- Read the clock, files, the network, environment variables, or anything else from outside
  the game.
- Use `rand()`, threads, or memory from `malloc` for anything that lasts across frames.
  Allocations aren't saved.
- Use double-precision math functions (`sin`, `pow`, `exp`, ...). They come from the C
  library, which isn't guaranteed to give the same bits on another machine.
- Sort or hash by pointer value.
- Read anything presentation code wrote.

Presentation code (the `frame` event, logging, anything that only reports) can do whatever
it likes.

## Pointers, input and settings

### Pointers into the game's memory

The note above says to keep addresses out of `TGG_STATE`, and for a pointer you made up
(into your own variables, say) that's the rule. A pointer to something the game allocated,
like a `HSD_GObj*` or a text object, is a case worth knowing the details of today:

- It's fine for rollback. The game's heaps are saved and restored with the state, so the
  object is still there after a restore, at the same address, and a re-run allocates in the
  same places. Offline and under synctest this works.
- It's fine for netplay. Where the game's memory sits differs between two machines, so the
  checksum hashes a pointer into it (its heaps, its data and bss) by where it points in that
  memory, which is the same on both.
- A pointer to an object that's been freed dangles, as it would anywhere.
- A pointer into a loaded archive (a model, an animation the game read from the disc) isn't
  in the game's memory, so it still hashes as an address and netplay reports a desync. Keep
  something that finds it again instead.

Plain values in `TGG_STATE` always work.

### Controller input

The pad array `HSD_PadGameStatus[port]` (`sysdolphin/baselib/controller.h`) is safe to read
in simulation code. The game renews it from the controller once per logic frame, before it
runs that frame's objects and your hooks, and the frame is then run (and re-run) from the
state it was in. The array is part of the game's own memory, so a re-run sees exactly the
same buttons and sticks, `trigger`, `release` and `last_button` included, as the first run
of that frame. That is the input the frame is simulated with.

What to read, in order of preference:

- The events and the game's own fields: `fighter_input` hands you the sticks and buttons
  the fighter will use, and `Fighter` has its input fields. They're the same data after the game has
  looked at it (UCF, a CPU's controller).
- `HSD_PadGameStatus[port]` for a menu or a mode of your own, like "press A to roll".
- Not `HSD_PadMasterStatus`, `HSD_PadCopyStatus` or the raw queue. They're the controller side
  of the pipeline, which the game renews outside the frame; `HSD_PadGameStatus` is the copy
  made for the frame.
- In the `frame` event (presentation), anything goes, but nothing you read there may flow
  back into simulation code.
- The viewer's own controllers and keyboard, for a menu or a replay's controls, are
  [`tgg/input.h`](../guides/input.md): presentation code only, for the same reason.
- The network, with [`tgg/net.h`](networking.md): presentation code only. A netplay mod
  reads it in `advance` and hands the simulation what arrived in `pad_read`.

To replace input rather than read it (a recording, a script), use the
[`pad_read`](../reference/events.md#pad_read) event: it's where the game reads its controllers, and what
a subscriber sets there is what the frame and every re-run of it see.

### Settings

A switch a player picks (a turn count, a seed, a mode) is a [setting](../guides/settings.md): a
variable the port fills before `TGG_INIT` and changes only between matches.

```c
static int turns;
TGG_SETTING_INT(turns, "turns", "Turns", 10, 1, 50);
```

Simulation code reads `turns` as it is. It's the same for the whole match, re-runs included,
and for netplay it's part of the mod-set id, so two players with different values don't
play each other. Don't call `getenv` from simulation code (that's the rule above).

## Re-runs

During a re-run, sim events and hooks run again, and that's how they stay correct. Present
events don't run.

- `tgg_resim()` is nonzero during a re-run. Use it to skip effects outside the game that
  already happened, like writing a file.
- A frame can run several times, so give it what you know by its number (`tgg_frame()`, in
  [`tgg/rollback.h`](../../mods/include/tgg/rollback.h)), not by how many frames you have seen
  run.
- `tgg_log` drops lines during a re-run on its own, so logging from a hook or sim event
  prints each line once.

## Checking a mod with synctest

`TGG_SYNCTEST=1` re-runs each logic frame of a match: it saves the state, runs the frame,
restores it, runs the frame again, and compares a checksum of the two results. The checksum
covers the frame counter, the RNG, every fighter's position, velocity, percent, state and
animation frame, every item, and every `TGG_STATE` variable.

Run a match with your mod and synctest on. `TGG_EXIT_FRAME` ends the run at a frame and
prints the report:

```sh
TGG_SYNCTEST=1 TGG_EXIT_FRAME=4000 tgg mod dev
```

```text
synctest: on; game data 346848 bytes, bss 770928 bytes, MEM1 25165824 bytes
...
synctest: 2661 frames re-run, 0 mismatched, 208 skipped (0 waited for the display, 208 moved disc, ARAM, card or alarm state)
exit at frame 4000
```

A mismatch names what differed:

```text
synctest: frame 1834: fighters differ after the re-run
```

`mod state` means one of your `TGG_STATE` variables came out different the second time.
`fighters`, `items` or `rng` with your mod loaded, and not without it, usually means
simulation code read something that wasn't restored: a variable you didn't declare, the
clock, or `rand()`.

A frame that moves things outside the game's own state (a disc read, an ARAM copy, a card
call, an alarm) runs once and isn't compared, and the summary counts those as skipped. That
includes a frame where the re-run needs an ARAM copy the first run didn't, which happens when
a mod changes what the game does and a fighter then loads an animation: the copy is done at
once and the frame is skipped, so synctest never waits on it.

To tell whether a problem is your mod or the game, run the same check on a vanilla match with
`TGG_BOOT_MATCH` ([debugging](../ship/debugging.md#starting-a-match-without-the-menus)), without your
mod:

```sh
TGG_MODS_DIR=/nonexistent TGG_BOOT_MATCH=fox:cpu,marth:cpu,31 TGG_SYNCTEST=1 TGG_EXIT_FRAME=3000 \
  "$(tgg port path)/tgg-melee" ~/melee.iso
```

### Which mod changes the game

Every frame also gets one more re-run with one mod left out: its hooks and event handlers
aren't called, and a replacement it made falls back to the game's own function. The mod left
out changes with each frame, going through the mods with code in load order, and the result
is compared with the first run, leaving out the mod's own `TGG_STATE` variables. If the game
came out different, that mod changes the game, and synctest says so once:

```text
synctest: tgg.landing-lag-x2 changes the game at frame 1834: fighters
```

The summary lists every mod with the number of frames checked:

```text
synctest: tgg.landing-lag-x2 changes the game (first at frame 1834: fighters), 211 frames checked
synctest: tgg.damage-log doesn't change the game, 210 frames checked
```

This is for you, as the author. A mod that should only display things and gets named has a
hook or handler that writes game memory. It doesn't block anything, and every mod with code
counts toward the mod-set id either way. A mod that changes the game only now and then
(a hit, a landing) is only caught on a frame where it was both left out and doing its thing,
so play long enough for that. A mod whose own variables feed another mod's gets named when
the other one's `mod state` differs. The mod's own `TGG_INIT`, exports and variables stay as
they are; only the hooks and handlers are left out.

Frames that load files, or otherwise touch the disc, memory card or timers, aren't re-run.
That's the "skipped" count, mostly fighter and item loads.

Mismatches print as they happen, and the summary prints when `TGG_EXIT_FRAME` ends the run
(it counts displayed frames from startup). Play the match by hand, or script it
([running without a controller](../ship/debugging.md#running-without-a-controller)).
