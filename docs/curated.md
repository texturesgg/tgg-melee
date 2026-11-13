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
| `tgg_fighter_set_x(fighter, x)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | sim | 0.9 | Moves the fighter to `x`, as if it had moved there itself this frame. |
| `tgg_fighter_set_y(fighter, y)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | sim | 0.9 | Moves the fighter to `y`, as if it had moved there itself this frame. |
| `tgg_fighter_set_speed_x(fighter, speed)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | sim | 0.9 | Sets the fighter's own horizontal speed (not knockback), in units a frame. |
| `tgg_fighter_set_speed_y(fighter, speed)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | sim | 0.9 | Sets the fighter's own vertical speed (not knockback), in units a frame, up positive. |
| `tgg_fighter_set_percent(fighter, percent)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | sim | 0.9 | Sets the fighter's percent, 0 to 999, and the HUD's with it. |
| `tgg_fighter_set_facing(fighter, facing)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | sim | 0.9 | Turns the fighter: 1 faces right, -1 left (the sign is what counts). |
| `tgg_fighter_set_stocks(fighter, stocks)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | sim | 0.9 | Sets the stocks left of the fighter's player, 0 to 99. |
| `tgg_fighter_enter_action(fighter, action)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | sim | 0.9 | Puts the fighter in an action state the way the game itself enters it: `TGG_ACTION_WAIT` on the ground, `TGG_ACTION_FALL` in the air. Returns 0, changing nothing, for any other state, or one that doesn't fit where the fighter is. |
| `tgg_fighter_set_intangible(fighter, frames)` | write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged | sim | 0.9 | Makes the fighter intangible (hits pass through it) for at least `frames` more frames, as respawning does. A longer timer it already has stays. |
| `tgg_fighter_behaves_as(fighter)` | read, sim | both | 0.9 | The content id of the fighter it behaves as: the same as `tgg_fighter_character` for the game's own fighters, the one an added fighter is built on for the others. Compare this, not the character, to check what a fighter can do. |
| `tgg_fighter_controller(fighter)` | read, sim | both | 0.9 | The controller port (0 to 3) the fighter is on, or -1 for none. A fighter the computer plays has one too: `tgg_fighter_cpu` says whether the controller is read. |
| `tgg_fighter_stick_x(fighter)` | read, sim | both | 0.9 | The control stick the fighter acts on this frame, -1 to 1, after `fighter_input`. |
| `tgg_fighter_stick_y(fighter)` | read, sim | both | 0.9 | The control stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`. |
| `tgg_fighter_stick_prev_x(fighter)` | read, sim | both | 0.9 | The control stick the fighter acted on the frame before, -1 to 1. |
| `tgg_fighter_stick_prev_y(fighter)` | read, sim | both | 0.9 | The control stick the fighter acted on the frame before, -1 to 1 (up positive). |
| `tgg_fighter_cstick_x(fighter)` | read, sim | both | 0.9 | The C-stick the fighter acts on this frame, -1 to 1, after `fighter_input`. |
| `tgg_fighter_cstick_y(fighter)` | read, sim | both | 0.9 | The C-stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`. |
| `tgg_fighter_stick_x_age(fighter)` | read, sim | both | 0.9 | Frames since the control stick's x last crossed the smash threshold (0 on the frame it crossed). A move that uses the press sets it to 254. |
| `tgg_fighter_stick_y_age(fighter)` | read, sim | both | 0.9 | Frames since the control stick's y last crossed the smash threshold (0 on the frame it crossed). A move that uses the press sets it to 254. |
| `tgg_fighter_stick_x_age_kept(fighter)` | read, sim | both | 0.9 | Like `tgg_fighter_stick_x_age`, but no move resets it. |
| `tgg_fighter_stick_y_age_kept(fighter)` | read, sim | both | 0.9 | Like `tgg_fighter_stick_y_age`, but no move resets it. |
| `tgg_fighter_on_platform(fighter)` | read, sim | both | 0.9 | Nonzero while the fighter stands on a platform it can drop through. |

## `tgg/player.h`

The players of the match being played, by player slot (0 is port 1): who's in it and their HUD. The setup they came from is a `tgg_match`.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_player_kind(player)` | read, sim | both | 0.9 | Who plays player `player` in the match now: `TGG_PLAYER_HUMAN`, `_CPU`, `_DEMO` or `_NONE` (`tgg/match.h`). |
| `tgg_player_team(player)` | read, sim | both | 0.9 | The player's team in a team match: 0 red, 1 blue, 2 green. |
| `tgg_player_stocks(player)` | read, sim | both | 0.9 | The player's stocks left. |
| `tgg_player_hud_x(player)` | read, present | view | 0.9 | The center of the player's percent on screen, in 640 by 480 screen units; -1 when the player has no HUD. |
| `tgg_player_hud_y(player)` | read, present | view | 0.9 | The bottom of the player's HUD on screen, in 640 by 480 screen units; -1 when the player has no HUD. |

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
| `fighter_turn` | sim | sim | `smash`, `follower_too` |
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

`TGG_CHECK_*`: Which of the game's checks a fighter_check event is about: `tgg_check`'s `kind`. Each is a yes or no the game decides; a mod may overrule it by changing `pass`, whose meaning depends on the kind. 9 names, from `TGG_CHECK_SDI`, `TGG_CHECK_SHIELD_SDI`, `TGG_CHECK_TUMBLE_FALL`, `TGG_CHECK_SQUAT_RELEASE`, `TGG_CHECK_PLATFORM_DROP`, `TGG_CHECK_OFFSCREEN_DAMAGE`.

`TGG_STAGE_*`: What the stage select does with a stage: `tgg_stage_offered`'s `state`. 3 names, from `TGG_STAGE_ON`, `TGG_STAGE_OFF`, `TGG_STAGE_HIDDEN`.

## `tgg/fighter.h`

The handles the API names fighters, players and items by. Each is a small number, compared and stored as it is.

- `tgg_fighter` (fighter; `TGG_NO_FIGHTER` is none): A fighter: player slot * 2 + 1 for the follower of a pair (Nana). The same number on every machine, and safe to keep in TGG_STATE. A handle whose fighter is gone is no fighter: the calls that take one check it.
- `tgg_player` (player; `TGG_NO_PLAYER` is none): A player: its slot, 0 to 5. The same number on every machine, and safe to keep in TGG_STATE.
- `tgg_item` (item; `TGG_NO_ITEM` is none): An item: a number the port gives each item when it appears in a match, counting up from 1 in the order the game makes them. The same on every machine, and safe to keep in TGG_STATE. A handle whose item is gone is no item: the calls that take one check it.

## `tgg/item.h`

Items in a match, by handle: where they are and whose they are. A handle comes from an event (`tgg_damage.item`).

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_item_kind(item)` | read, sim | both | 0.9 | The item's kind, the game's own number for it, or -1 for TGG_NO_ITEM. |
| `tgg_item_x(item)` | read, sim | both | 0.9 | The item's position, x. |
| `tgg_item_y(item)` | read, sim | both | 0.9 | The item's position, y. |
| `tgg_item_owner(item)` | read, sim | both | 0.9 | The fighter holding or that last threw the item, or TGG_NO_FIGHTER. |

## `tgg/random.h`

The game's own random numbers. A roll changes the game (the next roll, and so the match), so it is a sim write: call it from a sim event, the same way on every machine.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_random(n)` | write, sim, from any sim event | sim | 0.9 | A roll of the game's random numbers: 0 to `n` - 1 (`n` from 1). Rolls back with the match. |
| `tgg_random_float()` | write, sim, from any sim event | sim | 0.9 | A roll of the game's random numbers: at least 0 and below 1. Rolls back with the match. |

## `tgg/pad.h`

The controllers as the simulation reads them, and the game's own thresholds for the stick. For the controllers outside the simulation (menus, screens) see `tgg/input.h`.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_pad_stick_x(port)` | read, sim | both | 0.9 | The control stick of controller `port` (0 to 3) in this frame's input, raw: -128 to 127, as the controller reports it. 0 with no controller. |
| `tgg_pad_stick_y(port)` | read, sim | both | 0.9 | The control stick of controller `port` in this frame's input, raw, up positive. |
| `tgg_pad_cstick_x(port)` | read, sim | both | 0.9 | The C-stick of controller `port` in this frame's input, raw. |
| `tgg_pad_cstick_y(port)` | read, sim | both | 0.9 | The C-stick of controller `port` in this frame's input, raw, up positive. |
| `tgg_pad_dash_threshold()` | read, sim | both | 0.9 | How far the stick must point, -1 to 1, for a turn to become a dash back. |
| `tgg_pad_sdi_threshold()` | read, sim | both | 0.9 | How far the stick must point for smash DI. |
| `tgg_pad_tumble_threshold()` | read, sim | both | 0.9 | How far the stick must point sideways to get out of tumble. |
| `tgg_pad_spot_dodge_threshold()` | read, sim | both | 0.9 | How far down the stick (or C-stick) must point for a spot dodge (a negative number). |
| `tgg_pad_roll_frames()` | read, sim | both | 0.9 | Frames within which a sideways stick counts as a roll rather than a hold. |

## `tgg/draw.h`

Drawing over the game: rectangles, text in the game's own font, and images from the game's files, in `hud_draw` and a screen's draw function. Drawing never touches the game's state.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_draw_bounds()` | read, present | view | 0.9 | A color, 0 to 255 per channel; alpha 255 is opaque. GXColor's layout. */ typedef struct tgg_color { uint8_t r, g, b, a; } tgg_color; #define TGG_RGBA(r, g, b, a) ((tgg_color) { (uint8_t) (r), (uint8_t) (g), (uint8_t) (b), (uint8_t) (a) }) /** A rectangle in screen coordinates. */ typedef struct tgg_rect { float x, y, w, h; } tgg_rect; /** Where text goes relative to its x. */ enum { TGG_ALIGN_LEFT = 0, TGG_ALIGN_CENTER = 1, TGG_ALIGN_RIGHT = 2, }; /** The part of the screen the player sees, in the game's 640 by 480 coordinates: (0, 0, 640, 480) in a 4:3 window, and wider on both sides in a wider one (x below 0 and past 640). Lay out against it to use a widescreen window's edges; anything kept inside 0 to 640 is seen in every window. |
| `tgg_draw_rect(x, y, w, h, color)` | write, present, never reaches a match | view | 0.9 | Fills a rectangle; alpha below 255 blends with what's under it. |
| `tgg_draw_text(x, y, size, color, align, text)` | write, present, never reaches a match | view | 0.9 | Draws one line of text in the game's font (the one its menus and HUD use). `size` is the line's height in screen units (the menus' text is about 20 to 30); `y` is the line's top. Characters the font has no glyph for are left out. Returns the width drawn. |
| `tgg_text_width(size, text)` | read, present | view | 0.9 | The width `text` takes at `size`, without drawing it. Works anywhere. |
| `tgg_text_fit_end(out, cap, size, width, text)` | read, present | view | 0.9 | Like tgg_text_fit, but keeps the end of `text` and cuts its start (".../Slippi/2026-08"): for paths. |
| `tgg_text_fit(out, cap, size, width, text)` | read, present | view | 0.9 | Text cut to fit `width`: the longest start of `text` that fits, with "..." when it was cut, written to `out` (`cap` bytes). Works anywhere. |
| `tgg_draw_clip(rect)` | write, present, never reaches a match | view | 0.9 | Limits the drawing that follows to a rectangle (a scrolling list, say); NULL draws everywhere again. Set it back to NULL when done: a clip lasts until the frame's drawing ends. |
| `tgg_image_stock_icon(character, costume)` | read, present | view | 0.9 | An image from the game's files, which the port loads and keeps. */ typedef struct tgg_image tgg_image; /** The stock icon of a fighter in a costume, as the game's HUD shows it: `character` is its content id ("melee/fox") and `costume` its color, 0 to 5. NULL when the game has none. Works anywhere; the first call for an image reads it from the disc. |
| `tgg_image_stage(stage)` | read, present | view | 0.9 | A stage's icon from the stage select (the picture on its button, 64 by 56), by its content id ("melee/battlefield"), or NULL for a stage the stage select doesn't show. |
| `tgg_image_stage_name(stage)` | read, present | view | 0.9 | A stage's name as the stage select shows it under the grid, as an image (white letters, 224 by 56), by its content id, or NULL. |
| `tgg_image_size(image, width, height)` | read, present | view | 0.9 | The image's size in its own pixels. |
| `tgg_draw_image(image, x, y, w, h, tint)` | write, present, never reaches a match | view | 0.9 | Draws an image stretched over a rectangle, its colors multiplied by `tint` (TGG_RGBA(255, 255, 255, 255) leaves them as they are). NULL draws nothing. |

`TGG_ALIGN_*`: 3 names, from `TGG_ALIGN_LEFT`, `TGG_ALIGN_CENTER`, `TGG_ALIGN_RIGHT` (script: view).

## `tgg/snapshot.h`

The whole simulation saved and loaded on demand, offline: save states, taking over from a replay, rewinding one.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_snapshot_save()` | read, present | view | 0.9 | Why tgg_snapshot_load refused. */ enum { TGG_SNAPSHOT_OK = 0, /** A netplay session is on. */ TGG_SNAPSHOT_ONLINE = 1, /** The snapshot is of another match, or no match is on. */ TGG_SNAPSHOT_OTHER_MATCH = 2, /** NULL, or a snapshot that couldn't be saved. */ TGG_SNAPSHOT_INVALID = 3, }; /** Saves the simulation at the next boundary between logic frames (before the next one runs, or on the next displayed frame while paused), from presentation code: `frame`, `advance`, a screen. Returns the snapshot, which holds the state from then on, or NULL (and why in the log) outside a match or during a netplay session. Free it with tgg_snapshot_free. |
| `tgg_snapshot_load(s)` | write, present | view | 0.9 | Loads `s` at the next boundary between logic frames, as tgg_snapshot_save saves: the next logic frame runs from it, and the `state_loaded` event comes. 0, or a TGG_SNAPSHOT_* reason it won't. A snapshot loads only into the match it was saved in. Loading one saved the same frame is fine: the save happens first. |
| `tgg_snapshot_free(s)` | write, present, never reaches a match | view | 0.9 | Frees `s` (NULL does nothing), including one not saved yet. |
| `tgg_snapshot_bytes()` | read, present | view | 0.9 | The memory every live snapshot takes together, in bytes. |

`TGG_SNAPSHOT_*`: 4 names, from `TGG_SNAPSHOT_OK`, `TGG_SNAPSHOT_ONLINE`, `TGG_SNAPSHOT_OTHER_MATCH`, `TGG_SNAPSHOT_INVALID` (script: view).

## `tgg/control.h`

Running the game: a match or mode at boot, pause, single steps, speed and fast forward, offline.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_boot_match(match)` | write, present, never reaches a match | view | 0.9 | Starts the game straight into a VS match set up as `match` says: its rules and its players (tgg/match.h, as the match_start event hands it). No opening, title or menus; a home with no save makes one without a button press. The game copies `match`, and uses it as given, in place of what the character and stage selects and the saved rules would set. After the match the game goes on to its results and menus as usual. Call it from TGG_INIT; once the game has started it does nothing. If more than one mod calls it, the last call wins, and TGG_BOOT_MATCH set in the environment wins over every mod. The log says which. |
| `tgg_boot_mode(mode)` | write, present, never reaches a match | view | 0.9 | Starts the game in game mode `mode` (a GameModeKind, melee/gm/forward.h) instead of the opening and the title: GM_MENU is the main menu, GM_VS VS mode's character select, GM_TRAINING Training mode's. The game goes there as it would after Start on the title: the unlock checks run, and a waiting challenger comes first. GM_TITLE skips only the opening. A home with no save makes one without a button press; a save is loaded as usual. It applies to every boot, a reset's too. Call it from TGG_INIT; once the game has started it does nothing. If more than one mod calls it, the last call wins, and a boot match wins over it. |
| `tgg_pause(paused)` | write, present, never reaches a match | view | 0.9 | Pauses the simulation (nonzero) or lets it go on (0). While paused, no logic frame runs, so nothing in the game moves, but the game keeps drawing the scene and the frame event keeps running, once per displayed frame. Not the game's own pause: no pause screen, and nothing a replay or a peer could see. |
| `tgg_paused()` | read, present | view | 0.9 | Nonzero while tgg_pause holds the simulation. |
| `tgg_step(frames)` | write, present, never reaches a match | view | 0.9 | While paused, runs `frames` more logic frames, one per displayed frame, then holds again. Steps add up. Does nothing while not paused. |
| `tgg_set_speed(speed)` | write, present, never reaches a match | view | 0.9 | Runs the game at `speed` times real time, from 1/16 to 4: 0.5 is half speed, 2 twice as fast. Faster than 1 runs several logic frames per displayed frame, as the game does to catch up after a slow frame; slower spaces them out. Sound effects play at their own speed. 1 is the default. |
| `tgg_speed()` | read, present | view | 0.9 | The speed tgg_set_speed set. |
| `tgg_fast_forward(frames)` | write, present, never reaches a match | view | 0.9 | Runs the next `frames` logic frames as fast as the machine can, offline: a replay player skipping to minute 6. Each is drawn without being shown, as a re-run is, over as many displayed frames as it takes (about 12 ms of each); `advance` comes before each, `frame` once per displayed frame, and snapshots asked for on the way are taken. Replaces a fast forward under way; 0 stops one. Does nothing during a netplay session, or outside a match. See https://textures.gg/docs/mods/latest/game-control#fast-forward |
| `tgg_fast_forwarding()` | read, present | view | 0.9 | The logic frames a fast forward has left to run, 0 for none. |
| `tgg_save_hold(hold)` | write, present, never reaches a match | no | 0.9 | Holds the game's saves to the memory card (`hold` nonzero), or lets them go (0). Holding first finishes a save being written; while any mod holds, a save the game makes waits, and the last hold let go makes it. Holds add up: let go of each one. For a mod that changes the save in memory for a while (a session's unlocks) and puts it back before the game writes it. |

## `tgg/input.h`

The controllers and keyboard of the person at this machine, outside the simulation: for menus and screens.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_viewer_pad_read(port, out)` | read, present | view | 0.9 | A controller's buttons, as PADStatus has them (dolphin/pad.h). */ enum { TGG_BUTTON_LEFT = 0x0001, TGG_BUTTON_RIGHT = 0x0002, TGG_BUTTON_DOWN = 0x0004, TGG_BUTTON_UP = 0x0008, TGG_BUTTON_Z = 0x0010, TGG_BUTTON_R = 0x0020, TGG_BUTTON_L = 0x0040, TGG_BUTTON_A = 0x0100, TGG_BUTTON_B = 0x0200, TGG_BUTTON_X = 0x0400, TGG_BUTTON_Y = 0x0800, TGG_BUTTON_START = 0x1000, }; /** One of the viewer's controllers this displayed frame. */ typedef struct tgg_viewer_pad { /** Nonzero when a controller is plugged into the port. */ int connected; /** TGG_BUTTON_* held now, went down since the last displayed frame, and came up since then. */ uint32_t held, pressed, released; /** The control stick and C-stick, -1 to 1 on each axis, up positive. */ float stick_x, stick_y, cstick_x, cstick_y; /** The analog triggers, 0 to 1. */ float trigger_l, trigger_r; } tgg_viewer_pad; /** Port `port`'s controller (0 is port 1) this displayed frame. Returns its `connected`; a port with nothing plugged in reads as all zeros. |
| `tgg_menu_input()` | read, present | view | 0.9 | What a menu acts on, as tgg_menu_input reports it. */ enum { TGG_MENU_UP = 0x0001, TGG_MENU_DOWN = 0x0002, TGG_MENU_LEFT = 0x0004, TGG_MENU_RIGHT = 0x0008, /** A, or Enter */ TGG_MENU_ACCEPT = 0x0010, /** B, or Escape or Backspace */ TGG_MENU_BACK = 0x0020, /** X, Y, Z and the L and R buttons: a menu's other actions */ TGG_MENU_X = 0x0040, TGG_MENU_Y = 0x0080, TGG_MENU_Z = 0x0100, TGG_MENU_L = 0x0200, TGG_MENU_R = 0x0400, /** Start, or the space bar */ TGG_MENU_START = 0x0800, }; /** This displayed frame's menu input from every controller and the keyboard together, as TGG_MENU_* bits. A button counts on the frame it goes down. A direction (the control stick, the D-pad, the arrow keys) counts when it goes down and then repeats while it is held, at the game's own menu pace, so a list scrolls the way the game's menus do. |
| `tgg_key_down(key)` | read, present | view | 0.9 | Keys, by their USB HID usage ids (as SDL's scancodes number them): where the key is, whatever the keyboard layout prints on it. */ enum { TGG_KEY_A = 4, /* through TGG_KEY_A + 25 for Z */ TGG_KEY_1 = 30, /* through TGG_KEY_1 + 8 for 9 */ TGG_KEY_0 = 39, TGG_KEY_RETURN = 40, TGG_KEY_ESCAPE = 41, TGG_KEY_BACKSPACE = 42, TGG_KEY_TAB = 43, TGG_KEY_SPACE = 44, TGG_KEY_MINUS = 45, TGG_KEY_EQUALS = 46, TGG_KEY_COMMA = 54, TGG_KEY_PERIOD = 55, TGG_KEY_SLASH = 56, TGG_KEY_F1 = 58, /* through TGG_KEY_F1 + 11 for F12 */ TGG_KEY_HOME = 74, TGG_KEY_PAGEUP = 75, TGG_KEY_DELETE = 76, TGG_KEY_END = 77, TGG_KEY_PAGEDOWN = 78, TGG_KEY_RIGHT = 79, TGG_KEY_LEFT = 80, TGG_KEY_DOWN = 81, TGG_KEY_UP = 82, TGG_KEY_LCTRL = 224, TGG_KEY_LSHIFT = 225, TGG_KEY_LALT = 226, TGG_KEY_RCTRL = 228, TGG_KEY_RSHIFT = 229, TGG_KEY_RALT = 230, }; /** Nonzero while `key` is held, when the game's window has the keyboard. |
| `tgg_key_pressed(key)` | read, present | view | 0.9 | Nonzero when `key` went down since the last displayed frame. |

`TGG_BUTTON_*`: 12 names, from `TGG_BUTTON_LEFT`, `TGG_BUTTON_RIGHT`, `TGG_BUTTON_DOWN`, `TGG_BUTTON_UP`, `TGG_BUTTON_Z`, `TGG_BUTTON_R` (script: view).

`TGG_MENU_*`: 12 names, from `TGG_MENU_UP`, `TGG_MENU_DOWN`, `TGG_MENU_LEFT`, `TGG_MENU_RIGHT`, `TGG_MENU_ACCEPT`, `TGG_MENU_BACK` (script: view).

`TGG_KEY_*`: 29 names, from `TGG_KEY_A`, `TGG_KEY_1`, `TGG_KEY_0`, `TGG_KEY_RETURN`, `TGG_KEY_ESCAPE`, `TGG_KEY_BACKSPACE` (script: view).

## `tgg/menu.h`

Entries in the game's own menus (`TGG_MENU_ADD`, `TGG_MENU_CHANGE`), and the on-screen keyboard.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_menu_back()` | write, present, never reaches a match | view | 0.9 | From an entry's action in a submenu: goes back to the entry it opened from, as B does (without calling `leave`). |
| `tgg_menu_keyboard(done)` | write, present, never reaches a match | view | 0.9 | From an entry's action in a submenu: opens the game's own Name Entry keyboard, for up to four characters (a room code). `done` gets what was typed, in ASCII, or NULL when the player backs out, on the next displayed frame; the submenu is back on the entry. 0, or -1 outside a submenu. |

`TGG_MENU_ADD(...)`: a declaration (script: view).

`TGG_MENU_CHANGE(...)`: a declaration (script: view).

## `tgg/screen.h`

A mod's own screens (`TGG_SCREEN`): opened from the Mods page or a menu entry, drawn and driven each displayed frame, and matches chosen and started from them.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_screen_open(screen)` | write, present, never reaches a match | view | 0.9 | Shows `screen` (one a mod declared with TGG_SCREEN) in place of the current one: from the main menu, the Mods page or another screen. The switch happens at the end of the displayed frame. Returns 0, or -1 when the game isn't on one of those (in a match, say) and nothing happens. |
| `tgg_screen_close()` | write, present, never reaches a match | view | 0.9 | Leaves the shown screen for where the player came from: the Mods page for a screen opened from it, else the main menu. Does nothing when no screen is shown. |
| `tgg_screen_shown()` | read, present | view | 0.9 | The screen shown now, or NULL (the Mods page is the port's own and reads as NULL). |
| `tgg_screen_at(index, id)` | read, present | view | 0.9 | Declared screen `index`, in load order, or NULL past the last. `id` (may be NULL) gets its full id, "<mod id>/<screen id>", the same on every game with the mod: a lobby lists the shared ones (tgg_screen.shared) to offer them, and the games in a session open the one picked by its id. |
| `tgg_screen_play_match(match)` | write, present, never reaches a match | view | 0.9 | From a screen: leaves it for a VS match set up as `match` says (as tgg_boot_match takes one: rules, stage, players), loading its fighters and stage as the character and stage selects would. After the match ends (GAME!, a quit, or tgg_end_match) the screen is shown again, with no results screen in between, and its `enter` gets from_match nonzero. The port copies `match`. Returns 0, or -1 when no screen is shown. |
| `tgg_choose_match(how, done)` | write, present, never reaches a match | view | 0.9 | How tgg_choose_match chooses. */ typedef struct tgg_choose_how { /** The rules, and the picks the character select starts from; NULL for VS mode's own (the saved rules and the last picks). */ const tgg_match* start; /** The stage every match plays on, as a content id ("melee/final-destination"), with no stage select; NULL for the players to pick one on the stage select. */ const char* stage; } tgg_choose_how; /** From a screen: the players choose a match on the game's own character select, then its stage select unless `how` fixes the stage, and the screen comes back with `done` called once with what they chose (a match to play with tgg_screen_play_match, or to read the fighters from), or NULL if they backed out. In a session every game calls it from the shared screen: each player picks on their own select, as online VS mode does, the host picks the stage, and every game gets the same match. Returns 0, or -1 when no screen is shown. |
| `tgg_end_match()` | write, present, never reaches a match | view | 0.9 | Ends the match that's running, as if it had reached its end: the game leaves it at the end of this displayed frame and goes on to what follows (back to the screen that started it, or the results). Call it from presentation code. Returns 0, or -1 when no match is running. |
| `tgg_menu_sound(sound)` | write, present, never reaches a match | view | 0.9 | The game's menu sounds, for tgg_menu_sound. */ enum { TGG_SOUND_BACK = 0, TGG_SOUND_ACCEPT = 1, TGG_SOUND_MOVE = 2, TGG_SOUND_ERROR = 3, }; /** Plays one of the game's menu sounds, as its own menus do: moving the cursor, accepting, going back, or a choice that can't be made. Does nothing while a match is running. |

`TGG_SCREEN(...)`: a declaration (script: view).

`TGG_SOUND_*`: 4 names, from `TGG_SOUND_BACK`, `TGG_SOUND_ACCEPT`, `TGG_SOUND_MOVE`, `TGG_SOUND_ERROR` (script: view).

## `tgg/settings.h`

A mod's settings (`TGG_SETTING_*`), shown on its settings page and saved. Scripts declare theirs in `manifest.json` instead.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_setting_store_(self, var)` | write, present, never reaches a match | no | 0.9 |  |

`TGG_SETTING_BOOL(...)`: a declaration (script: no).

`TGG_SETTING_INT(...)`: a declaration (script: no).

`TGG_SETTING_CHOICE(...)`: a declaration (script: no).

`TGG_SETTING_TEXT(...)`: a declaration (script: no).

## `tgg/files.h`

Files outside the game: folders on this machine, the mod's data folder, and adding or replacing the game's own files.

Written by hand; the table describes it, and its comments are the docs.

| Call | | Script | Since | |
|---|---|---|---|---|
| `tgg_dir_list(path, fn, user)` | read, present | no | 0.9 | One entry of a folder, as tgg_dir_list hands it over. */ typedef struct tgg_dir_entry { /** Its name in the folder, without the folder. */ const char* name; /** Nonzero for a folder. */ int is_dir; /** Its size in bytes (0 for a folder). */ uint64_t size; /** When it was last changed, in seconds since 1970 (UTC). */ int64_t mtime; } tgg_dir_entry; /** Calls `fn` for each entry of the folder `path`, in no set order, skipping "." and ".." and names starting with a dot. Returns the number of entries, or -1 when the folder can't be read. `fn` may be NULL, to count them or check that the folder can be read. |
| `tgg_has_suffix(name, suffix)` | read, present | view | 0.9 | Nonzero when `name` ends with `suffix`, letter case aside (".slp"). |
| `tgg_slippi_folders(out, max)` | read, present | no | 0.9 | The folders Slippi saves replays in by default on this system, most likely first: the Slippi folder in Documents on Windows and macOS, and ~/Slippi then ~/Documents/Slippi on Linux. Writes up to `max` paths to `out` (each valid for the rest of the run) and returns how many; a folder that doesn't exist is still listed, so check it with tgg_dir_list. |
| `tgg_data_dir()` | read, present | no | 0.9 | The port's data folder (saves, settings.json, mods), without a trailing '/'. |
| `tgg_files_add(host_path, like, out, cap)` | write, present, never reaches a match | no | 0.9 | Add the file at `host_path`, anywhere on this machine, to the game's disc as a new file, and write its disc path to `out` (`cap` bytes; 64 is enough): "/added/<16 hex digits>.dat", named by its contents, so adding a file twice gives the same path. Archives convert as a mod's own files do, with the same cache. `like` is the disc file it stands in for ("PlFxOr.dat"), or NULL: a costume is compared with that one to find out whether it only changes looks (tgg_file_looks_only). Only from TGG_INIT. Returns 0, or -1 when the file can't be read or doesn't convert (the log says why). Files added this way aren't part of the mod-set id: what they change is decided where the game loads them (the costume_file event). |
| `tgg_costume_add_(self, costume)` | write, present, never reaches a match | no | 0.9 |  |
| `tgg_files_replace(disc_path, host_path)` | write, present | no | 0.9 | Serve the file at `host_path` in place of the disc's `disc_path`, for the files that never affect a match: the menus and the trophy gallery (`MnSlChr.usd`, `TyMario.dat`). A later call or mod wins, as with `files/`. Only from TGG_INIT. Returns 0, or -1 for another path or a file that can't be read or doesn't convert. |
| `tgg_file_looks_only(disc_path)` | read, present | no | 0.9 | Whether the disc file `disc_path` changes nothing but looks: 1 for the disc's own files, menu and trophy files, and costumes whose joint tree matches the disc's (see files-and-assets#files-and-netplay in the docs); 0 for anything else the game knows; -1 for a path it doesn't. |
