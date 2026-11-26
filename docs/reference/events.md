---
title: Events
description: Every event the game emits, when it runs, and what subscribers can change.
---

# Events

An event is a point in the game where it calls into mods. You subscribe with `TGG_ON`, and
the compiler checks your function against the event's signature:

```c
#include "tgg/events.h"

static void on_damage(tgg_fighter fighter, tgg_damage* dmg)
{
    dmg->amount *= 1.5f;
}
TGG_ON(fighter_damage, on_damage);
```

[`tgg/events.h`](../../mods/include/tgg/events.h) is the source of truth: every event, its
parameters, and the `tgg_*` structs.

## The rules

- **Notify or adjust.** A `const` pointer is for reading. A pointer to a `tgg_*` struct is
  yours to change, and the game uses what's in it after every subscriber has run.
- **Load order.** Subscribers run in mod load order: mods by
  id, with every mod after the mods it depends on. Each subscriber sees the previous one's
  changes.
- **Fixed at load.** Subscriptions come from records, so they can't be added or removed
  while the game runs.
- **Sim or present.** Sim events run inside the game's logic frame and again whenever
  frames are re-run after a rollback. Present events run outside the simulation and never
  during a re-run: most once per displayed frame, `advance` once per logic frame. See
  [state and rollback](../native/state-and-rollback.md).
- **Free when unused.** An event nobody subscribes to costs the game a check of a count.

## Every event

| Event | Phase | Parameters | Adjusts |
|---|---|---|---|
| [`tick`](#tick) | sim | none | |
| [`tick_end`](#tick_end) | sim | none | |
| [`frame`](#frame) | present | none | |
| [`advance`](#advance) | present | `tgg_advance* adv` | hold the frame |
| [`quit`](#quit) | present | none | |
| [`hud_draw`](#hud_draw) | present | none | |
| [`character_select_panel_draw`](#character_select_panel_draw) | present | `int port, float x, float y, float w, float h` | |
| [`snapshot_loaded`](#snapshot_loaded) | present | none | |
| [`match_setup`](#match_setup) | sim | `const tgg_match* match` | |
| [`match_start`](#match_start) | sim | `const tgg_match* match` | |
| [`match_end`](#match_end) | sim | none | |
| [`pad_read`](#pad_read) | sim | `tgg_pads* pads` (game tier) | every port's input |
| [`fighter_spawn`](#fighter_spawn) | sim | `tgg_fighter fighter` | |
| [`fighter_input`](#fighter_input) | sim | `tgg_fighter fighter, tgg_input* input` | sticks, buttons, trigger |
| [`fighter_update`](#fighter_update) | sim | `tgg_fighter fighter` | |
| [`fighter_turn`](#fighter_turn) | sim | `tgg_fighter fighter, tgg_turn* turn` | smash turn |
| [`fighter_check`](#fighter_check) | sim | `tgg_fighter fighter, tgg_check* check` | pass or fail |
| [`stage_check`](#stage_check) | sim | `tgg_check* check` | pass or fail |
| [`fighter_damage`](#fighter_damage) | sim | `tgg_fighter fighter, tgg_damage* dmg` | damage, knockback |
| [`fighter_damaged`](#fighter_damaged) | sim | `tgg_fighter fighter, const tgg_damage* dmg` | |
| [`fighter_land`](#fighter_land) | sim | `tgg_fighter fighter, const tgg_landing* land` | |
| [`fighter_ko`](#fighter_ko) | sim | `tgg_fighter fighter, tgg_player by` | |
| [`player_spawn`](#player_spawn) | sim | `tgg_spawn* spawn` | where a player starts |
| [`results_enter`](#results_enter) | sim | `tgg_results* results` | skip the results screen |
| [`save_loaded`](#save_loaded) | present | none | |
| [`rules_reset`](#rules_reset) | present | none | |
| [`costume_file`](#costume_file) | present | `tgg_costume_file* costume` | the file a costume loads from |
| [`stage_offered`](#stage_offered) | present | `tgg_stage_offered* stage` | a stage on the stage select |

The stable events are part of the [curated table](curated.md#tggeventsh), which says for
each what a script may use it from and which changes can reach a match.

A `tgg_fighter` ([`tgg/fighter.h`](../../mods/include/tgg/fighter.h)) is a handle: the fighter's port
and whether it's the follower (Nana), with `tgg_fighter_port` and `tgg_fighter_follower`. A
game-tier mod gets the fighter's game object with `tgg_fighter_gobj(fighter)`
([`tgg/game/bridge.h`](../../mods/include/tgg/game/bridge.h)), and `GET_FIGHTER` on that its
`Fighter` struct. A `tgg_match` is the match's setup; see
[Starting a match](../native/game-control.md#starting-a-match).

### tick

Each logic frame, before the game's objects run, in every scene: menus too, not only
matches. Use it for per-frame simulation work. Check `tgg_in_match()` if you only care
about matches.

### tick_end

Each logic frame, after the game's objects ran, in every scene: the pair of `tick`, for work
that needs the frame's result, like counting the frames that moved the match on. Every logic
frame runs, in order:

1. [`pad_read`](#pad_read): the frame's input.
2. `tick`.
3. The game's objects: the scene, every fighter, item and stage object, with their hooks and
   events.
4. `tick_end`.

- **The game's pause.** While a match is on its pause screen, logic frames still run, with
  the fighters and the stage held: `tick` and `tick_end` run, and `gm_GetDbPauseFlag(1)`
  (`melee/gm/gmscene.h`) is nonzero in `tick_end` for a frame that ran paused.
- **Frame control.** While [`tgg_pause`](../native/game-control.md#frame-control) holds the simulation,
  no logic frame runs, so none of the four does, and neither does `advance`. A step runs
  whole frames.
- **Re-runs.** Synctest runs each frame from `tick` to `tick_end` twice, from the input
  `pad_read` left; a rollback re-runs whole frames, `pad_read` included. Keep what
  `tick_end` counts in `TGG_STATE`, as for any sim event.

### frame

Once per displayed frame, before the next one starts. It never runs during a re-run, so it's
the place for anything that only reads or reports, like logging or timing, and anything
that must happen once.

### advance

Before each logic frame runs, in every scene, outside the simulation: once per frame, and
never during a re-run, so nothing a subscriber does here is rolled back. It's where netplay
reads the network, [rolls back](../native/rollback.md#rolling-back) and confirms frames.

```c
typedef struct tgg_advance {
    int frame;  /* the frame about to run: tgg_frame(), -1 outside a match */
    int hold;   /* set it to keep the frame from running now */
} tgg_advance;
```

Set `hold` and the frame doesn't run: the game draws the scene again, and `advance` comes again
for the same frame on the next displayed frame. When the game runs behind, several logic
frames run in one displayed frame, each with its own `advance`. The details are on the
[rollback](../native/rollback.md#the-advance-event) page.

### quit

The game is about to exit: the window closed, or the replay check or `TGG_EXIT_FRAME` ended the
run. The last chance to save something or say goodbye to a peer; keep it short. It doesn't
come after a crash. Sockets a mod opened ([networking](../native/networking.md)) are still open here, and
the port closes them after.

### hud_draw

Each displayed frame, after the scene is drawn and before it's shown, in every scene. It's where
a mod draws over the game with [`tgg/draw.h`](../guides/hud.md): rectangles, text in the game's
font, and the game's pictures, in the 640 by 480 screen. Subscribers draw in load order, so a
later mod draws over an earlier one, and a shown [screen](../guides/screens.md) draws before them all.
Nothing drawn is part of the game's state.

### character_select_panel_draw

Each displayed frame on a character select, after `hud_draw`, once for each open player panel
(`port` 0 to 3). `x`, `y`, `w` and `h` are the strip at the bottom of the panel where a name tag
shows, in the 640 by 480 screen, for a mod to draw a little there with
[`tgg/draw.h`](../guides/hud.md): direct connect puts each player's name and ping on theirs. Nothing
drawn is part of the game's state.

### snapshot_loaded

A [snapshot](../native/game-control.md#snapshots) was loaded, at the boundary before the next logic
frame, which runs from it. For presentation code that counts or records things and has to
know the simulation jumped: a trainer's success rate, the replay player's view, the replay
recorder, which stops recording that match (its replay couldn't play back past the jump).

### match_setup

A match's setup starts, before the stage and the players draw from the game's RNG. It comes
for the same matches as `match_start`, before it (both are in the match setup,
`fn_8016E730` in `melee/gm/gmvs.c`). It's the place to set the seed the match starts from, as
a replay or netplay must:

```c
#include <sysdolphin/baselib/random.h>

static void on_setup(const tgg_match* match)
{
    *HSD_RandSeedPtr = recorded_seed;
}
TGG_ON(match_setup, on_setup);
```

`match` is the setup the match is made from, to read. It belongs to whoever started the match
(the menus keep it for the next match, sudden death reuses it), so a mod doesn't change it
here; a mod picks a match with [`tgg_boot_match`](../native/game-control.md#starting-a-match).
`tgg_in_match()` is still 0.

### match_start

A match of any mode is set up, before its first frame. `match` is the match's setup (a
`tgg_match`): rules, stage and players. Reset your
per-match state here.

### match_end

A match scene is leaving, after GAME! or a quit. `tgg_in_match()` is still nonzero while
it runs.

### pad_read

A game-tier event: it hands over the game's own pad structs, so it's declared in
[`tgg/game/events.h`](../../mods/include/tgg/game/events.h), with `tgg_pads` and `tgg_pad_process`.

Each logic frame, in every scene, right after the game reads its controllers and before
anything acts on them. Change what `pads` points at and the frame runs on your input: a
recording, a script, a remote player's.

```c
typedef struct tgg_pads {
    HSD_PadStatus* status;   /* [4], by port: what the frame uses (HSD_PadMasterStatus) */
    PADStatus* raw;          /* [4], by port: the controller reports it was made from */
} tgg_pads;
```

Both are arrays of four in the game's own memory, indexed by port (0 is port 1).

- `status` is what the rest of the frame reads, from the menus to every fighter: buttons,
  sticks and triggers both in raw units (`stickX`, `analogL`) and from -1 to 1 (`nml_stickX`,
  0 to 1 for `nml_analogL`), already clamped and scaled (`HSD_PadStatus`,
  `sysdolphin/baselib/controller.h`).
- `raw` is what the controller reported, before the game clamped and scaled it (`PADStatus`,
  `dolphin/pad.h`): the pad queue entry the game just read. UCF reads raw sticks from it,
  so a mod that replaces a port's input sets both. The game doesn't process `raw` again.
- Set `button`, and leave `trigger`, `release` and `repeat`: after every subscriber, wherever
  `button` changed, the game works them out again from it, as it does when it reads a report.
- `err` is nonzero for a port with no controller; set it to 0 for a port you play.

A mod that has only controller reports (a remote player's, a recorded controller's) sets
`raw` and has the game make `status` from it with `tgg_pad_process`, as the game does when it
reads a controller: the sticks and triggers clamped, the stick directions added to the
buttons, the -1 to 1 values worked out.

```c
static void on_pads(tgg_pads* pads)
{
    pads->raw[1] = remote_report;   /* a PADStatus */
    tgg_pad_process(&pads->status[1], &pads->raw[1]);
}
TGG_ON(pad_read, on_pads);
```

It leaves `trigger`, `release` and `repeat` to the game, as above. A report's `err` counts as
in the game's read: `PAD_ERR_TRANSFER` keeps the port's last state, any other error releases
the port. `HSD_PadRenewMasterStatus` (`sysdolphin/baselib/controller.c`) is the game's own
read.

It's part of the simulation. When frames are run again (rollback), the input for each frame
is read again, so a mod that plays input from a recording keeps its place in the recording
in `TGG_STATE` ([state and rollback](../native/state-and-rollback.md)) and gives every frame its own
input. Synctest re-runs each frame from just after this event, with the input it left. A
frame's own order is in [`tick_end`](#tick_end).

### fighter_spawn

A fighter appears: at the start of a match, and after each KO.

### fighter_input

A fighter's controller input was read this frame and is about to be acted on. `input`
holds the control stick and C-stick, each axis from -1 to 1, the buttons held as
`TGG_BUTTON_*` bits, and the further analog trigger from 0 to 1, as the game read them (or as
a computer player set them). Change them and the fighter acts on your values. The fighter's
state and its stick timers are already set for the frame.

```c
typedef struct tgg_input {
    float stick_x, stick_y;
    float cstick_x, cstick_y;
    int buttons;
    float trigger;
} tgg_input;
```

The buttons and trigger are the controller's. The game works out the rest from yours as it
would from a controller: L, R or the trigger hold the shield, Z holds A and the shield, a
button counts as pressed on the frame it goes down, and the shield timers follow. So taking
L and R away and setting the trigger to 0 means no shield, and adding A presses A. START
can't be changed. Every later read in the frame, `tgg_fighter_buttons` included, sees your
values.

The `tgg.ucf` mod snaps the sticks to UCF's 1.0 cardinals here. Subscribers run one after
another, each seeing the last one's change.

### fighter_update

After the game updates a fighter each frame (`Fighter_procUpdate`, in
`melee/ft/fighter.c`).

### fighter_turn

A fighter in a tilt turn that hasn't turned yet checks its input. Its facing is already the
direction it's turning to. Set `turn->smash` to nonzero to make it a smash turn: the fighter
turns now and dashes back if its stick still points the new way. Set `turn->follower_too` as
well and the follower (Nana) dashes back with it on the same frame. UCF's dashback fix is this.

### fighter_check

The game is about to decide one of its own checks, at the point it decides it: the
check's other conditions have already passed. `check->kind` says which check, and
`check->pass` is what the game decided. Change `pass` to overrule it.

| `kind` | The check | `pass` means |
|---|---|---|
| `TGG_CHECK_SDI` | smash DI in hitlag | the stick moved within the SDI window |
| `TGG_CHECK_SHIELD_SDI` | the same on a shield, along the floor, from the x axis alone | the same |
| `TGG_CHECK_TUMBLE_FALL` | a sideways stick ending tumble | the stick crossed within the window |
| `TGG_CHECK_SQUAT_RELEASE` | the crouch's release | the stick is no longer held down enough |
| `TGG_CHECK_PLATFORM_DROP` | shield held, stick down, dropping through a platform | the stick is at or below the threshold |
| `TGG_CHECK_SPOT_DODGE` | a spot dodge from standing, with the shield button down | the stick is down far enough |
| `TGG_CHECK_SPOT_DODGE_SHIELD` | a spot dodge from the shield | the stick or C-stick is down far enough |
| `TGG_CHECK_OFFSCREEN_DAMAGE` | the fighter counts as off screen for offscreen damage | it shows in a magnifying bubble |
| `TGG_CHECK_STADIUM_CLOSE_UP` | Pokémon Stadium's screen keeps its close-up of the fighter | the close-up is still in the camera's view |
| `TGG_CHECK_COUNTS_FOR_SIDE` | the fighter counts toward the side the others are on (which way Whispy blows, where some attacks aim), asked for each awake opponent | yes |

### stage_check

The same as [`fighter_check`](#fighter_check), for a check that's about the stage and not a
fighter.

| `kind` | The check | `pass` means |
|---|---|---|
| `TGG_CHECK_STADIUM_TRANSFORM` | Pokémon Stadium goes on with its transformations, asked every frame | yes, except in Training Mode |

### fighter_damage

Before damage is added to a fighter's percent. Change `dmg->amount` to change the percent
added, or set it to 0 to cancel it. Change `dmg->knockback` to change how hard a launching hit
launches. Damage the fighter can't take at the moment isn't reported.

```c
typedef struct tgg_damage {
    float amount;       /* the percent to add */
    tgg_fighter source; /* the fighter whose hit dealt it, or TGG_NO_FIGHTER */
    int source_kind;    /* TGG_SOURCE_FIGHTER, _ITEM, _STAGE or _NONE */
    tgg_item item;      /* the item that dealt it, or TGG_NO_ITEM */
    float knockback;    /* how hard it launches, 0 when it doesn't */
} tgg_damage;
```

`source_kind` says what dealt it: a fighter (then `source` says who), an item (then `item` says
which, as `tgg/item.h` reads it), the stage (a hazard), or nothing (damage that isn't a hit).

`knockback` is the hit's launch from its damage, angle and the fighter's weight and percent,
before the game takes off for crouching, a charging smash and armor. Those still apply to
yours. It stays between the game's weakest and strongest launch (2500), and damage that doesn't
launch (0) can't be made to.

### fighter_damaged

After the damage was added, with what was added. The fighter's percent already includes
it.

### costume_file

A fighter costume is about to load from the disc: before a match, or when a fighter is
picked. `costume->character` and `costume->costume` say which (a content id such as
`"melee/fox"`, both Ice Climbers `"melee/ice-climbers"`, and 0 for the default color), `costume->disc_file` is the disc's file (`"PlFxOr.dat"`), and
`costume->file` is what loads. Set it to another disc path, usually one
[`tgg_files_add`](../native/files.md#adding-files) gave you, and that file loads instead. It has to
hold the same roots as the disc's file, which a skin for that costume does. The string has
to outlive the event.

While rollback is on (netplay), the game only takes a file that changes nothing but looks
(`tgg_file_looks_only`). For any other it loads the disc's and logs why, so a skin never
changes who someone can play. The game keeps a loaded costume until the scene changes, so a
choice made for one match holds for that match.

### fighter_land

A fighter lands during an aerial, before the game picks the landing lag. Read only:
`land->action` is the aerial, `land->lag_applies` is 0 for an auto-cancel, and the lag is
halved (an L-cancel) when `land->press_age`, the frames since L, R or Z was pressed, is below
`land->window` (7). An L-cancel trainer is this event and nothing else.

### fighter_ko

A fighter is KO'd, as the game takes the stock and counts the KO. `by` is the player who gets
the KO, the same one the results screen counts, or `TGG_NO_PLAYER` for a self-destruct. A
fighter hit by its own attack counts for its own player, as the game counts it. It comes in
every mode, stock or not. A KO feed or a KO counter is this event.

### player_spawn

As a multiplayer match is set up, each player's starting point is set. `spawn->port` is the
player, `spawn->teams` nonzero in a team match. Change `spawn->x` and `spawn->y` to move the
start, `spawn->facing` (1 right, -1 left) to turn the player. `tgg_stage()` and
`tgg_stage_spawn_x`/`_y` ([`tgg/stage.h`](curated.md#tggstageh)) give the stage and its own
starting points here. Neutral spawns is this event.

### results_enter

The results screen is about to open after a match. Set `results->skip` to nonzero and the
game goes on without it, as when a player leaves it; the records, KOs and unlock checks
still count.

### save_loaded

The save's main block is ready, loaded from the memory card or made new (no save, or after
erasing it). It can come more than once at boot. Change the save here with
[`tgg/save.h`](curated.md#tggsaveh): the rules the rules screen starts from, the Random
Stage Switch list, unlocks.

### rules_reset

The game set the VS rules to its defaults, at boot before the save loads and when the
player erases their data. Set other defaults with `tgg_save_set_rule`.

### stage_offered

The stage select opens (VS and the other multiplayer modes) and asks about each stage it
would show. `stage->stage` is the stage's content id (`"melee/battlefield"`); set
`stage->state` to `TGG_OFFER_OFF` (dimmed, can't be picked) or `TGG_OFFER_HIDDEN`. Stages
the player hasn't unlocked aren't asked about. Random picks follow the save's Random Stage
Switch list, not this.

## Missing an event?

Use a [hook](../native/hooks.md) in the meantime. Events get added where real mods need them, and a
hook several mods need is a good sign one belongs there.
