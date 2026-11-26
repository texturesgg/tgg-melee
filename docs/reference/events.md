---
title: "Events"
label: "Events"
description: "Every event tgg-melee emits, when it runs, its payload fields, and what tgg.change handlers can modify."
---

Subscribe to an event with `tgg.on.<event>(fn)` to observe it, or `tgg.change.<event>(fn)` to modify writable payload fields. Simulation events run in `sim.luau` and re-run on rollbacks; view events run in `view.luau` outside the simulation and never re-run. Handlers run in mod load order so each subscriber sees the previous one's changes.

## Every event

| Event | File | Phase | Writable fields | Summary |
| --- | --- | --- | --- | --- |
| [`init`](#init) | `view.luau` | `present` | - | Runs once at startup after the mod's settings are loaded (where a C mod's `TGG_INIT` runs). |
| [`posted`](#posted) | `view.luau` | `present` | - | Runs once for each value `sim.luau` passed to `tgg.post` once that frame is final, so rollbacks cannot undo or duplicate it. Delivered in... |
| [`tick`](#tick) | `sim.luau` | `sim` | - | Each logic frame, before the game's objects run, in every scene. |
| [`tick_end`](#tick_end) | `sim.luau` | `sim` | - | Each logic frame, after the game's objects ran, in every scene. |
| [`frame`](#frame) | `view.luau` | `present` | - | Once per displayed frame, before the next one starts. |
| [`advance`](#advance) | `view.luau` | `present` | - | Before each logic frame runs, in every scene, outside the simulation: the frame may be held, and earlier frames rolled back. |
| [`quit`](#quit) | `view.luau` | `present` | - | The game is about to exit. |
| [`hud_draw`](#hud_draw) | `view.luau` | `present` | - | Each displayed frame, after the scene is drawn: draw over it with tgg/draw.h, in every scene. |
| [`character_select_panel_draw`](#character_select_panel_draw) | `view.luau` | `present` | - | Each displayed frame on a character select, after hud_draw: for each open player panel, its name strip to draw on. |
| [`snapshot_loaded`](#snapshot_loaded) | `view.luau` | `present` | - | A snapshot was loaded (tgg/snapshot.h): the simulation jumped. |
| [`match_setup`](#match_setup) | `sim.luau` | `sim` | - | A match's setup starts, before the stage and the players draw from the RNG. |
| [`match_start`](#match_start) | `sim.luau` | `sim` | - | A match (any mode) is set up, before its first frame. |
| [`match_end`](#match_end) | `sim.luau` | `sim` | - | A match scene is leaving, after GAME! or a quit. |
| [`fighter_spawn`](#fighter_spawn) | `sim.luau` | `sim` | - | A fighter appears: at the start of a match, and after each KO. |
| [`fighter_input`](#fighter_input) | `sim.luau` | `sim` | `stick_x`, `stick_y`, `cstick_x`, `cstick_y`, `buttons`, `trigger` | A fighter's input was read this frame and is about to be acted on: its sticks, buttons and trigger may be changed, and each subscriber... |
| [`fighter_update`](#fighter_update) | `sim.luau` | `sim` | - | After a fighter's update each frame. |
| [`fighter_turn`](#fighter_turn) | `sim.luau` | `sim` | `smash`, `follower_too` | A fighter in a tilt turn that hasn't turned yet checks its input: its facing is already the direction it is turning to, and the turn state... |
| [`fighter_check`](#fighter_check) | `sim.luau` | `sim` | `pass` | The game is about to decide one of its checks (`tgg.check.*`), at the point it does so: its earlier conditions have held, its fighter's... |
| [`stage_check`](#stage_check) | `sim.luau` | `sim` | `pass` | The stage is about to decide one of its checks (`tgg.check.*`), at the point it does so. |
| [`fighter_damage`](#fighter_damage) | `sim.luau` | `sim` | `amount`, `knockback` | Before damage is added to a fighter's percent. |
| [`fighter_damaged`](#fighter_damaged) | `sim.luau` | `sim` | - | After that damage was added, with what was added. |
| [`fighter_land`](#fighter_land) | `sim.luau` | `sim` | - | A fighter lands during an aerial, before the game picks its landing lag. |
| [`fighter_ko`](#fighter_ko) | `sim.luau` | `sim` | - | A fighter is KO'd, with the player who gets the KO. |
| [`player_spawn`](#player_spawn) | `sim.luau` | `sim` | `x`, `y`, `facing` | A player's starting point for the match is set, as the match is set up: it may be moved. |
| [`results_enter`](#results_enter) | `sim.luau` | `sim` | `skip` | The results screen is about to open after a match: it may be skipped. |
| [`save_loaded`](#save_loaded) | `view.luau` | `present` | - | The save is ready: loaded from the memory card, or made new. |
| [`rules_reset`](#rules_reset) | `view.luau` | `present` | - | The game set the rules to its defaults, at boot before the save loads. |
| [`costume_file`](#costume_file) | C only | `present` | `file` | A fighter costume is about to load from the disc: another file may be named in its place. |
| [`stage_offered`](#stage_offered) | `view.luau` | `present` | `state` | The stage select opens: each stage is offered, and may be refused. |

## Simulation events

### tick

```luau
tgg.on.tick(fn: () -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(tick, fn)` (`void`)

Each logic frame, before the game's objects run, in every scene, menus included. Check tgg.in_match() if you only care about matches.

### tick_end

```luau
tgg.on.tick_end(fn: () -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(tick_end, fn)` (`void`)

Each logic frame, after the game's objects ran, in every scene: the pair of `tick`. A frame runs pad_read, tick, the game's objects, then tick_end. It runs while the match is on the game's own pause screen (the objects ran paused; gm_GetDbPauseFlag(1) is true), and not while tgg.control.pause holds the simulation, when no logic frame runs at all. Synctest runs each frame from tick to tick_end twice, from the input pad_read left.

### match_setup

```luau
tgg.on.match_setup(fn: (match: Match) -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(match_setup, fn)` (`const tgg_match* match`)

A match's setup starts (the matches match_start reports), before the stage and the players draw from the game's RNG: where a replay or netplay sets the seed the match starts from (tgg/game/). `match` is the setup the match is made from, to read: a mod chooses a match with tgg.control.boot_match. tgg.in_match() is still 0.

Payload `match` is a read-only [`Match`](match.md#type-match) table.

### match_start

```luau
tgg.on.match_start(fn: (match: Match) -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(match_start, fn)` (`const tgg_match* match`)

A match of any mode is set up, before its first frame. `match` is the match's setup (rules, stage, players). Reset your per-match state here.

Payload `match` is a read-only [`Match`](match.md#type-match) table.

### match_end

```luau
tgg.on.match_end(fn: () -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(match_end, fn)` (`void`)

A match scene is leaving, after GAME! or a quit. tgg.in_match() is still true while it runs.

### fighter_spawn

```luau
tgg.on.fighter_spawn(fn: (fighter: Fighter) -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(fighter_spawn, fn)` (`tgg_fighter fighter`)

A fighter appears, at the start of a match and after each KO.

### fighter_input

```luau
tgg.on.fighter_input(fn: (fighter: Fighter, input: Input) -> ())
tgg.change.fighter_input(fn: (fighter: Fighter, input: Input) -> ())
```

`sim.luau` · `sim` · `tgg.change` makes mod gameplay · since `1.0` · C: `TGG_ON(fighter_input, fn)` (`tgg_fighter fighter, tgg_input* input`)

A fighter's input was read this frame and is about to be acted on. Change `input` and the fighter acts on your values; each subscriber sees the previous one's change. L, R, or the trigger hold shield, Z holds A and shield, and START cannot be changed. Its state and stick timers are already set; the shield timers, which buttons went down, and every later read in the frame (`fighter.buttons` included) follow your changes. This changes how the game plays, so every code mod counts for netplay.

Payload `input`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `stick_x` | `number` | yes | The control stick, -1 to 1 on each axis; a change past that is held to it. |
| `stick_y` | `number` | yes | The control stick, -1 to 1 on each axis; a change past that is held to it. |
| `cstick_x` | `number` | yes | The C-stick, -1 to 1 on each axis; a change past that is held to it. |
| `cstick_y` | `number` | yes | The C-stick, -1 to 1 on each axis; a change past that is held to it. |
| `buttons` | `number` | yes | The buttons held, as tgg.button.* bits, as the controller (or the computer player) has them. Change them and the game works out the rest from yours, as it does from a controller: L, R or the trigger hold the shield, Z holds A and the shield, and a button counts as pressed on the frame it goes down. START can't be changed. |
| `trigger` | `number` | yes | How far the further analog trigger is pressed, 0 to 1, past the game's dead zone. A change past that is held to it. |

### fighter_update

```luau
tgg.on.fighter_update(fn: (fighter: Fighter) -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(fighter_update, fn)` (`tgg_fighter fighter`)

After a fighter's update each frame.

### fighter_turn

```luau
tgg.on.fighter_turn(fn: (fighter: Fighter, turn: Turn) -> ())
tgg.change.fighter_turn(fn: (fighter: Fighter, turn: Turn) -> ())
```

`sim.luau` · `sim` · `tgg.change` makes mod gameplay · since `1.0` · C: `TGG_ON(fighter_turn, fn)` (`tgg_fighter fighter, tgg_turn* turn`)

A fighter in a tilt turn that hasn't turned yet checks its input. Its facing is already the direction it is turning to. Set `turn.smash` to true to make it a smash turn: the fighter turns now and dashes back if its stick still points the new way. Set `turn.follower_too` as well so the follower (Nana) dashes back on the same frame.

Payload `turn`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `smash` | `boolean` | yes | True makes it a smash turn: the fighter turns now and dashes back if its stick still points the new way. |
| `follower_too` | `boolean` | yes | With `smash`: true makes the follower of the pair (Nana) dash back with it, as it would have had it read the same stick. |

### fighter_check

```luau
tgg.on.fighter_check(fn: (fighter: Fighter, check: Check) -> ())
tgg.change.fighter_check(fn: (fighter: Fighter, check: Check) -> ())
```

`sim.luau` · `sim` · `tgg.change` makes mod gameplay · since `1.0` · C: `TGG_ON(fighter_check, fn)` (`tgg_fighter fighter, tgg_check* check`)

The game is about to decide one of its checks (`check.kind`), at the point it does so, after its other conditions held. Change `check.pass` to overrule it.

Payload `check`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `kind` | `number` | no | Which check this is, a `tgg.check.*`. |
| `pass` | `boolean` | yes | What the game decided; a subscriber may change it to overrule the game. Each subscriber sees the previous one's value. |

### stage_check

```luau
tgg.on.stage_check(fn: (check: Check) -> ())
tgg.change.stage_check(fn: (check: Check) -> ())
```

`sim.luau` · `sim` · `tgg.change` makes mod gameplay · since `1.0` · C: `TGG_ON(stage_check, fn)` (`tgg_check* check`)

The stage is about to decide one of its checks (`check.kind`), at the point it does so. Change `check.pass` to overrule it.

Payload `check`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `kind` | `number` | no | Which check this is, a `tgg.check.*`. |
| `pass` | `boolean` | yes | What the game decided; a subscriber may change it to overrule the game. Each subscriber sees the previous one's value. |

### fighter_damage

```luau
tgg.on.fighter_damage(fn: (fighter: Fighter, dmg: Damage) -> ())
tgg.change.fighter_damage(fn: (fighter: Fighter, dmg: Damage) -> ())
```

`sim.luau` · `sim` · `tgg.change` makes mod gameplay · since `1.0` · C: `TGG_ON(fighter_damage, fn)` (`tgg_fighter fighter, tgg_damage* dmg`)

Before damage is added to a fighter's percent. Change `dmg.amount` to change the percent added, or set it to 0 to cancel it. Change `dmg.knockback` to change how hard a launching hit launches (before crouching, charging smash, and armor reductions, which still apply; capped at 2500, and non-launching damage of 0 cannot be made to launch). Damage the fighter can't take isn't reported.

Payload `dmg`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `amount` | `number` | yes | The percent to add. In fighter_damage, set it to change the percent added; 0 cancels it. Knockback is not affected. |
| `source` | `Fighter?` | no | The fighter whose hit dealt it, or nil for damage from anything else (an item, a stage hazard) or that isn't a hit. The game adds up a frame's hits on a fighter and applies them at once: when several dealt it, this is the one that dealt the most. |
| `source_kind` | `number` | no | What dealt it: `tgg.source.FIGHTER` (then `source` says who), `tgg.source.ITEM`, `tgg.source.STAGE`, or `tgg.source.NONE` for damage that isn't a hit. |
| `item` | `Item?` | no | With `tgg.source.ITEM`: the item that dealt it. nil otherwise. |
| `knockback` | `number` | yes | How hard the hit launches, before the game adjusts it for crouching, a charging smash and armor. 0 when the damage doesn't launch. In fighter_damage, set it to change the launch. It stays between the game's weakest and strongest launch, and damage that doesn't launch can't be made to. |

### fighter_damaged

```luau
tgg.on.fighter_damaged(fn: (fighter: Fighter, dmg: Damage) -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(fighter_damaged, fn)` (`tgg_fighter fighter, const tgg_damage* dmg`)

After that damage was added, with what was added (read only).

Payload `dmg`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `amount` | `number` | no | The percent to add. In fighter_damage, set it to change the percent added; 0 cancels it. Knockback is not affected. |
| `source` | `Fighter?` | no | The fighter whose hit dealt it, or nil for damage from anything else (an item, a stage hazard) or that isn't a hit. The game adds up a frame's hits on a fighter and applies them at once: when several dealt it, this is the one that dealt the most. |
| `source_kind` | `number` | no | What dealt it: `tgg.source.FIGHTER` (then `source` says who), `tgg.source.ITEM`, `tgg.source.STAGE`, or `tgg.source.NONE` for damage that isn't a hit. |
| `item` | `Item?` | no | With `tgg.source.ITEM`: the item that dealt it. nil otherwise. |
| `knockback` | `number` | no | How hard the hit launches, before the game adjusts it for crouching, a charging smash and armor. 0 when the damage doesn't launch. In fighter_damage, set it to change the launch. It stays between the game's weakest and strongest launch, and damage that doesn't launch can't be made to. |

### fighter_land

```luau
tgg.on.fighter_land(fn: (fighter: Fighter, land: Landing) -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(fighter_land, fn)` (`tgg_fighter fighter, const tgg_landing* land`)

A fighter lands during an aerial, before the game picks the landing lag (read only). `land.lag_applies` is true unless the aerial auto-canceled; landing lag is halved (an L-cancel) when `land.press_age` is below `land.window` (7). Only landings during an aerial come.

Payload `land`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `action` | `number` | no | The aerial it lands from: `tgg.action.ATTACK_AIR_N` to `_LW` (tgg/action.h), or a fighter's own (Peach's float attacks). |
| `lag_applies` | `boolean` | no | True when the aerial's landing lag applies: 0 is an auto-cancel, with nothing to L-cancel. |
| `press_age` | `number` | no | Frames since L, R or Z was last pressed. |
| `window` | `number` | no | The L-cancel window: the landing lag is halved when press_age is below it (7 frames). |

### fighter_ko

```luau
tgg.on.fighter_ko(fn: (fighter: Fighter, ko: Ko) -> ())
```

`sim.luau` · `sim` · since `1.0` · C: `TGG_ON(fighter_ko, fn)` (`tgg_fighter fighter, const tgg_ko* ko`)

A fighter is KO'd, as the game takes the stock and counts the KO. `ko.by` is the player who gets the KO, as the results count it, or nil for a self-destruct. A fighter hit by its own attack counts for its own player. Comes in every mode, stock or not.

Payload `ko`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `by` | `Player?` | no | The player who gets the KO, or nil for a self-destruct. |

### player_spawn

```luau
tgg.on.player_spawn(fn: (spawn: Spawn) -> ())
tgg.change.player_spawn(fn: (spawn: Spawn) -> ())
```

`sim.luau` · `sim` · `tgg.change` makes mod gameplay · since `1.0` · C: `TGG_ON(player_spawn, fn)` (`tgg_spawn* spawn`)

As a multiplayer match is set up, each player's starting point is set; change `spawn.x`, `spawn.y`, and `spawn.facing` (1 right, -1 left) to move or turn the player. Use `tgg.stage.current`, `tgg.stage.spawn_x`, and `tgg.stage.spawn_y` for the stage's own starting points.

Payload `spawn`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `port` | `number` | no | The player slot (0 is port 1). |
| `x` | `number` | yes | Where the player appears, in stage units; a change is held to -10000 to 10000. |
| `y` | `number` | yes | Where the player appears, in stage units; a change is held to -10000 to 10000. |
| `facing` | `number` | yes | 1 facing right, -1 facing left. |
| `teams` | `boolean` | no | True in a team match. |

### results_enter

```luau
tgg.on.results_enter(fn: (results: Results) -> ())
tgg.change.results_enter(fn: (results: Results) -> ())
```

`sim.luau` · `sim` · `tgg.change` makes mod gameplay · since `1.0` · C: `TGG_ON(results_enter, fn)` (`tgg_results* results`)

The results screen after a match is about to open; set `results.skip` to true to go on without it. Records, KOs, and unlock checks still count.

Payload `results`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `skip` | `boolean` | yes | Set it to true to skip the screen: the game goes on to what follows it, as when a player leaves it. |

## View events

### init

```luau
tgg.on.init(fn: () -> ())
```

`view.luau` · `present` · since `1.0`

Runs once at startup after the mod's settings are loaded (where a C mod's `TGG_INIT` runs). Use it for startup calls that depend on settings before the game enters menus, such as `tgg.control.boot_mode`.

### posted

```luau
tgg.on.posted(fn: (value: any) -> ())
```

`view.luau` · `present` · since `1.0`

Runs once for each value `sim.luau` passed to [`tgg.post`](tgg.md#post) once that frame is final, so rollbacks cannot undo or duplicate it. Delivered in posted order, before `advance` handlers.

### frame

```luau
tgg.on.frame(fn: () -> ())
```

`view.luau` · `present` · since `1.0` · C: `TGG_ON(frame, fn)` (`void`)

Once per displayed frame, before the next one starts. It never runs during a re-run, so it's the place for logging, timing and anything that must happen once.

### advance

```luau
tgg.on.advance(fn: (adv: Advance) -> ())
```

`view.luau` · `present` · since `1.0` · C: `TGG_ON(advance, fn)` (`tgg_advance* adv`)

Before each logic frame runs, in every scene, once per frame and never during a re-run. Nothing a subscriber does here is part of the simulation. Set `adv.hold` to keep the frame from running until the next displayed frame; call tgg_rollback (tgg/rollback.h) to run earlier frames again first. Netplay reads the network here. With the game running behind, several logic frames run per displayed frame, each with its own advance.

Payload `adv`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `frame` | `number` | no | The frame about to run (tgg.frame(): -1 outside a match, or when rollback is off). |
| `hold` | `boolean` | no | Set it to true to hold the frame: it doesn't run now, the game draws the scene again, and advance comes again for the same frame on the next displayed frame. |

### quit

```luau
tgg.on.quit(fn: () -> ())
```

`view.luau` · `present` · since `1.0` · C: `TGG_ON(quit, fn)` (`void`)

The game is about to exit (the window closed, the replay check or TGG_EXIT_FRAME ended the run). The last chance to save or say goodbye; keep it short. Not called on a crash.

### hud_draw

```luau
tgg.on.hud_draw(fn: () -> ())
```

`view.luau` · `present` · since `1.0` · C: `TGG_ON(hud_draw, fn)` (`void`)

Each displayed frame, after the scene is drawn and before it is shown, in every scene. The tgg/draw.h calls work here: rectangles, text in the game's font and the game's images, in the 640x480 screen. Subscribers draw in load order, so a later mod draws over an earlier one. Nothing drawn is part of the game's state.
See [../guides/hud](../guides/hud.md)

### character_select_panel_draw

```luau
tgg.on.character_select_panel_draw(fn: (panel: Panel) -> ())
```

`view.luau` · `present` · since `1.0` · C: `TGG_ON(character_select_panel_draw, fn)` (`const tgg_panel* panel`)

Each displayed frame on a character select, after hud_draw, once for each open player panel: the strip at the bottom of the panel where a name tag shows (`panel`). Draw there with tgg/draw.h: a player's name, their ping. Nothing drawn is part of the game's state.

Payload `panel`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `port` | `number` | no | The panel's player slot, 0 to 3. |
| `x` | `number` | no | The strip's left edge. |
| `y` | `number` | no | The strip's top edge. |
| `w` | `number` | no | The strip's width. |
| `h` | `number` | no | The strip's height. |

### snapshot_loaded

```luau
tgg.on.snapshot_loaded(fn: () -> ())
```

`view.luau` · `present` · since `1.0` · C: `TGG_ON(snapshot_loaded, fn)` (`void`)

A snapshot was loaded (tgg/snapshot.h), at the boundary before the next logic frame, which runs from it. For presentation code that counts or records things: a trainer's rate, a replay recorder, which should stop recording the match (its replay can't play back past a jump).

### save_loaded

```luau
tgg.on.save_loaded(fn: () -> ())
```

`view.luau` · `present` · since `1.0` · C: `TGG_ON(save_loaded, fn)` (`void`)

The save's main block is ready, loaded from the memory card or made new: change it with tgg/save.h. It can come more than once at boot.

### rules_reset

```luau
tgg.on.rules_reset(fn: () -> ())
```

`view.luau` · `present` · since `1.0` · C: `TGG_ON(rules_reset, fn)` (`void`)

The game set the rules to its defaults, at boot before the save loads: set other defaults with tgg.save.set_rule.

### stage_offered

```luau
tgg.on.stage_offered(fn: (stage: StageOffered) -> ())
tgg.change.stage_offered(fn: (stage: StageOffered) -> ())
```

`view.luau` · `present` · writable via `tgg.change` · since `1.0` · C: `TGG_ON(stage_offered, fn)` (`tgg_stage_offered* stage`)

The stage select opens (VS and the other multiplayer modes), and asks about each stage it would show. A subscriber may turn a stage off (shown dimmed in its place, and it can't be picked) or hide it. Stages the player hasn't unlocked aren't asked about. Random picks follow the game's Random Stage Switch, not this.

Payload `stage`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `stage` | `string` | no | The stage, as a content id ("melee/battlefield"). |
| `state` | `number` | yes | `tgg.offer.ON`, `tgg.offer.OFF` or `tgg.offer.HIDDEN`. A subscriber may change it; each sees the previous one's. |

## C only

These events are available to native C mods only.

### costume_file

```c
typedef void tgg_event_costume_file_fn(tgg_costume_file* costume);
```

`C only` · `present` · since `1.0` · header [`tgg/events.h`](../../mods/include/tgg/events.h)

A fighter costume is about to load, before a match or when a fighter is picked. Name another file in `costume->file` to load it instead, such as a skin added with tgg_files_add. While rollback is on (netplay) the game only takes a file that changes nothing but looks (tgg_file_looks_only); for any other it loads the disc's and logs why, so a skin never changes who a player can play. The game keeps a loaded costume until the scene changes.

Payload `costume`:

| Field | Type | Writable | Description |
| --- | --- | --- | --- |
| `character` | `const char*` | no | The character, as a content id ("melee/fox"; both Ice Climbers are "melee/ice-climbers"), and its costume index (0 is the default). |
| `costume` | `int` | no | The character, as a content id ("melee/fox"; both Ice Climbers are "melee/ice-climbers"), and its costume index (0 is the default). |
| `disc_file` | `const char*` | no | The disc's file for it: "PlFxOr.dat". |
| `file` | `const char*` | yes | The file the game loads: disc_file, or another disc path a subscriber names (one tgg_files_add gave), which has to hold the same roots. Each subscriber sees the previous one's choice. The string must outlive the load. |

### pad_read

```c
typedef void tgg_event_pad_read_fn(tgg_pads* pads);
```

`C only` · `sim` · `game tier` · header [`tgg/game/events.h`](../../mods/include/tgg/game/events.h)

A game-tier event declared in [`tgg/game/events.h`](../../mods/include/tgg/game/events.h) (with `tgg_pads` and `tgg_pad_process`). Runs each logic frame right after the game reads its controllers and before anything acts on them. Modify `pads->raw[port]` and call `tgg_pad_process(&pads->status[port], &pads->raw[port])` to feed recorded, scripted, or remote player input into the simulation.
