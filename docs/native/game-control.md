---
title: Game control
description: Boot straight into a match or mode, control frame stepping, fast-forward, and snapshots.
---

> [!NOTE]
> Building a training tool or save-state mod in Luau? See [Training tools](../guides/training.md). This page covers the C APIs in [`tgg/control.h`](../../mods/include/tgg/control.h), including console-byte `tgg_match` payloads, save holds, and fresh stage starts.

A mod can drive the game as well as change it: start it straight into a match or a game
mode, and pause, step or speed up the simulation. The functions are in
[`tgg/control.h`](../../mods/include/tgg/control.h).

```c
#include "tgg/control.h"
```

## Starting a match

`tgg_boot_match(match)` starts the game straight into a VS match set up as `match` says: no
opening, no title screen, no character or stage select. A home with no save makes one without
a button press. Call it from your `TGG_INIT`:

```c
#include "tgg/control.h"
#include "tgg/match.h"
#include "tgg/mod.h"

static void init(void)
{
    tgg_match match;
    tgg_match_defaults(&match);
    tgg_match_set_player(&match, 0, TGG_PLAYER_HUMAN);
    tgg_match_set_character(&match, 0, "melee/fox");
    tgg_match_set_player(&match, 1, TGG_PLAYER_CPU);
    tgg_match_set_character(&match, 1, "melee/marth");
    tgg_match_set_stage(&match, "melee/battlefield");
    tgg_boot_match(&match);
}
TGG_INIT(init);
```

A `tgg_match` ([`tgg/match.h`](../../mods/include/tgg/match.h)) is the same setup the
[`match_start`](../reference/events.md#match_start) event hands you: the rules, then six players, of which
a VS match uses the first four. The game copies it, so it can be a local variable. It uses it
as given, in place of everything the menus would set: the character and stage selects, and the
rules saved in the options. `tgg_match_defaults` fills in what the game starts from before any
menu, and a player whose kind is `TGG_PLAYER_NONE` isn't in the match.

Characters and stages are set and read by content id (`"melee/fox"`). The numbers behind them
(`tgg_match_character_number`, `tgg_match_stage_number`) depend on which mods are loaded, so
they're good within one run only: anything that leaves the game (a netplay message, a replay,
a saved preset) carries the content ids and sets them again on the other side.

A game-tier mod ([tiers](tiers.md)) that wants every rule the game has converts with
`tgg_match_to_game` and `tgg_match_from_game` ([`tgg/game/bridge.h`](../../mods/include/tgg/game/bridge.h))
to and from the game's own `StartMeleeData` (`melee/mn/types.h`), and fills that with
`gm_SetupRulesDefaults` and `gm_SetupAllPlayerDefaults`.

After the match, the game goes on as after any VS match: the results, then the menus.

### A match from console bytes

A `tgg_match` holds the setup as the console holds it in memory, `TGG_CONSOLE_MATCH_SIZE`
(0x138) bytes in `match.console`: the same bytes as the Game Info block of a Slippi replay's
Game Start event. So a replay's match is a copy:

```c
tgg_match match;
memset(&match, 0, sizeof match);
memcpy(match.console, game_info, TGG_CONSOLE_MATCH_SIZE);
tgg_boot_match(&match);
```

The rules' callbacks and pointers (console offsets 0x38 to 0x5F) are console addresses, so the
game leaves them as its defaults set them. What a match needs beyond the bytes goes in
`match.flags`: `TGG_MATCH_NO_PAUSE` makes a match nobody can pause, as Slippi online's are.

For anyone reading the bytes by hand: they're big-endian, and the console packs bitfields
from the most significant bit down. Byte 0 of the rules holds the match kind in its top three
bits, then three unused bits, then the timer's on and counts-up bits; in each of bytes 1 to 5,
and in bytes 0xC and 0xD of each player, the struct's first field is the top bit (0x80).
Players start at 0x60, 0x24 bytes each.

- It works only from `TGG_INIT`. Once the game has started, the call does nothing and the log
  says so.
- To start a match later, from a menu of the mod's own, a [screen](../guides/screens.md#choosing-and-playing-a-match)
  calls `tgg_screen_play_match` with the same struct, and gets the player back after.
- If two mods call it, the one that loads last wins. `TGG_BOOT_MATCH` in the environment
  ([testing](../ship/testing.md#starting-a-match-without-the-menus)) wins over every mod. It goes
  through the same call, and the log says whose match it boots:

  ```text
  boot match: stage 31, players P1 2 P2 9 (cpu) (a mod)
  ```

## Starting in a game mode

`tgg_boot_mode(mode)` starts the game in a game mode instead of the opening movie and the
title screen. `mode` is a `TGG_MODE_*` (`tgg/mode.h`, or `tgg.mode.*` in Luau):

| Mode | Starts at |
|---|---|
| `TGG_MODE_MENU` | the main menu |
| `TGG_MODE_VS` | VS mode's character select |
| `TGG_MODE_TRAINING` | Training mode's character select |
| `TGG_MODE_TITLE` | the title screen, skipping only the opening |

```c
#include "tgg/control.h"
#include "tgg/mod.h"
#include "tgg/mode.h"             /* TGG_MODE_* */

static void init(void)
{
    tgg_boot_mode(TGG_MODE_VS);
}
TGG_INIT(init);
```

The game goes there the way it would after Start on the title: it runs the same unlock
checks, and if a challenger is waiting, the challenger comes first and the game goes on to
the mode after. From there everything is the game's own. B on the VS character select goes
back to the main menu, as it always does.

The memory card scene still runs. A save is loaded as usual, and a home with no save makes
one without a button press, as if the player answered yes. The game doesn't count a start
in a game mode as a reset: it counts the power-on as it does after the opening.

- It works only from `TGG_INIT`. Once the game has started, the call does nothing and the log
  says so.
- It applies to every boot, so a reset goes back to the same mode.
- If two mods call it, the one that loads last wins. A [boot match](#starting-a-match) wins
  over it.
- It's for modes the menus lead to. Modes the game reaches only from inside another, such as
  a challenger or the results, aren't a place to start.

## Frame control

Frame control decides when the game runs its logic frames. It never changes what a frame does,
so a match comes out exactly the same paused, stepped, slowed down or sped up.

| Function | Does |
|---|---|
| `tgg_pause(int paused)` | nonzero pauses the simulation, 0 lets it go on |
| `tgg_paused()` | nonzero while paused |
| `tgg_step(int frames)` | while paused, runs that many more logic frames, one per displayed frame, then holds again. Steps add up. Not paused, it does nothing |
| `tgg_set_speed(float speed)` | runs the game at `speed` times real time, from 1/16 to 4 |
| `tgg_speed()` | the speed |

While paused, nothing in the game moves, but the game keeps drawing the scene and the
[`frame`](../reference/events.md#frame) event keeps running once per displayed frame, so the mod that paused
can still read the keyboard or a timer and let it go on. It isn't the game's own pause: there's
no pause screen, and the match doesn't know.

The game runs one logic frame for every 1/60 s of its own clock. At a speed above 1, that clock
runs faster and the game runs several logic frames before it draws one, as it does to catch up
after a slow frame. Below 1, it draws each logic frame for more than one refresh. Sound effects
play at their own speed, and music doesn't change.

Call these from presentation code: the `frame` event, or anything else that only reports.
Simulation code (hooks and sim events) runs again when frames are re-run, so a pause asked for
there would be asked for again on every re-run.

```c
static void on_frame(void)
{
    if (/* the space bar went down */) {
        tgg_pause(!tgg_paused());
    }
}
TGG_ON(frame, on_frame);
```

Frame control is for one player's game: a replay, a practice tool, a slow-motion view. Nothing
sends it to another player.

## Playing back input

To feed a match recorded input, a mod replaces the controllers' state each logic frame in the
[`pad_read`](../reference/events.md#pad_read) event. Together with `tgg_boot_match` and frame control, that's
a replay player: boot the recorded match, set its starting seed in
[`match_setup`](../reference/events.md#match_setup), play each frame's inputs, count the frames that moved
the match on in [`tick_end`](../reference/events.md#tick_end), and let the viewer pause, step and
fast-forward.

## Saves

`tgg_save_hold(1)` holds the game's saves to the memory card, and `tgg_save_hold(0)` lets them
go. Holding first finishes a save being written. While any mod holds, a save the game makes
waits, and the last hold let go makes it. Holds add up, so let go of each one.

It's for a mod that changes the save in memory for a while and puts it back before anything is
written. Netplay uses it to play every session with everything unlocked: it holds the saves,
unlocks everything, and when the session ends puts back the unlocks it changed, keeping
whatever else the game recorded, which the save that waited then writes.

## Matches that start the same

The game carries a little stage state from one match to the next: Princess Peach's Castle's
wind and Kongo Jungle's log bridge. On the console a match on either stage starts differently
depending on what was played before it in the same sitting. The port keeps that, except where
two machines or two runs have to agree: in a session, with rollback on, and while a mod asks,
a match starts that state as a freshly booted game has it, as Slippi does.

`tgg_match_start_fresh(1)` asks, and `tgg_match_start_fresh(0)` lets go. Asks add up, so let
go of each one. The replay recorder asks while it's loaded and the replay player while a replay
is loaded, so a recording plays back as it was played.

## Snapshots

`tgg/snapshot.h` saves the whole simulation and loads it again: save states, taking over from
a replay, rewinding one.

```c
static tgg_snapshot* saved;

static void on_frame(void)
{
    if (pressed_save) {
        tgg_snapshot_free(saved);
        saved = tgg_snapshot_save();
    } else if (pressed_load && saved != NULL) {
        tgg_snapshot_load(saved);
    }
}
```

Both are asked for from presentation code (`frame`, `advance`, a screen) and happen at the next
boundary between logic frames: before the next logic frame runs, or on the next displayed frame
while the game is paused, so a load shows at once. The port first finishes the disc, ARAM and
memory card work in flight. If both come in one frame, the save happens first.

A snapshot holds what rollback restores: the game's memory, ARAM, the archives it loaded, the
sound code's state and every mod's `TGG_STATE`. The controllers' queue, alarms, the display,
and pause and speed stay as they are. Snapshots share what they have in common, in 4 KB pages,
so a snapshot a second for a minute costs what changed in that minute: the first is about
50 MB, each after it about what the match wrote since. `tgg_snapshot_bytes()` says what they
take together. Free each with `tgg_snapshot_free`, in any order.

A snapshot loads only into the match it was saved in (`TGG_SNAPSHOT_OTHER_MATCH` otherwise),
and saving outside a match returns `NULL`. While a netplay session is on, both refuse
(`TGG_SNAPSHOT_ONLINE`): a mod built on them is an [offline mod](../reference/manifest.md#offline-mods).
After a load, the [`snapshot_loaded`](../reference/events.md#snapshot_loaded) event comes, and rollback can't go
back past it.

## Fast forward

`tgg_fast_forward(frames)` runs the next `frames` logic frames as fast as the machine can,
offline: a replay player skipping to minute 6. Each frame is drawn without being shown, as a
rollback re-run is (the game's drawing writes state the next frame reads, so a skipped frame
plays exactly as a watched one), and they're spread over as many displayed frames as it takes,
about 12 ms of each. Everything else comes as usual: `advance` before each frame, `frame` once
per displayed frame, and [snapshots](#snapshots) asked for on the way are taken, so a player
can keep its rewind points while it skips. `tgg_fast_forwarding()` says how many are left;
`tgg_fast_forward(0)` stops. It does nothing during a netplay session or outside a match, and
works while paused, so a paused replay can jump and stay paused.
