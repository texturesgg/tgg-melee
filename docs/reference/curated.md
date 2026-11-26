---
title: The curated layer
label: Curated API
description: Every stable read, write, event, and constant in the mod API, with Luau and C names side by side.
---

# The curated layer

The game's state under the API's own names: what a fighter is doing, the mode and
scene, the stage, the controllers, the save. These are stable tier
([tiers](../native/tiers.md)): their meaning holds across updates of the game's code. The
page is made from `mods/api/curated.json`, as the headers are.

Each call is a **read** or a **write**, and **sim** (part of the game's
simulation: call it from simulation code, and a write changes the match) or
**present** (what's shown; never changes the match), or **shared** (a shared
screen's code, which runs in step on every game in a session and decides what's
played). The build records which sim writes a mod uses
([package format](../native/package-format.md#manifest)).

The Script column is each call's name for script mods ([sim and view](../concepts/sim-and-view.md)): a handle's
read is a property (`fighter.percent`), its write a method (`fighter:set_percent`).
"with views" marks a call scripts get once views are in.

## `tgg/action.h`

A fighter's action state, as `tgg_fighter_action` gives it. The common states, which every fighter shares, have names here. A fighter's own states (its specials) are numbered from `TGG_ACTION_FIGHTER_FIRST` up, in that fighter's order.

`TGG_ACTION_*`: The common action states. 342 names, from `TGG_ACTION_DEAD_DOWN`, `TGG_ACTION_DEAD_LEFT`, `TGG_ACTION_DEAD_RIGHT`, `TGG_ACTION_DEAD_UP`, `TGG_ACTION_DEAD_UP_STAR`, `TGG_ACTION_DEAD_UP_STAR_ICE`.

## `tgg/mode.h`

The game mode the game is in: VS, Training, a 1P mode, the menus. `tgg_boot_mode` takes the same numbers.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_mode()` | read, sim | `tgg.mode.current` | 1.0 | The game mode now, a `TGG_MODE_*`. |
| `tgg_mode_pause_screen()` | read, sim | `tgg.mode.pause_screen` | 1.0 | Nonzero while a match is on its pause screen. |
| `tgg_mode_single_player()` | read, sim | `tgg.mode.single_player` | 1.0 | Nonzero in a 1P mode: Classic, Adventure, All-Star, the Stadium modes, Training and the special VS that are played alone. |

## `tgg/fighter.h`

What a fighter is doing, by handle ([tiers](../native/tiers.md#fighters)). A handle whose fighter is gone reads as 0 (NULL for a string).

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_fighter_at(port, follower)` | read, sim | `tgg.fighter.at` | 1.0 | The fighter in player slot `port` (0 to 5), the follower of the pair when `follower` is nonzero, or `TGG_NO_FIGHTER` when there isn't one now. |
| `tgg_fighter_port(fighter)` | read, sim | `fighter.port` | 1.0 | The fighter's player slot (0 to 5), or -1 for `TGG_NO_FIGHTER`. |
| `tgg_fighter_follower(fighter)` | read, sim | `fighter.follower` | 1.0 | Nonzero for the follower of a pair (Nana). |
| `tgg_fighter_character(fighter)` | read, sim | `fighter.character` | 1.0 | The fighter's character as a content id (`"melee/fox"`). The follower of a pair has the pair's. |
| `tgg_fighter_action(fighter)` | read, sim | `fighter.action` | 1.0 | The action state, a `TGG_ACTION_*` (`tgg/action.h`). |
| `tgg_fighter_action_frame(fighter)` | read, sim | `fighter.action_frame` | 1.0 | The frame of the action state's animation. |
| `tgg_fighter_x(fighter)` | read, sim | `fighter.x` | 1.0 | The position, in stage units. |
| `tgg_fighter_y(fighter)` | read, sim | `fighter.y` | 1.0 | The position, in stage units. |
| `tgg_fighter_facing(fighter)` | read, sim | `fighter.facing` | 1.0 | 1 facing right, -1 facing left. |
| `tgg_fighter_grounded(fighter)` | read, sim | `fighter.grounded` | 1.0 | Nonzero on the ground, 0 in the air. |
| `tgg_fighter_speed_x(fighter)` | read, sim | `fighter.speed_x` | 1.0 | Its own speed in the air: what it moves by from its own actions. |
| `tgg_fighter_speed_y(fighter)` | read, sim | `fighter.speed_y` | 1.0 | Its own vertical speed. |
| `tgg_fighter_knockback_x(fighter)` | read, sim | `fighter.knockback_x` | 1.0 | The speed knockback gives it. |
| `tgg_fighter_knockback_y(fighter)` | read, sim | `fighter.knockback_y` | 1.0 | The speed knockback gives it. |
| `tgg_fighter_ground_speed(fighter)` | read, sim | `fighter.ground_speed` | 1.0 | Its speed along the ground. |
| `tgg_fighter_percent(fighter)` | read, sim | `fighter.percent` | 1.0 | Its damage percent. |
| `tgg_fighter_stocks(fighter)` | read, sim | `fighter.stocks` | 1.0 | Stocks left. |
| `tgg_fighter_shield(fighter)` | read, sim | `fighter.shield` | 1.0 | The shield's health. |
| `tgg_fighter_hitlag(fighter)` | read, sim | `fighter.hitlag` | 1.0 | Frames of hitlag left. |
| `tgg_fighter_jumps_used(fighter)` | read, sim | `fighter.jumps_used` | 1.0 | Jumps used since it last touched the ground or a ledge, the first jump included. |
| `tgg_fighter_jumps_max(fighter)` | read, sim | `fighter.jumps_max` | 1.0 | Jumps it has in all, the first included. |
| `tgg_fighter_cancel_press_age(fighter)` | read, sim | `fighter.cancel_press_age` | 1.0 | Frames since L, R or Z was last pressed (up to 255), as the game counts them for L-canceling: a landing's lag is halved when it's below the window (`tgg_landing` in the fighter_land event). |
| `tgg_fighter_intangible(fighter)` | read, sim | `fighter.intangible` | 1.0 | Frames left of the intangibility a ledge grab gives. |
| `tgg_fighter_cpu(fighter)` | read, sim | `fighter.cpu` | 1.0 | Nonzero while a computer player controls it. |
| `tgg_fighter_out_of_play(fighter)` | read, sim | `fighter.out_of_play` | 1.0 | Nonzero while it's out of play: KO'd and not back yet, or still entering the stage. |
| `tgg_fighter_set_x(fighter, x)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:set_x` (sim only) | 1.0 | Moves the fighter to `x`, as if it had moved there itself this frame. Held to -10000 to 10000. |
| `tgg_fighter_set_y(fighter, y)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:set_y` (sim only) | 1.0 | Moves the fighter to `y`, as if it had moved there itself this frame. Held to -10000 to 10000. |
| `tgg_fighter_set_speed_x(fighter, speed)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:set_speed_x` (sim only) | 1.0 | Sets the fighter's own horizontal speed (not knockback), in units a frame, held to -1000 to 1000. |
| `tgg_fighter_set_speed_y(fighter, speed)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:set_speed_y` (sim only) | 1.0 | Sets the fighter's own vertical speed (not knockback), in units a frame, up positive, held to -1000 to 1000. |
| `tgg_fighter_set_percent(fighter, percent)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:set_percent` (sim only) | 1.0 | Sets the fighter's percent, 0 to 999, and the HUD's with it. |
| `tgg_fighter_set_facing(fighter, facing)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:set_facing` (sim only) | 1.0 | Turns the fighter: 1 faces right, -1 left (the sign is what counts). |
| `tgg_fighter_set_stocks(fighter, stocks)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:set_stocks` (sim only) | 1.0 | Sets the stocks left of the fighter's player, 0 to 99. |
| `tgg_fighter_enter_action(fighter, action)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:enter_action` (sim only) | 1.0 | Puts the fighter in an action state the way the game itself enters it: `TGG_ACTION_WAIT` on the ground, `TGG_ACTION_FALL` in the air. Returns 0, changing nothing, for any other state, or one that doesn't fit where the fighter is. |
| `tgg_fighter_set_intangible(fighter, frames)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:set_intangible` (sim only) | 1.0 | Makes the fighter intangible (hits pass through it) for at least `frames` more frames, as respawning does. A longer timer it already has stays. |
| `tgg_fighter_attribute(fighter, attribute)` | read, sim | `fighter:attribute` | 1.0 | The fighter's own `attribute` (one of `TGG_ATTRIBUTE_*`): what `tgg_fighter_set_attribute` set this match, or else its character's. A metal box, a bunny hood or a size change changes the number the game uses but not this one. 0 for one that isn't on the list. |
| `tgg_fighter_set_attribute(fighter, attribute, value)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | `fighter:set_attribute` (sim only) | 1.0 | Sets the fighter's own `attribute` (one of `TGG_ATTRIBUTE_*`) for the rest of the match, held to 0 to 1000. A metal box, a bunny hood or a size change still changes it the way they do. Every fighter starts the next match with its character's again. |
| `tgg_fighter_behaves_as(fighter)` | read, sim | `fighter.behaves_as` | 1.0 | The content id of the fighter it behaves as: the same as `tgg_fighter_character` for the game's own fighters, the one an added fighter is built on for the others. Compare this, not the character, to check what a fighter can do. |
| `tgg_fighter_controller(fighter)` | read, sim | `fighter.controller` | 1.0 | The controller port (0 to 3) the fighter is on, or -1 for none. A fighter the computer plays has one too: `tgg_fighter_cpu` says whether the controller is read. |
| `tgg_fighter_stick_x(fighter)` | read, sim | `fighter.stick_x` | 1.0 | The control stick the fighter acts on this frame, -1 to 1, after `fighter_input`. |
| `tgg_fighter_stick_y(fighter)` | read, sim | `fighter.stick_y` | 1.0 | The control stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`. |
| `tgg_fighter_stick_prev_x(fighter)` | read, sim | `fighter.stick_prev_x` | 1.0 | The control stick the fighter acted on the frame before, -1 to 1. |
| `tgg_fighter_stick_prev_y(fighter)` | read, sim | `fighter.stick_prev_y` | 1.0 | The control stick the fighter acted on the frame before, -1 to 1 (up positive). |
| `tgg_fighter_cstick_x(fighter)` | read, sim | `fighter.cstick_x` | 1.0 | The C-stick the fighter acts on this frame, -1 to 1, after `fighter_input`. |
| `tgg_fighter_cstick_y(fighter)` | read, sim | `fighter.cstick_y` | 1.0 | The C-stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`. |
| `tgg_fighter_buttons(fighter)` | read, sim | `fighter.buttons` | 1.0 | The buttons the fighter acts on this frame, as TGG_BUTTON_* bits, after `fighter_input`. As the game counts them: Z holds A too. |
| `tgg_fighter_buttons_pressed(fighter)` | read, sim | `fighter.buttons_pressed` | 1.0 | The buttons that went down this frame, as TGG_BUTTON_* bits, after `fighter_input`. In hitlag the game adds up the presses until hitlag ends. |
| `tgg_fighter_trigger(fighter)` | read, sim | `fighter.trigger` | 1.0 | How far the fighter's shield is pressed this frame, 0 to 1, after `fighter_input`. As the game counts it: L or R pressed all the way down is 1, and Z is a light press. |
| `tgg_fighter_stick_x_age(fighter)` | read, sim | `fighter.stick_x_age` | 1.0 | Frames since the control stick's x last crossed the smash threshold (0 on the frame it crossed). A move that uses the press sets it to 254. |
| `tgg_fighter_stick_y_age(fighter)` | read, sim | `fighter.stick_y_age` | 1.0 | Frames since the control stick's y last crossed the smash threshold (0 on the frame it crossed). A move that uses the press sets it to 254. |
| `tgg_fighter_stick_x_age_kept(fighter)` | read, sim | `fighter.stick_x_age_kept` | 1.0 | Like `tgg_fighter_stick_x_age`, but no move resets it. |
| `tgg_fighter_stick_y_age_kept(fighter)` | read, sim | `fighter.stick_y_age_kept` | 1.0 | Like `tgg_fighter_stick_y_age`, but no move resets it. |
| `tgg_fighter_on_platform(fighter)` | read, sim | `fighter.on_platform` | 1.0 | Nonzero while the fighter stands on a platform it can drop through. |

## `tgg/player.h`

The players of the match being played, by player slot (0 is port 1): who's in it and their HUD. The setup they came from is a `tgg_match`.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_player_kind(player)` | read, sim | `player.kind` | 1.0 | Who plays player `player` in the match now: `TGG_PLAYER_HUMAN`, `_CPU`, `_DEMO` or `_NONE` (`tgg/match.h`). |
| `tgg_player_team(player)` | read, sim | `player.team` | 1.0 | The player's team in a team match: 0 red, 1 blue, 2 green. |
| `tgg_player_stocks(player)` | read, sim | `player.stocks` | 1.0 | The player's stocks left. |
| `tgg_player_hud_x(player)` | read, present | `player.hud_x` (view only) | 1.0 | The center of the player's percent on screen, in 640 by 480 screen units; -1 when the player has no HUD. |
| `tgg_player_hud_y(player)` | read, present | `player.hud_y` (view only) | 1.0 | The bottom of the player's HUD on screen, in 640 by 480 screen units; -1 when the player has no HUD. |

## `tgg/match.h`

A match's setup: its rules, its players and its stage, as `tgg_match_play`, `tgg_boot_match` and the match events take it. C reads and changes a `tgg_match` with the calls below; scripts get the same setup as a plain table, `Match`, built with `tgg.match.new()` and read with `tgg.match.current()`. Characters and stages are content ids in the table, so it can be kept in `state` and sent to another game.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_match_defaults(match)` | read, sim | `tgg.match.new` | 1.0 | Fills `match` with the game's own defaults, the same on every machine (never this save's rules): a time match with no time limit, items on, every player slot empty, no stage chosen. |
| `tgg_match_player(match, player)` | read, sim | no | 1.0 | Player `player`'s kind: TGG_PLAYER_HUMAN, _CPU, _DEMO or _NONE. |
| `tgg_match_set_player(match, player, kind)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_character(match, player)` | read, sim | no | 1.0 | Player `player`'s character as a content id ("melee/fox"), or NULL when the slot has none this game knows. Safe to send and save. |
| `tgg_match_set_character(match, player, id)` | write, present, never reaches a match | no | 1.0 | Sets player `player`'s character by content id. Returns 0, or -1 if this game doesn't have it (the match is left as it was). |
| `tgg_match_character_number(match, player)` | read, sim | no | 1.0 | Player `player`'s character number, for this run only (tgg/content.h). |
| `tgg_match_costume(match, player)` | read, sim | no | 1.0 | Player `player`'s costume: 0 is the character's default. An added costume plays as the number its `like` gives, and which added costume a player wears is held by the game for the next match (tgg_content_costume_pick, tgg_content_costume in tgg/content.h), not in the tgg_match. |
| `tgg_match_set_costume(match, player, costume)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_stage(match)` | read, sim | no | 1.0 | The stage as a content id ("melee/battlefield"), or NULL for none this game knows. Safe to send and save. |
| `tgg_match_set_stage(match, id)` | write, present, never reaches a match | no | 1.0 | Sets the stage by content id. Returns 0, or -1 if this game doesn't have it (the match is left as it was). |
| `tgg_match_stage_number(match)` | read, sim | no | 1.0 | The stage's number, for this run only (tgg/content.h). |
| `tgg_match_stocks(match)` | read, sim | no | 1.0 | The stocks each player starts with in a stock match, or 0 for a time match. |
| `tgg_match_set_stocks(match, stocks)` | write, present, never reaches a match | no | 1.0 | Makes it a stock match where every player starts with `stocks` (1 to 99), or a time match with 0. |
| `tgg_match_time(match)` | read, sim | no | 1.0 | The time limit in seconds, or 0 for none. |
| `tgg_match_set_time(match, seconds)` | write, present, never reaches a match | no | 1.0 | Sets the time limit in seconds, 0 to 5999 (99:59); 0 is no limit. |
| `tgg_match_teams(match)` | read, sim | no | 1.0 | Nonzero for a team match. |
| `tgg_match_set_teams(match, teams)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_team(match, player)` | read, sim | no | 1.0 | Player `player`'s team in a team match: 0 red, 1 blue, 2 green. |
| `tgg_match_set_team(match, player, team)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_cpu_level(match, player)` | read, sim | no | 1.0 | A computer player's level, 1 to 9 (0 in a slot no computer has played yet). Setting a slot to TGG_PLAYER_CPU with level 0 gives it level 9. |
| `tgg_match_set_cpu_level(match, player, level)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_items(match)` | read, sim | no | 1.0 | How often items appear: -1 off, 0 to 4 very low to very high. |
| `tgg_match_set_items(match, items)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_damage_ratio(match)` | read, sim | no | 1.0 | The damage ratio, 1 the usual; set from 0.5 to 2. |
| `tgg_match_set_damage_ratio(match, ratio)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_friendly_fire(match)` | read, sim | no | 1.0 | Nonzero when team members can hit each other. |
| `tgg_match_set_friendly_fire(match, on)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_self_destruct(match)` | read, sim | no | 1.0 | What a self-destruct costs a player's score: 0, -1 or -2. |
| `tgg_match_set_self_destruct(match, points)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_pause(match)` | read, sim | no | 1.0 | Nonzero when players can pause. Off sets TGG_MATCH_NO_PAUSE: nobody can pause, as on Slippi online. |
| `tgg_match_set_pause(match, on)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_match_current(out)` | read, sim | `tgg.match.current` | 1.0 | The match being played, as its match_start event handed it: fills `out` and returns 0, or returns -1 outside a match. |

`Match` (scripts): A match's setup as scripts hold it: a plain table, so it can be kept in `state`, read in the view file and sent to another game. Make one with tgg.match.new(), which gives the game's own defaults (never the save's rules), and change its fields. A field left out keeps its default. Characters and stages are content ids.

| Field | Type | |
|---|---|---|
| `stage` | string? | The stage, as a content id ("melee/battlefield"); nil for none chosen yet. |
| `stocks` | number | The stocks each player starts with, 1 to 99, or 0 for a time match. |
| `time` | number | The time limit in seconds, 0 to 5999; 0 is no limit. |
| `teams` | boolean | True for a team match. |
| `items` | number | How often items appear: -1 off, 0 to 4 very low to very high. |
| `damage_ratio` | number | The damage ratio, 0.5 to 2; 1 is the usual. |
| `friendly_fire` | boolean | True when team members can hit each other. |
| `self_destruct` | number | What a self-destruct costs a player's score: 0, -1 or -2. |
| `pause` | boolean | True when players can pause. |
| `players` | { MatchPlayer } | The six player slots, port 1 first. A slot left out is empty. Online, the session's first game plays the first human slot, the second game the second, and so on. |
| `rest` | string? | The rest of the setup, which the fields above don't name (handicaps, the item list and the like), so a match read and played again stays the same. Leave it as it is. It's only kept within one run of the game: a match saved to a file and read back later starts from the defaults for these. |

`MatchPlayer` (scripts): A player slot in a `Match`.

| Field | Type | |
|---|---|---|
| `kind` | number | Who plays it: tgg.player.HUMAN, CPU, DEMO or NONE (empty). |
| `character` | string? | The character, as a content id ("melee/fox"); nil when the slot has none. |
| `costume` | number | The costume, 0 the character's default. |
| `team` | number | The team in a team match: 0 red, 1 blue, 2 green. |
| `cpu_level` | number | A computer player's level, 1 to 9. 0 gives a computer player level 9. |

## `tgg/session.h`

Playing together: how many games are in the session, their shared menu input and random numbers, and starting a match on every game. Offline is a session of one.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_session_players()` | read, present | `tgg.session.players` | 1.0 | How many games play together: 1 offline. |
| `tgg_session_me()` | read, present | `tgg.session.me` (view only) | 1.0 | This game's place in the session, from 0; 0 is the host. 0 offline. |
| `tgg_session_menu_input(player)` | read, shared | `tgg.session.menu_input` (sim only) | 1.0 | Player `player`'s menu input this tick, as TGG_MENU_* bits (tgg/input.h), the same on every game. In a shared screen's frame. Offline, player 0's is this machine's (tgg_menu_input) and the others' are 0. |
| `tgg_session_name(player)` | read, present | `tgg.session.name` (view only) | 1.0 | Player `player`'s name, for showing: the Name Tag they picked on the character select, else the name their game set with tgg_session_set_name, else NULL (show "P2" and so on). Each game's own goes to the others. A tag in kana, which the port's font can't draw, counts as none. |
| `tgg_session_set_name(name)` | write, present, never reaches a match | no | 1.0 | This game's player's name when they pick no Name Tag: their textures.gg name, say. NULL or "" for none. The port copies it. |
| `tgg_session_random()` | write, shared | `tgg.session.random` (sim only) | 1.0 | The session's shared random numbers: the same sequence on every game, as long as only shared code draws from them, the same number of times. |
| `tgg_match_play(match)` | write, shared | `tgg.match.play` | 1.0 | Starts a VS match set up as `match` says, on every game in the session: the one call a mod makes to start a match, offline or online. From a screen; in a session, from a shared screen's frame, where every game calls it with the same `match`. The screen's `frame` doesn't run again until it comes back when the match ends, as with tgg_screen_play_match. From a shared screen online, the match starts once every game's check of the scripts' state agrees, and a match that can't start ends the mode. Returns 0, or -1 when no screen is shown or the session can't start one. |
| `tgg_session_provide(provider)` | write, present, never reaches a match | no | 1.0 | A netplay mod opened a session (`provider`) or closed it (NULL). One at a time: returns 0, or -1 while another provider's session is open. |
| `tgg_session_posted(from, data, len)` | write, present, never reaches a match | no | 1.0 | A netplay mod passes on another game's post (`from`, its place). |
| `tgg_session_match_offered(match)` | write, present, never reaches a match | no | 1.0 | A netplay mod passes on the host's offer_match on every other game: the game plays `match` next, through its own menus. |

## `tgg/stage.h`

The stage of the match being played: which one, as a content id, and its own starting points.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_stage()` | read, sim | `tgg.stage.current` | 1.0 | The stage being played, as a content id ("melee/battlefield"), or NULL outside a match. |
| `tgg_stage_spawn_x(index)` | read, sim | `tgg.stage.spawn_x` | 1.0 | Where the stage's own starting point `index` (0 to 3) is, across; 0 outside a match. |
| `tgg_stage_spawn_y(index)` | read, sim | `tgg.stage.spawn_y` | 1.0 | Where the stage's own starting point `index` (0 to 3) is, up; 0 outside a match. |
| `tgg_stage_camera_left()` | read, sim | `tgg.stage.camera_left` | 1.0 | The camera's bounds: how far left it goes, in stage units; 0 outside a match. |
| `tgg_stage_camera_right()` | read, sim | `tgg.stage.camera_right` | 1.0 | How far right the camera goes, in stage units; 0 outside a match. |
| `tgg_stage_camera_top()` | read, sim | `tgg.stage.camera_top` | 1.0 | How high the camera goes, in stage units; 0 outside a match. |
| `tgg_stage_camera_bottom()` | read, sim | `tgg.stage.camera_bottom` | 1.0 | How low the camera goes, in stage units; 0 outside a match. |
| `tgg_stage_blast_zone_left()` | read, sim | `tgg.stage.blast_zone_left` | 1.0 | The left blast zone: a fighter past it is KO'd. In stage units; 0 outside a match. |
| `tgg_stage_blast_zone_right()` | read, sim | `tgg.stage.blast_zone_right` | 1.0 | The right blast zone: a fighter past it is KO'd. In stage units; 0 outside a match. |
| `tgg_stage_blast_zone_top()` | read, sim | `tgg.stage.blast_zone_top` | 1.0 | The top blast zone: a fighter knocked up past it is KO'd (one that only jumps or flies up there isn't). In stage units; 0 outside a match. |
| `tgg_stage_blast_zone_bottom()` | read, sim | `tgg.stage.blast_zone_bottom` | 1.0 | The bottom blast zone: a fighter below it is KO'd. In stage units; 0 outside a match. |

## `tgg/save.h`

The save's settings and unlocks: the VS rules the rules screen starts from, the item switch, the Random Stage Switch list, and unlocking everything. These change what the menus offer, not a match being played. The save comes from the memory card at boot: change it from `save_loaded` ([events](events.md#save_loaded)), and set other default rules from `rules_reset`.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_save_rule(rule)` | read, present | `tgg.save.rule` (view only) | 1.0 | A rule's value in the save, a `TGG_RULE_*`: `TGG_RULE_STOCKS` is the stock count, `TGG_RULE_DAMAGE_RATIO` tenths (10 is 1.0), `TGG_RULE_ITEM_FREQUENCY` -1 for items off and 0 to 4 from very low to very high. -1 for an unknown rule. |
| `tgg_save_set_rule(rule, value)` | write, present, never reaches a match | `tgg.save.set_rule` (view only) | 1.0 | Sets a rule in the save, as the rules screen would. |
| `tgg_save_rule_default(rule)` | read, present | `tgg.save.rule_default` (view only) | 1.0 | A rule's value in a new save: a save whose value is still this one most likely never had it changed. |
| `tgg_save_random_stage(stage)` | read, present | `tgg.save.random_stage` (view only) | 1.0 | Nonzero when the Random Stage Switch list has the stage on: random picks choose among those. |
| `tgg_save_set_random_stage(stage, on)` | write, present, never reaches a match | `tgg.save.set_random_stage` (view only) | 1.0 | Turns a stage on or off in the Random Stage Switch list. |
| `tgg_save_random_stages_untouched()` | read, present | `tgg.save.random_stages_untouched` (view only) | 1.0 | Nonzero while the Random Stage Switch list is a new save's, every stage on. |
| `tgg_save_unlock_all()` | write, present, never reaches a match | `tgg.save.unlock_all` (view only) | 1.0 | Unlocks every character, stage, option and trophy, as the game's debug build does. Nonzero when the save had something still locked. |

## `tgg/events.h`

Named points in the game where it calls into mods ([events](events.md)). A struct argument is passed to read, or to change where its fields say so; each subscriber sees the previous one's change.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_in_match()` | read, sim | `tgg.in_match` | 1.0 | Nonzero from the `match_start` event until the `match_end` event, so while a match scene is running. Use it in `tick` to skip the menus. |

## `tgg/fighter.h`

The handles the API names fighters, players and items by. Each is a small number, compared and stored as it is.

- `tgg_fighter` (fighter; `TGG_NO_FIGHTER` is none): A fighter: player slot * 2 + 1 for the follower of a pair (Nana). The same number on every machine, and safe to keep in TGG_STATE. A handle whose fighter is gone is no fighter: the calls that take one check it.
- `tgg_player` (player; `TGG_NO_PLAYER` is none): A player: its slot, 0 to 5. The same number on every machine, and safe to keep in TGG_STATE.
- `tgg_item` (item; `TGG_NO_ITEM` is none): An item: a number the port gives each item when it appears in a match, counting up from 1 in the order the game makes them. The same on every machine, and safe to keep in TGG_STATE. A handle whose item is gone is no item: the calls that take one check it.

## `tgg/item.h`

Items in a match, by handle: where they are and whose they are. A handle comes from an event (`tgg_damage.item`).

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_item_kind(item)` | read, sim | `item.kind` | 1.0 | The item's kind, the game's own number for it, or -1 for TGG_NO_ITEM. |
| `tgg_item_x(item)` | read, sim | `item.x` | 1.0 | The item's position, x. |
| `tgg_item_y(item)` | read, sim | `item.y` | 1.0 | The item's position, y. |
| `tgg_item_owner(item)` | read, sim | `item.owner` | 1.0 | The fighter holding or that last threw the item, or TGG_NO_FIGHTER. |

## `tgg/random.h`

The game's own random numbers. A roll changes the game (the next roll, and so the match), so it is a sim write: call it from a sim event, the same way on every machine.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_random(n)` | write, sim, from any sim event | `tgg.random` (sim only) | 1.0 | A roll of the game's random numbers: 0 to `n` - 1 (`n` from 1). Rolls back with the match. |
| `tgg_random_float()` | write, sim, from any sim event | `tgg.random_float` (sim only) | 1.0 | A roll of the game's random numbers: at least 0 and below 1. Rolls back with the match. |

## `tgg/pad.h`

The controllers as the simulation reads them, and the game's own thresholds for the stick. For the controllers outside the simulation (menus, screens) see `tgg/input.h`.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_pad_stick_x(port)` | read, sim | `tgg.pad.stick_x` | 1.0 | The control stick of controller `port` (0 to 3) in this frame's input, raw: -128 to 127, as the controller reports it. 0 with no controller. |
| `tgg_pad_stick_y(port)` | read, sim | `tgg.pad.stick_y` | 1.0 | The control stick of controller `port` in this frame's input, raw, up positive. |
| `tgg_pad_cstick_x(port)` | read, sim | `tgg.pad.cstick_x` | 1.0 | The C-stick of controller `port` in this frame's input, raw. |
| `tgg_pad_cstick_y(port)` | read, sim | `tgg.pad.cstick_y` | 1.0 | The C-stick of controller `port` in this frame's input, raw, up positive. |
| `tgg_pad_dash_threshold()` | read, sim | `tgg.pad.dash_threshold` | 1.0 | How far the stick must point, -1 to 1, for a turn to become a dash back. 0 before the game has read its fighter data (PlCo.dat). |
| `tgg_pad_sdi_threshold()` | read, sim | `tgg.pad.sdi_threshold` | 1.0 | How far the stick must point for smash DI. 0 before the game has read its fighter data (PlCo.dat). |
| `tgg_pad_tumble_threshold()` | read, sim | `tgg.pad.tumble_threshold` | 1.0 | How far the stick must point sideways to get out of tumble. 0 before the game has read its fighter data (PlCo.dat). |
| `tgg_pad_spot_dodge_threshold()` | read, sim | `tgg.pad.spot_dodge_threshold` | 1.0 | How far down the stick (or C-stick) must point for a spot dodge (a negative number). 0 before the game has read its fighter data (PlCo.dat). |
| `tgg_pad_roll_frames()` | read, sim | `tgg.pad.roll_frames` | 1.0 | Frames within which a sideways stick counts as a roll rather than a hold. 0 before the game has read its fighter data (PlCo.dat). |

## `tgg/draw.h`

Drawing over the game: rectangles and other shapes, text in the game's own font, and images from the game's files or the mod's own, in `hud_draw` and a screen's draw function. Also the game's sound effects, heard but never part of a match. Drawing and sounds never touch the game's state.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_draw_bounds()` | read, present | `tgg.draw.bounds` (view only) | 1.0 | The part of the screen the player sees, in the game's 640 by 480 coordinates: (0, 0, 640, 480) in a 4:3 window, and wider on both sides in a wider one (x below 0 and past 640). Lay out against it to use a widescreen window's edges; anything kept inside 0 to 640 is seen in every window. |
| `tgg_draw_rect(x, y, w, h, color)` | write, present, never reaches a match | `tgg.draw.rect` (view only) | 1.0 | Fills a rectangle; alpha below 255 blends with what's under it. |
| `tgg_draw_text(x, y, size, color, align, text)` | write, present, never reaches a match | `tgg.draw.text` (view only) | 1.0 | Draws one line of text in the game's font (the one its menus and HUD use). `size` is the line's height in screen units (the menus' text is about 20 to 30); `y` is the line's top. Characters the font has no glyph for are left out. Returns the width drawn. |
| `tgg_draw_text_width(size, text)` | read, present | `tgg.draw.text_width` (view only) | 1.0 | The width `text` takes at `size`, without drawing it. Works anywhere. |
| `tgg_draw_text_fit_end(out, cap, size, width, text)` | read, present | `tgg.draw.text_fit_end` (view only) | 1.0 | Like tgg_draw_text_fit, but keeps the end of `text` and cuts its start (".../Slippi/2026-08"): for paths. |
| `tgg_draw_text_fit(out, cap, size, width, text)` | read, present | `tgg.draw.text_fit` (view only) | 1.0 | Text cut to fit `width`: the longest start of `text` that fits, with "..." when it was cut, written to `out` (`cap` bytes). Works anywhere. |
| `tgg_draw_clip(rect)` | write, present, never reaches a match | `tgg.draw.clip` (view only) | 1.0 | Limits the drawing that follows to a rectangle (a scrolling list, say); NULL draws everywhere again. Set it back to NULL when done: a clip lasts until the frame's drawing ends. |
| `tgg_draw_world_to_screen(x, y, sx, sy)` | read, present | `tgg.draw.world_to_screen` (view only) | 1.0 | Where a point in the stage's world (a fighter's `tgg_fighter_x` and `tgg_fighter_y`) is on the screen, in the coordinates drawing uses: `sx` and `sy` get it, and the result is nonzero when it's inside the camera's view. Outside a match there's no stage camera: both get 0 and the result is 0. |
| `tgg_draw_line(x0, y0, x1, y1, width, color)` | write, present, never reaches a match | `tgg.draw.line` (view only) | 1.0 | Draws a straight line from (x0, y0) to (x1, y1), `width` across. Every shape, rectangles included, counts toward the TGG_DRAW_MAX_SHAPES a mod draws in a frame; past that the rest aren't drawn and the log says so once. |
| `tgg_draw_triangle(x0, y0, x1, y1, x2, y2, color)` | write, present, never reaches a match | `tgg.draw.triangle` (view only) | 1.0 | Fills the triangle with corners (x0, y0), (x1, y1) and (x2, y2). |
| `tgg_draw_polygon(points, count, color)` | write, present, never reaches a match | `tgg.draw.polygon` (view only) | 1.0 | Fills a convex polygon. `points` holds its corners in order as x, y pairs, and `count` says how many corners: 3 to TGG_DRAW_MAX_POINTS. A polygon that isn't convex comes out wrong (it's filled as triangles from the first corner). |
| `tgg_draw_polygon_outline(points, count, width, color)` | write, present, never reaches a match | `tgg.draw.polygon_outline` (view only) | 1.0 | Draws a polygon's outline, `width` across and centered on its edges, the last corner joined back to the first. Any shape works, convex or not. |
| `tgg_draw_rect_outline(x, y, w, h, width, color)` | write, present, never reaches a match | `tgg.draw.rect_outline` (view only) | 1.0 | Draws a rectangle's outline, `width` across, inside the rectangle. |
| `tgg_draw_circle(x, y, radius, color)` | write, present, never reaches a match | `tgg.draw.circle` (view only) | 1.0 | Fills a circle around (x, y). |
| `tgg_draw_circle_outline(x, y, radius, width, color)` | write, present, never reaches a match | `tgg.draw.circle_outline` (view only) | 1.0 | Draws a circle's outline, `width` across and centered on the circle. |
| `tgg_draw_world_line(x0, y0, x1, y1, width, color)` | write, present, never reaches a match | `tgg.draw.world_line` (view only) | 1.0 | Draws a line between two points in the stage's world (like tgg_draw_world_to_screen's), `width` across on the screen. Draws nothing outside a match. |
| `tgg_draw_world_box(x0, y0, x1, y1, width, color)` | write, present, never reaches a match | `tgg.draw.world_box` (view only) | 1.0 | Draws the outline of a box in the stage's world, from corner (x0, y0) to corner (x1, y1) (around a fighter, or the blast zones), `width` across on the screen. Draws nothing outside a match. |
| `tgg_draw_fighter_tint(fighter, color)` | write, present, never reaches a match | `tgg.draw.fighter_tint` (view only) | 1.0 | Tints a fighter's model on the next frame drawn, as the game's hit and invincibility flashes do: `color`'s alpha blends `color`'s RGB over the model (alpha 0 leaves it alone). Does not touch the simulation, so display mods can use it online. Call it from hud_draw or frame while the flash lasts; it clears after the next scene is drawn. |
| `tgg_sound_play(id, volume, pan)` | write, present, never reaches a match | `tgg.sound.play` (view only) | 1.0 | Plays one of the game's sound effects by its number, `id` (bank * 10000 + index, as the game's sound tables count them). You only hear a sound whose bank is loaded: the menu and common sounds anywhere, and in a match the fighters' and the stage's. `volume` goes from 0 to 1 and `pan` from -1 (left) to 1 (right). The sound is only heard, it's never part of the match. Up to 16 play at once, each for 10 seconds at most, and they stop when their bank goes. Call it from hud_draw or a screen's draw function. |
| `tgg_image_stock_icon(character, costume)` | read, present | `tgg.image.stock_icon` (view only) | 1.0 | The stock icon of a fighter in a costume, as the game's HUD shows it: `character` is its content id ("melee/fox") and `costume` its color, 0 to 5. NULL when the game has none. Works anywhere; the first call for an image reads it from the disc. |
| `tgg_image_stage(stage)` | read, present | `tgg.image.stage` (view only) | 1.0 | A stage's icon from the stage select (the picture on its button, 64 by 56), by its content id ("melee/battlefield"), or NULL for a stage the stage select doesn't show. |
| `tgg_image_stage_name(stage)` | read, present | `tgg.image.stage_name` (view only) | 1.0 | A stage's name as the stage select shows it under the grid, as an image (white letters, 224 by 56), by its content id, or NULL. |
| `tgg_image_asset(name)` | read, present | `tgg.image.asset` (view only) | 1.0 | A PNG from the mod's own assets/ folder (`name` is its path inside it, "icons/star.png"), or NULL when it won't load: it's missing, it isn't a PNG, or it's over 1024 pixels on a side. The first call reads it and the port keeps it; the log says why one won't load. Mods can have 256 images and 64 MB of them between them. Call it from the mod's event subscribers or its screen's draw function, where the port knows which mod is asking. |
| `tgg_image_size(image, width, height)` | read, present | `tgg.image.size` (view only) | 1.0 | The image's size in its own pixels. |
| `tgg_draw_image(image, x, y, w, h, tint)` | write, present, never reaches a match | `tgg.draw.image` (view only) | 1.0 | Draws an image stretched over a rectangle, its colors multiplied by `tint` (TGG_RGBA(255, 255, 255, 255) leaves them as they are). NULL draws nothing. |
| `tgg_sound_menu(sound)` | write, present, never reaches a match | `tgg.sound.menu` (view only) | 1.0 | Plays one of the game's menu sounds, as its own menus do: moving the cursor, accepting, going back, or a choice that can't be made. Does nothing while a match is running. |

## `tgg/snapshot.h`

The whole simulation saved and loaded on demand, offline: save states, taking over from a replay, rewinding one.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_snapshot_save()` | read, present | `tgg.snapshot.save` (view only) | 1.0 | Saves the simulation at the next boundary between logic frames (before the next one runs, or on the next displayed frame while paused), from presentation code: `frame`, `advance`, a screen. Returns the snapshot, which holds the state from then on, or NULL (and why in the log) outside a match or during a netplay session. Free it with tgg_snapshot_free. |
| `tgg_snapshot_load(s)` | write, present | `tgg.snapshot.load` (view only) | 1.0 | Loads `s` at the next boundary between logic frames, as tgg_snapshot_save saves: the next logic frame runs from it, and the `snapshot_loaded` event comes. 0, or a TGG_SNAPSHOT_* reason it won't. A snapshot loads only into the match it was saved in. Loading one saved the same frame is fine: the save happens first. |
| `tgg_snapshot_free(s)` | write, present, never reaches a match | `tgg.snapshot.free` (view only) | 1.0 | Frees `s` (NULL does nothing), including one not saved yet. |
| `tgg_snapshot_bytes()` | read, present | `tgg.snapshot.bytes` (view only) | 1.0 | The memory every live snapshot takes together, in bytes. |

## `tgg/control.h`

Running the game: a match or mode at boot, pause, single steps, speed and fast forward, offline.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_boot_match(match)` | write, present, never reaches a match | `tgg.control.boot_match` (view only) | 1.0 | Starts the game straight into a VS match set up as `match` says: its rules and its players (tgg/match.h, as the match_start event hands it). No opening, title or menus; a home with no save makes one without a button press. The game copies `match`, and uses it as given, in place of what the character and stage selects and the saved rules would set. After the match the game goes on to its results and menus as usual. Call it from TGG_INIT; once the game has started it does nothing. If more than one mod calls it, the last call wins, and TGG_BOOT_MATCH set in the environment wins over every mod. The log says which. |
| `tgg_boot_mode(mode)` | write, present, never reaches a match | `tgg.control.boot_mode` (view only) | 1.0 | Starts the game in game mode `mode` (a `TGG_MODE_*`, tgg/mode.h) instead of the opening and the title: `TGG_MODE_MENU` is the main menu, `TGG_MODE_VS` VS mode's character select, `TGG_MODE_TRAINING` Training mode's. The game goes there as it would after Start on the title: the unlock checks run, and a waiting challenger comes first. `TGG_MODE_TITLE` skips only the opening. A home with no save makes one without a button press; a save is loaded as usual. It applies to every boot, a reset's too. Call it from TGG_INIT; once the game has started it does nothing. If more than one mod calls it, the last call wins, and a boot match wins over it. |
| `tgg_pause(paused)` | write, present, never reaches a match | `tgg.control.pause` (view only) | 1.0 | Pauses the simulation (nonzero) or lets it go on (0). While paused, no logic frame runs, so nothing in the game moves, but the game keeps drawing the scene and the frame event keeps running, once per displayed frame. Not the game's own pause: no pause screen, and nothing a replay or a peer could see. |
| `tgg_paused()` | read, present | `tgg.control.paused` (view only) | 1.0 | Nonzero while tgg_pause holds the simulation. |
| `tgg_step(frames)` | write, present, never reaches a match | `tgg.control.step` (view only) | 1.0 | While paused, runs `frames` more logic frames, one per displayed frame, then holds again. Steps add up. Does nothing while not paused. |
| `tgg_set_speed(speed)` | write, present, never reaches a match | `tgg.control.set_speed` (view only) | 1.0 | Runs the game at `speed` times real time, from 1/16 to 4: 0.5 is half speed, 2 twice as fast. Faster than 1 runs several logic frames per displayed frame, as the game does to catch up after a slow frame; slower spaces them out. Sound effects play at their own speed. 1 is the default. |
| `tgg_speed()` | read, present | `tgg.control.speed` (view only) | 1.0 | The speed tgg_set_speed set. |
| `tgg_fast_forward(frames)` | write, present, never reaches a match | `tgg.control.fast_forward` (view only) | 1.0 | Runs the next `frames` logic frames as fast as the machine can, offline: a replay player skipping to minute 6. Each is drawn without being shown, as a re-run is, over as many displayed frames as it takes (about 12 ms of each); `advance` comes before each, `frame` once per displayed frame, and snapshots asked for on the way are taken. Replaces a fast forward under way; 0 stops one. Does nothing during a netplay session, or outside a match. See https://textures.gg/docs/mods/latest/native/game-control#fast-forward |
| `tgg_fast_forwarding()` | read, present | `tgg.control.fast_forwarding` (view only) | 1.0 | The logic frames a fast forward has left to run, 0 for none. |
| `tgg_save_hold(hold)` | write, present, never reaches a match | no | 1.0 | Holds the game's saves to the memory card (`hold` nonzero), or lets them go (0). Holding first finishes a save being written; while any mod holds, a save the game makes waits, and the last hold let go makes it. Holds add up: let go of each one. For a mod that changes the save in memory for a while (a session's unlocks) and puts it back before the game writes it. |
| `tgg_match_start_fresh(fresh)` | write, present, never reaches a match | no | 1.0 | Asks that matches start the same wherever they're played (`fresh` nonzero), or lets go (0). The game carries a little stage state from one match to the next: Princess Peach's Castle's wind and Kongo Jungle's log bridge. While any mod asks, a match starts with them as a freshly booted game has them, as Slippi does. A session (and any match with rollback on) always does. For a mod that records matches or plays them back. Asks add up: let go of each one. |

## `tgg/input.h`

The controllers and keyboard of the person at this machine, outside the simulation: for menus and screens.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_input_controller(port, out)` | read, present | `tgg.input.controller` (view only) | 1.0 | Port `port`'s controller (0 is port 1) this displayed frame. Returns its `connected`; a port with nothing plugged in reads as all zeros. |
| `tgg_menu_input()` | read, present | `tgg.input.menu` (view only) | 1.0 | This displayed frame's menu input from every controller and the keyboard together, as TGG_MENU_* bits. A button counts on the frame it goes down. A direction (the control stick, the D-pad, the arrow keys) counts when it goes down and then repeats while it is held, at the game's own menu pace, so a list scrolls the way the game's menus do. |
| `tgg_key_down(key)` | read, present | `tgg.input.key_down` (view only) | 1.0 | Nonzero while `key` is held, when the game's window has the keyboard. |
| `tgg_key_pressed(key)` | read, present | `tgg.input.key_pressed` (view only) | 1.0 | Nonzero when `key` went down since the last displayed frame. |

## `tgg/menu.h`

Entries in the game's own menus (`TGG_MENU_ADD`, `TGG_MENU_CHANGE`), and the on-screen keyboard.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_menu_back()` | write, present, never reaches a match | `tgg.menu.back` (view only) | 1.0 | From an entry's action in a submenu: goes back to the entry it opened from, as B does (without calling `leave`). |
| `tgg_menu_keyboard(done)` | write, present, never reaches a match | `tgg.menu.keyboard` (view only) | 1.0 | From an entry's action in a submenu: opens the game's own Name Entry keyboard, for up to four characters (a room code). `done` gets what was typed, in ASCII, or NULL when the player backs out, on the next displayed frame; the submenu is back on the entry. 0, or -1 outside a submenu. |
| `tgg_menu_shared(i)` | read, present | `tgg.menu.shared` (view only) | 1.0 | The id of entry `i` (from 0) among the main menu's entries that play online (`shared`, with a screen), in the menu's order: "main/first-to-3". NULL past the last. For a mod that lists the modes there are to play online, such as a match maker. |
| `tgg_menu_label(id)` | read, present | `tgg.menu.label` (view only) | 1.0 | Entry `id`'s label, or NULL when there's no such entry. |
| `tgg_menu_pick(id)` | write, present, never reaches a match | `tgg.menu.pick` (view only) | 1.0 | Picks the main menu's shared entry `id` as if the player had: opens its screen, and on the host of a netplay session, on every game. From presentation code. 0, or -1 when `id` isn't a shared entry with a screen or the screen can't open. |

## `tgg/screen.h`

A mod's own screens (`TGG_SCREEN`): opened from the Mods page or a menu entry, drawn and driven each displayed frame, and matches chosen and started from them.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_screen_open(screen)` | write, present, never reaches a match | `tgg.screen.open` (view only) | 1.0 | Shows `screen` (one a mod declared with TGG_SCREEN) in place of the current one: from the main menu, the Mods page or another screen. The switch happens at the end of the displayed frame. In a session, a shared screen the host opens opens on every game, and the other games can't open one themselves. Returns 0, or -1 when the game isn't on one of those (in a match, say) or it's another game's to open, and nothing happens. |
| `tgg_screen_close()` | write, shared | `tgg.screen.close` | 1.0 | Leaves the shown screen for where the player came from: the Mods page for a screen opened from it, else the main menu. Does nothing when no screen is shown. |
| `tgg_screen_shown()` | read, present | `tgg.screen.shown` (view only), with views | 1.0 | The screen shown now, or NULL (the Mods page is the port's own and reads as NULL). |
| `tgg_screen_play_match(match)` | write, present, never reaches a match | no | 1.0 | From a screen: leaves it for a VS match set up as `match` says (as tgg_boot_match takes one: rules, stage, players), loading its fighters and stage as the character and stage selects would. After the match ends (GAME!, a quit, or tgg_match_finish) the screen is shown again, with no results screen in between, and its `enter` gets from_match nonzero. The port copies `match`. Returns 0, or -1 when no screen is shown. |
| `tgg_match_choose(how, done)` | write, shared | `tgg.match.choose` | 1.0 | From a screen: the players choose a match on the game's own character select, then its stage select unless `how` fixes the stage, and the screen comes back with `done` called once with what they chose (a match to play with tgg_screen_play_match, or to read the fighters from), or NULL if they backed out. In a session every game calls it from the shared screen: each player picks on their own select, as online VS mode does, the host picks the stage, and every game gets the same match. Returns 0, or -1 when no screen is shown. |
| `tgg_match_finish()` | write, present, never reaches a match | `tgg.match.finish` (view only) | 1.0 | Ends the match that's running, as if it had reached its end: the game leaves it at the end of this displayed frame and goes on to what follows (back to the screen that started it, or the results). Call it from presentation code. Returns 0, or -1 when no match is running. |

## `tgg/settings.h`

A mod's settings (`TGG_SETTING_*`), shown on its settings page and saved. Scripts declare theirs in `manifest.json` instead.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_setting_store_(self, var)` | write, present, never reaches a match | no | 1.0 |  |

`TGG_SETTING_BOOL(...)`: a declaration (script: no).

`TGG_SETTING_INT(...)`: a declaration (script: no).

`TGG_SETTING_CHOICE(...)`: a declaration (script: no).

`TGG_SETTING_TEXT(...)`: a declaration (script: no).

## `tgg/files.h`

Files outside the game: folders on this machine, the mod's data folder, and adding or replacing the game's own files.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_dir_list(path, fn, user)` | read, present | no | 1.0 | Calls `fn` for each entry of the folder `path`, in no set order, skipping "." and ".." and names starting with a dot. Returns the number of entries, or -1 when the folder can't be read. `fn` may be NULL, to count them or check that the folder can be read. |
| `tgg_has_suffix(name, suffix)` | read, present | `tgg.files.has_suffix` (view only) | 1.0 | Nonzero when `name` ends with `suffix`, letter case aside (".slp"). |
| `tgg_slippi_folders(out, max)` | read, present | no | 1.0 | The folders Slippi saves replays in by default on this system, most likely first: the Slippi folder in Documents on Windows and macOS, and ~/Slippi then ~/Documents/Slippi on Linux. Writes up to `max` paths to `out` (each valid for the rest of the run) and returns how many; a folder that doesn't exist is still listed, so check it with tgg_dir_list. |
| `tgg_data_dir()` | read, present | no | 1.0 | The port's data folder (saves, settings.json, mods), without a trailing '/'. |
| `tgg_files_add(host_path, like, out, cap)` | write, present, never reaches a match | no | 1.0 | Add the file at `host_path`, anywhere on this machine, to the game's disc as a new file, and write its disc path to `out` (`cap` bytes; 64 is enough): "/added/<16 hex digits>.dat", named by its contents, so adding a file twice gives the same path. Archives convert as a mod's own files do, with the same cache. `like` is the disc file it stands in for ("PlFxOr.dat"), or NULL: a costume, stage, effect or HUD file is compared with that one to find out whether it only changes looks (tgg_file_looks_only). Only from TGG_INIT. Returns 0, or -1 when the file can't be read or doesn't convert (the log says why). Files added this way aren't part of the mod-set id: what they change is decided where the game loads them (the costume_file event). |
| `tgg_costume_add_(self, costume)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_files_replace(disc_path, host_path)` | write, present | no | 1.0 | Load the file at `host_path` in place of the disc's `disc_path`. For the menus and the trophy gallery (`MnSlChr.usd`, `TyMario.dat`), which never affect a match, always. For a stage, effect or HUD file (`GrNBa.dat`, `EfCoData.dat`, `IfAll.usd`), wherever it can't change play: the file is checked against the disc's (tgg_file_looks_only), and one that changes more than looks loads as the disc's while rollback is on, and the log says so. A later call or mod wins, as with `files/`. Only from TGG_INIT. Returns 0, or -1 for another path or a file that can't be read or doesn't convert. |
| `tgg_file_looks_only(disc_path)` | read, present | no | 1.0 | Whether the disc file `disc_path` changes nothing but looks: 1 for the disc's own files, menu and trophy files, costumes whose joint tree matches the disc's, and stage, effect and HUD files from tgg_files_replace that differ from the disc's only in models, textures and colors (see files-and-assets#files-and-netplay in the docs); 0 for anything else the game knows; -1 for a path it doesn't. |

## `tgg/rollback.h`

Rollback: running earlier frames again with corrected input, the frames that are final, and a frame's checksum. Netplay and replay mods drive it; any mod can read which frame is running and which are final.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_rollback_init(frames)` | write, present, never reaches a match | no | 1.0 | Turns rollback on: from the next match on, the port saves the simulation's state before every logic frame of a match and keeps the last `frames` (1 to TGG_ROLLBACK_MAX), so a rollback can go back that far. 0 turns it off from the next match on. A frame is saved by the pages of the game's memory it writes, about 200 (800 KB), in about 0.15 ms. Call it from TGG_INIT, or any time outside a match, such as when a netplay session starts, so matches without it run as they always do. The last call wins. Returns the frames kept. |
| `tgg_frame()` | read, sim | `tgg.frame` | 1.0 | The current match's frame: how many logic frames the match ran before this one, so 0 is its first. In simulation code it's the frame being run, re-runs included; in the advance event (and other presentation code) it's the next frame to run. -1 outside a match, or when rollback is off. It counts every logic frame, the game's own pause included, and is the same on every machine that plays the match. |
| `tgg_rollback(frame)` | write, present | no | 1.0 | Rolls back to `frame`: before the next frame runs, the port restores the state saved before `frame` ran and runs `frame` and every frame after it again, up to the frame before the next one, within the same displayed frame. Each re-run calls pad_read, with tgg_resim() nonzero, where the mod gives the frame its corrected input. Call it from the advance event; if it is called more than once before a frame, the oldest frame wins. Returns 0, or a TGG_ROLLBACK_* value when it can't (and nothing happens). |
| `tgg_rollback_confirm(frame)` | write, present, never reaches a match | no | 1.0 | Says the input of every frame up to `frame` is final: they will never be rolled back. The port can then report on them for good (the replay check compares a frame with the console only once it's final), and holds the end of a match until its last frame is confirmed, since a corrected input could still change how it ends. A mod that turns rollback on confirms frames as it learns their input. Calls with an older frame do nothing. |
| `tgg_frame_final()` | read, present | `tgg.frame_final` (view only) | 1.0 | The newest frame that is final: it and every frame before it will never run again, either confirmed (tgg_rollback_confirm) or older than the frames kept. INT_MAX when rollback isn't on in this match, or outside a match: then every frame is final once it has run. For presentation code that reports on frames for good, such as a mod that writes a replay: call it from the advance event, before the next frame runs. |
| `tgg_frame_checksum(frame, sum)` | read, present | no | 1.0 | The checksum of the simulation after `frame` ran, from its latest run, for two machines to compare: the frame counter, the RNG seed, each fighter's and each item's state, and every TGG_STATE variable (as synctest checks). Sets `*sum` and returns 0 while the port still has it (the last 256 frames), else returns -1. Compare a frame's checksum once it's confirmed: before that, a rollback can still change it. |
| `tgg_frame_checksum_parts(frame, out)` | read, present | no | 1.0 | The parts of the checksum tgg_frame_checksum gives for `frame`. Fills `*out` and returns 0 while the port still has the frame, else returns -1. |

## `tgg/content.h`

Characters, costumes and stages by content id: the game's own ("melee/fox", "melee/battlefield") and those mods add.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_content_character_count()` | read, sim | no | 1.0 |  |
| `tgg_content_character_id(number)` | read, sim | no | 1.0 |  |
| `tgg_content_character_number(id)` | read, sim | no | 1.0 |  |
| `tgg_content_costume(player)` | read, sim | `tgg.content.costume` | 1.0 |  |
| `tgg_content_costume_pick(player, id)` | write, present, never reaches a match | no | 1.0 |  |
| `tgg_content_stage_count()` | read, sim | no | 1.0 |  |
| `tgg_content_stage_id(number)` | read, sim | no | 1.0 |  |
| `tgg_content_stage_number(id)` | read, sim | no | 1.0 |  |
| `tgg_content_stage_name(id)` | read, sim | `tgg.content.stage_name` | 1.0 |  |
| `tgg_content_hash()` | read, present | no | 1.0 |  |
