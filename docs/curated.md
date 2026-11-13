# The curated layer

The game's state under the API's own names: what a fighter is doing, the mode and
scene, the stage, the controllers, the save. These are stable tier
([tiers](tiers.md)): their meaning holds across updates of the game's code. The
page is made from `mods/api/curated.json`, as the headers are.

Each call is a **read** or a **write**, and **sim** (part of the game's
simulation: call it from simulation code, and a write changes the match) or
**present** (what's shown; never changes the match). The build records which sim
writes a mod uses ([package format](package-format.md#manifest)).

## `tgg/action.h`

A fighter's action state, as `tgg_fighter_action` gives it. The common states, which every fighter shares, have names here. A fighter's own states (its specials) are numbered from `TGG_ACTION_FIGHTER_FIRST` up, in that fighter's order.

`TGG_ACTION_*`: The common action states. 342 names, from `TGG_ACTION_DEAD_DOWN`, `TGG_ACTION_DEAD_LEFT`, `TGG_ACTION_DEAD_RIGHT`, `TGG_ACTION_DEAD_UP`, `TGG_ACTION_DEAD_UP_STAR`, `TGG_ACTION_DEAD_UP_STAR_ICE`.

## `tgg/mode.h`

The game mode the game is in: VS, Training, a 1P mode, the menus. `tgg_boot_mode` takes the same numbers.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_mode()` | read, sim | both | 0.9 | The game mode now, a `TGG_MODE_*`. |
| `tgg_pause_screen()` | read, sim | both | 0.9 | Nonzero while a match is on its pause screen. |
| `tgg_mode_single_player()` | read, sim | both | 0.9 | Nonzero in a 1P mode: Classic, Adventure, All-Star, the Stadium modes, Training and the special VS that are played alone. |

`TGG_MODE_*`: The game modes. 45 names, from `TGG_MODE_TITLE`, `TGG_MODE_MENU`, `TGG_MODE_VS`, `TGG_MODE_CLASSIC`, `TGG_MODE_ADVENTURE`, `TGG_MODE_ALL_STAR`.

## `tgg/fighter.h`

What a fighter is doing, by handle ([tiers](tiers.md#fighters)). A handle whose fighter is gone reads as 0 (NULL for a string).

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_fighter_character(fighter)` | read, sim | both | 0.9 | The fighter's character as a content id (`"melee/fox"`). The follower of a pair has the pair's. |
| `tgg_fighter_action(fighter)` | read, sim | both | 0.9 | The action state, a `TGG_ACTION_*` (`tgg/action.h`). |
| `tgg_fighter_action_frame(fighter)` | read, sim | both | 0.9 | The frame of the action state's animation. |
| `tgg_fighter_x(fighter)` | read, sim | both | 0.9 | The position, in stage units. |
| `tgg_fighter_y(fighter)` | read, sim | both | 0.9 | The position, in stage units. |
| `tgg_fighter_facing(fighter)` | read, sim | both | 0.9 | 1 facing right, -1 facing left. |
| `tgg_fighter_grounded(fighter)` | read, sim | both | 0.9 | Nonzero on the ground, 0 in the air. |
| `tgg_fighter_speed_x(fighter)` | read, sim | both | 0.9 | Its own speed in the air: what it moves by from its own actions. |
| `tgg_fighter_speed_y(fighter)` | read, sim | both | 0.9 | Its own vertical speed. |
| `tgg_fighter_knockback_x(fighter)` | read, sim | both | 0.9 | The speed knockback gives it. |
| `tgg_fighter_knockback_y(fighter)` | read, sim | both | 0.9 | The speed knockback gives it. |
| `tgg_fighter_ground_speed(fighter)` | read, sim | both | 0.9 | Its speed along the ground. |
| `tgg_fighter_percent(fighter)` | read, sim | both | 0.9 | Its damage percent. |
| `tgg_fighter_stocks(fighter)` | read, sim | both | 0.9 | Stocks left. |
| `tgg_fighter_shield(fighter)` | read, sim | both | 0.9 | The shield's health. |
| `tgg_fighter_hitlag(fighter)` | read, sim | both | 0.9 | Frames of hitlag left. |
| `tgg_fighter_jumps_used(fighter)` | read, sim | both | 0.9 | Jumps used since it last touched the ground or a ledge, the first jump included. |
| `tgg_fighter_jumps_max(fighter)` | read, sim | both | 0.9 | Jumps it has in all, the first included. |
| `tgg_fighter_cancel_press_age(fighter)` | read, sim | both | 0.9 | Frames since L, R or Z was last pressed (up to 255), as the game counts them for L-canceling: a landing's lag is halved when it's below the window (`tgg_landing` in the fighter_land event). |
| `tgg_fighter_intangible(fighter)` | read, sim | both | 0.9 | Frames left of the intangibility a ledge grab gives. |
| `tgg_fighter_cpu(fighter)` | read, sim | both | 0.9 | Nonzero while a computer player controls it. |
| `tgg_fighter_out_of_play(fighter)` | read, sim | both | 0.9 | Nonzero while it's out of play: KO'd and not back yet, or still entering the stage. |

## `tgg/player.h`

The players of the match being played, by player slot (0 is port 1): who's in it and their HUD. The setup they came from is a `tgg_match`.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_player_kind(port)` | read, sim | both | 0.9 | Who plays slot `port` in the match now: `TGG_PLAYER_HUMAN`, `_CPU`, `_DEMO` or `_NONE` (`tgg/match.h`). |
| `tgg_player_team(port)` | read, sim | both | 0.9 | The player's team in a team match: 0 red, 1 blue, 2 green. |
| `tgg_player_stocks(port)` | read, sim | both | 0.9 | The player's stocks left. |
| `tgg_player_hud_x(port)` | read, present | view | 0.9 | The center of the player's percent on screen, in 640 by 480 screen units; -1 when the player has no HUD. |
| `tgg_player_hud_y(port)` | read, present | view | 0.9 | The bottom of the player's HUD on screen, in 640 by 480 screen units; -1 when the player has no HUD. |

## `tgg/stage.h`

The stage of the match being played: which one, as a content id, and its own starting points.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_stage()` | read, sim | both | 0.9 | The stage being played, as a content id ("melee/battlefield"), or NULL outside a match. |
| `tgg_stage_spawn_x(index)` | read, sim | both | 0.9 | Where the stage's own starting point `index` (0 to 3) is, across; 0 outside a match. |
| `tgg_stage_spawn_y(index)` | read, sim | both | 0.9 | Where the stage's own starting point `index` (0 to 3) is, up; 0 outside a match. |
| `tgg_stage_camera_left()` | read, sim | both | 0.9 | The camera's bounds: how far left it goes, in stage units; 0 outside a match. |
| `tgg_stage_camera_right()` | read, sim | both | 0.9 | How far right the camera goes, in stage units; 0 outside a match. |
| `tgg_stage_camera_top()` | read, sim | both | 0.9 | How high the camera goes, in stage units; 0 outside a match. |
| `tgg_stage_camera_bottom()` | read, sim | both | 0.9 | How low the camera goes, in stage units; 0 outside a match. |

## `tgg/save.h`

The save's settings and unlocks: the VS rules the rules screen starts from, the item switch, the Random Stage Switch list, and unlocking everything. These change what the menus offer, not a match being played. The save comes from the memory card at boot: change it from `save_loaded` ([events](events.md#save_loaded)), and set other default rules from `rules_defaults`.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_save_rule(rule)` | read, present | view | 0.9 | A rule's value in the save, a `TGG_RULE_*`: `TGG_RULE_STOCKS` is the stock count, `TGG_RULE_DAMAGE_RATIO` tenths (10 is 1.0), `TGG_RULE_ITEM_FREQUENCY` -1 for items off and 0 to 4 from very low to very high. -1 for an unknown rule. |
| `tgg_save_set_rule(rule, value)` | write, present, never reaches a match | view | 0.9 | Sets a rule in the save, as the rules screen would. |
| `tgg_save_rule_default(rule)` | read, present | view | 0.9 | A rule's value in a new save: a save whose value is still this one most likely never had it changed. |
| `tgg_save_random_stage(stage)` | read, present | view | 0.9 | Nonzero when the Random Stage Switch list has the stage on: random picks choose among those. |
| `tgg_save_set_random_stage(stage, on)` | write, present, never reaches a match | view | 0.9 | Turns a stage on or off in the Random Stage Switch list. |
| `tgg_save_random_stages_untouched()` | read, present | view | 0.9 | Nonzero while the Random Stage Switch list is a new save's, every stage on. |
| `tgg_save_unlock_all()` | write, present, never reaches a match | view | 0.9 | Unlocks every character, stage, option and trophy, as the game's debug build does. Nonzero when the save had something still locked. |

`TGG_RULE_*`: A rule for `tgg_save_rule` and `tgg_save_set_rule`, with the numbers the game keeps for it. 12 names, from `TGG_RULE_MODE`, `TGG_RULE_TIME_LIMIT`, `TGG_RULE_STOCKS`, `TGG_RULE_HANDICAP`, `TGG_RULE_DAMAGE_RATIO`, `TGG_RULE_RANDOM_STAGE`.

`TGG_RULE_MODE_*`: `TGG_RULE_MODE`'s values. 4 names, from `TGG_RULE_MODE_TIME`, `TGG_RULE_MODE_STOCK`, `TGG_RULE_MODE_COIN`, `TGG_RULE_MODE_BONUS`.

## `tgg/events.h`

Named points in the game where it calls into mods ([events](events.md)). A struct argument is passed to read, or to change where its fields say so; each subscriber sees the previous one's change.

| Event | | Script | What a subscriber may change |
|---|---|---|---|
| `tick` | sim | sim | - |
| `tick_end` | sim | sim | - |
| `frame` | present | view | - |
| `advance` | present | no | `hold` (never reaches a match) |
| `quit` | present | view | - |
| `hud_draw` | present | view | - |
| `css_panel_draw` | present | view | - |
| `state_loaded` | present | view | - |
| `match_setup` | sim | sim | - |
| `match_start` | sim | sim | - |
| `match_end` | sim | sim | - |
| `fighter_spawn` | sim | sim | - |
| `fighter_input` | sim | sim | `stick_x`, `stick_y`, `cstick_x`, `cstick_y` |
| `fighter_update` | sim | sim | - |
| `fighter_turn` | sim | sim | `smash` |
| `fighter_check` | sim | sim | `pass` |
| `fighter_damage` | sim | sim | `amount` |
| `fighter_damaged` | sim | sim | - |
| `fighter_land` | sim | sim | - |
| `player_spawn` | sim | sim | `x`, `y`, `facing` |
| `results_enter` | sim | sim | `skip` |
| `save_loaded` | present | view | - |
| `rules_defaults` | present | view | - |
| `costume_file` | present | no | `file` (never reaches a match) |
| `stage_offered` | present | view | `state` (never reaches a match) |

`TGG_SOURCE_*`: What dealt damage: `tgg_damage`'s `source_kind`. 4 names, from `TGG_SOURCE_NONE`, `TGG_SOURCE_FIGHTER`, `TGG_SOURCE_ITEM`, `TGG_SOURCE_STAGE`.

`TGG_CHECK_*`: Which of the game's checks a fighter_check event is about: `tgg_check`'s `kind`. Each is a yes or no the game decides; a mod may overrule it by changing `pass`, whose meaning depends on the kind. 7 names, from `TGG_CHECK_SDI`, `TGG_CHECK_SHIELD_SDI`, `TGG_CHECK_TUMBLE_FALL`, `TGG_CHECK_SQUAT_RELEASE`, `TGG_CHECK_PLATFORM_DROP`, `TGG_CHECK_OFFSCREEN_DAMAGE`.

`TGG_STAGE_*`: What the stage select does with a stage: `tgg_stage_offered`'s `state`. 3 names, from `TGG_STAGE_ON`, `TGG_STAGE_OFF`, `TGG_STAGE_HIDDEN`.
