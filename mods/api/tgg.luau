--!strict
-- Written by mods/api/gen.py from mods/api/curated.json: edit the table.
-- What scripts get as tgg, for the editor: `local tgg = require("@tgg")` with this file
-- as the @tgg alias in .luaurc. The port gives the same require its real table.

--- A color: 0 to 255 a channel; `a` is 255 (opaque) when left out.
export type Color = { r: number, g: number, b: number, a: number? }

--- A rectangle in the 640 by 480 screen.
export type Rect = { x: number, y: number, w: number, h: number }

--- An image from the game's files, from tgg.draw.image_*.
export type Image = typeof(newproxy())

--- A saved moment of the match, from tgg.snapshot.save: kept until tgg.snapshot.free, or until
--- nothing refers to it.
export type Snapshot = typeof(newproxy())

--- A controller at this machine, outside the simulation (tgg.input.controller): its buttons as
--- tgg.button bits held now, pressed and released since the last shown frame, its sticks -1 to 1
--- (up positive) and triggers 0 to 1.
export type Controller = { held: number, pressed: number, released: number, stick_x: number, stick_y: number, cstick_x: number, cstick_y: number, trigger_l: number, trigger_r: number }

--- A screen tgg.screen.add made.
export type Screen = typeof(newproxy())

--- A screen's description for tgg.screen.add: its row on the Mods page (none keeps it off), and
--- what runs while it's shown. `enter` gets true when it's back after a match it started; `frame`
--- runs each shown frame, `draw` in hud_draw, `leave` when it stops being shown.
export type ScreenSpec = { title: string?, enter: ((from_match: boolean) -> ())?, frame: (() -> ())?, draw: (() -> ())?, leave: (() -> ())? }

--- A menu entry for tgg.menu.add and tgg.menu.change: its label (about 16 characters fit), the line
--- under the menu while it's selected (or `describe`, worked out each frame), the entry it comes
--- after, and what A does: open a screen, call `action`, or open the submenu named `submenu`.
--- `picture` is the game's entry whose picture shows beside it.
export type MenuEntry = { label: string?, description: string?, after: string?, hidden: boolean?, screen: Screen?, action: (() -> ())?, submenu: string?, describe: (() -> string)?, leave: (() -> ())?, picture: string? }

--- A match's setup as scripts hold it: a plain table, so it can be kept in `state`, read in the
--- view file and sent to another game. Make one with tgg.match.new(), which gives the game's own
--- defaults (never the save's rules), and change its fields. A field left out keeps its default.
--- Characters and stages are content ids.
export type Match = {
	--- The stage, as a content id ("melee/battlefield"); nil for none chosen yet.
	stage: string?,
	--- The stocks each player starts with, 1 to 99, or 0 for a time match.
	stocks: number,
	--- The time limit in seconds, 0 to 5999; 0 is no limit.
	time: number,
	--- True for a team match.
	teams: boolean,
	--- How often items appear: -1 off, 0 to 4 very low to very high.
	items: number,
	--- The damage ratio, 0.5 to 2; 1 is the usual.
	damage_ratio: number,
	--- True when team members can hit each other.
	friendly_fire: boolean,
	--- What a self-destruct costs a player's score: 0, -1 or -2.
	self_destruct: number,
	--- True when players can pause.
	pause: boolean,
	--- The six player slots, port 1 first. A slot left out is empty. Online, the session's first game
	--- plays the first human slot, the second game the second, and so on.
	players: { MatchPlayer },
	--- The rest of the setup, which the fields above don't name (handicaps, the item list and the
	--- like), so a match read and played again stays the same. Leave it as it is. It's only kept
	--- within one run of the game: a match saved to a file and read back later starts from the
	--- defaults for these.
	rest: string?,
}

--- A player slot in a `Match`.
export type MatchPlayer = {
	--- Who plays it: tgg.player.HUMAN, CPU, DEMO or NONE (empty).
	kind: number,
	--- The character, as a content id ("melee/fox"); nil when the slot has none.
	character: string?,
	--- The costume, 0 the character's default.
	costume: number,
	--- The team in a team match: 0 red, 1 blue, 2 green.
	team: number,
	--- A computer player's level, 1 to 9. 0 gives a computer player level 9.
	cpu_level: number,
	--- Online, the 0-based session side that plays this human slot (0 is the host). Nil leaves default
	--- sequential assignment.
	side: number?,
}

--- How tgg.match.choose chooses: `start` the rules and the picks the character select starts from
--- (nil for VS mode's own), `stage` a stage every match plays on, with no stage select (nil for the
--- players to pick).
export type ChooseHow = { start: Match?, stage: string? }

--- A fighter: player slot * 2 + 1 for the follower of a pair (Nana). The same number on every
--- machine, and safe to keep in state. A handle whose fighter is gone is no fighter: the calls that
--- take one check it.
export type Fighter = {
	--- The handle's number, as C has it (0 to 11).
	number: number,
	--- The fighter's player slot (0 to 5), or -1 for `nil`. (read; sim; since 1.0)
	port: number,
	--- True for the follower of a pair (Nana). (read; sim; since 1.0)
	follower: boolean,
	--- The fighter's character as a content id (`"melee/fox"`). The follower of a pair has the pair's.
	--- (read; sim; since 1.0)
	character: string?,
	--- The action state, a `tgg.action.*`. (read; sim; since 1.0)
	action: number,
	--- The frame of the action state's animation. (read; sim; since 1.0)
	action_frame: number,
	--- The position, in stage units. (read; sim; since 1.0)
	x: number,
	--- The position, in stage units. (read; sim; since 1.0)
	y: number,
	--- 1 facing right, -1 facing left. (read; sim; since 1.0)
	facing: number,
	--- True on the ground, 0 in the air. (read; sim; since 1.0)
	grounded: boolean,
	--- Its own speed in the air: what it moves by from its own actions. (read; sim; since 1.0)
	speed_x: number,
	--- Its own vertical speed. (read; sim; since 1.0)
	speed_y: number,
	--- The speed knockback gives it. (read; sim; since 1.0)
	knockback_x: number,
	--- The speed knockback gives it. (read; sim; since 1.0)
	knockback_y: number,
	--- Its speed along the ground. (read; sim; since 1.0)
	ground_speed: number,
	--- Its damage percent. (read; sim; since 1.0)
	percent: number,
	--- Stocks left. (read; sim; since 1.0)
	stocks: number,
	--- The shield's health. (read; sim; since 1.0)
	shield: number,
	--- Frames of hitlag left. (read; sim; since 1.0)
	hitlag: number,
	--- Jumps used since it last touched the ground or a ledge, the first jump included. (read; sim;
	--- since 1.0)
	jumps_used: number,
	--- Jumps it has in all, the first included. (read; sim; since 1.0)
	jumps_max: number,
	--- Frames since L, R or Z was last pressed (up to 255), as the game counts them for L-canceling: a
	--- landing's lag is halved when it's below the window (`tgg_landing` in the fighter_land event).
	--- (read; sim; since 1.0)
	cancel_press_age: number,
	--- Frames left of the intangibility a ledge grab gives. (read; sim; since 1.0)
	intangible: number,
	--- True while a computer player controls it. (read; sim; since 1.0)
	cpu: boolean,
	--- True while it's out of play: KO'd and not back yet, or still entering the stage. (read; sim;
	--- since 1.0)
	out_of_play: boolean,
	--- Moves the fighter to `x`, as if it had moved there itself this frame. Held to -10000 to 10000.
	--- (write; sim; changes a match; from tick, fighter_spawn, fighter_update, fighter_damaged;
	--- sim.luau only; since 1.0)
	set_x: (self: Fighter, x: number) -> (),
	--- Moves the fighter to `y`, as if it had moved there itself this frame. Held to -10000 to 10000.
	--- (write; sim; changes a match; from tick, fighter_spawn, fighter_update, fighter_damaged;
	--- sim.luau only; since 1.0)
	set_y: (self: Fighter, y: number) -> (),
	--- Sets the fighter's own horizontal speed (not knockback), in units a frame, held to -1000 to
	--- 1000. (write; sim; changes a match; from tick, fighter_spawn, fighter_update, fighter_damaged;
	--- sim.luau only; since 1.0)
	set_speed_x: (self: Fighter, speed: number) -> (),
	--- Sets the fighter's own vertical speed (not knockback), in units a frame, up positive, held to
	--- -1000 to 1000. (write; sim; changes a match; from tick, fighter_spawn, fighter_update,
	--- fighter_damaged; sim.luau only; since 1.0)
	set_speed_y: (self: Fighter, speed: number) -> (),
	--- Sets the fighter's percent, 0 to 999, and the HUD's with it. (write; sim; changes a match; from
	--- tick, fighter_spawn, fighter_update, fighter_damaged; sim.luau only; since 1.0)
	set_percent: (self: Fighter, percent: number) -> (),
	--- Turns the fighter: 1 faces right, -1 left (the sign is what counts). (write; sim; changes a
	--- match; from tick, fighter_spawn, fighter_update, fighter_damaged; sim.luau only; since 1.0)
	set_facing: (self: Fighter, facing: number) -> (),
	--- Sets the stocks left of the fighter's player, 0 to 99. (write; sim; changes a match; from tick,
	--- fighter_spawn, fighter_update, fighter_damaged; sim.luau only; since 1.0)
	set_stocks: (self: Fighter, stocks: number) -> (),
	--- Puts the fighter in an action state the way the game itself enters it: `tgg.action.WAIT` on the
	--- ground, `tgg.action.FALL` in the air. Returns 0, changing nothing, for any other state, or one
	--- that doesn't fit where the fighter is. (write; sim; changes a match; from tick, fighter_spawn,
	--- fighter_update, fighter_damaged; sim.luau only; since 1.0)
	enter_action: (self: Fighter, action: number) -> boolean,
	--- Makes the fighter intangible (hits pass through it) for at least `frames` more frames, as
	--- respawning does. A longer timer it already has stays. (write; sim; changes a match; from tick,
	--- fighter_spawn, fighter_update, fighter_damaged; sim.luau only; since 1.0)
	set_intangible: (self: Fighter, frames: number) -> (),
	--- The fighter's own `attribute` (one of `tgg.attribute.*`): what `fighter:set_attribute` set this
	--- match, or else its character's. A metal box, a bunny hood or a size change changes the number
	--- the game uses but not this one. 0 for one that isn't on the list. (read; sim; since 1.0)
	attribute: (self: Fighter, attribute: number) -> number,
	--- Sets the fighter's own `attribute` (one of `tgg.attribute.*`) for the rest of the match, held
	--- to 0 to 1000. A metal box, a bunny hood or a size change still changes it the way they do.
	--- Every fighter starts the next match with its character's again. (write; sim; changes a match;
	--- from tick, fighter_spawn, fighter_update, fighter_damaged; sim.luau only; since 1.0)
	set_attribute: (self: Fighter, attribute: number, value: number) -> (),
	--- The content id of the fighter it behaves as: the same as `fighter.character` for the game's own
	--- fighters, the one an added fighter is built on for the others. Compare this, not the character,
	--- to check what a fighter can do. (read; sim; since 1.0)
	behaves_as: string?,
	--- The controller port (0 to 3) the fighter is on, or -1 for none. A fighter the computer plays
	--- has one too: `fighter.cpu` says whether the controller is read. (read; sim; since 1.0)
	controller: number,
	--- The control stick the fighter acts on this frame, -1 to 1, after `fighter_input`. (read; sim;
	--- since 1.0)
	stick_x: number,
	--- The control stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`.
	--- (read; sim; since 1.0)
	stick_y: number,
	--- The control stick the fighter acted on the frame before, -1 to 1. (read; sim; since 1.0)
	stick_prev_x: number,
	--- The control stick the fighter acted on the frame before, -1 to 1 (up positive). (read; sim;
	--- since 1.0)
	stick_prev_y: number,
	--- The C-stick the fighter acts on this frame, -1 to 1, after `fighter_input`. (read; sim; since
	--- 1.0)
	cstick_x: number,
	--- The C-stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`.
	--- (read; sim; since 1.0)
	cstick_y: number,
	--- The buttons the fighter acts on this frame, as tgg.button.* bits, after `fighter_input`. As the
	--- game counts them: Z holds A too. (read; sim; since 1.0)
	buttons: number,
	--- The buttons that went down this frame, as tgg.button.* bits, after `fighter_input`. In hitlag
	--- the game adds up the presses until hitlag ends. (read; sim; since 1.0)
	buttons_pressed: number,
	--- How far the fighter's shield is pressed this frame, 0 to 1, after `fighter_input`. As the game
	--- counts it: L or R pressed all the way down is 1, and Z is a light press. (read; sim; since 1.0)
	trigger: number,
	--- Frames since the control stick's x last crossed the smash threshold (0 on the frame it
	--- crossed). A move that uses the press sets it to 254. (read; sim; since 1.0)
	stick_x_age: number,
	--- Frames since the control stick's y last crossed the smash threshold (0 on the frame it
	--- crossed). A move that uses the press sets it to 254. (read; sim; since 1.0)
	stick_y_age: number,
	--- Like `fighter.stick_x_age`, but no move resets it. (read; sim; since 1.0)
	stick_x_age_kept: number,
	--- Like `fighter.stick_y_age`, but no move resets it. (read; sim; since 1.0)
	stick_y_age_kept: number,
	--- True while the fighter stands on a platform it can drop through. (read; sim; since 1.0)
	on_platform: boolean,
}

--- A player: its slot, 0 to 5. The same number on every machine, and safe to keep in state.
export type Player = {
	--- The handle's number, as C has it (0 to 5).
	number: number,
	--- Who plays player `player` in the match now: `tgg.player.HUMAN`, `_CPU`, `_DEMO` or `_NONE`
	--- (`tgg/match.h`). (read; sim; since 1.0)
	kind: number,
	--- The player's team in a team match: 0 red, 1 blue, 2 green. (read; sim; since 1.0)
	team: number,
	--- The player's stocks left. (read; sim; since 1.0)
	stocks: number,
	--- The center of the player's percent on screen, in the coordinates drawing uses; -1 when the
	--- player has no HUD (check hud_y < 0 on ultrawide, where valid x values can be negative). (read;
	--- present; view.luau only; since 1.0)
	hud_x: number,
	--- The bottom of the player's HUD on screen, in 640 by 480 screen units; -1 when the player has no
	--- HUD. (read; present; view.luau only; since 1.0)
	hud_y: number,
}

--- An item: a number the port gives each item when it appears in a match, counting up from 1 in the
--- order the game makes them. The same on every machine, and safe to keep in state. A handle whose
--- item is gone is no item: the calls that take one check it.
export type Item = {
	--- The handle's number, as C has it (1 to 2147483647).
	number: number,
	--- The item's kind, the game's own number for it, or -1 for nil. (read; sim; since 1.0)
	kind: number,
	--- The item's position, x. (read; sim; since 1.0)
	x: number,
	--- The item's position, y. (read; sim; since 1.0)
	y: number,
	--- The fighter holding or that last threw the item, or nil. (read; sim; since 1.0)
	owner: Fighter?,
}

--- The next logic frame, about to run, as the advance event passes it.
--- See https://textures.gg/docs/mods/latest/reference/events#advance
export type Advance = {
	--- The frame about to run (tgg.frame(): -1 outside a match, or when rollback is off).
	frame: number,
	--- Set it to true to hold the frame: it doesn't run now, the game draws the scene again, and
	--- advance comes again for the same frame on the next displayed frame.
	hold: boolean,
}

--- The name strip at the bottom of a player's panel on the character select, as the
--- character_select_panel_draw event passes it, in the 640 by 480 screen.
export type Panel = {
	--- The panel's player slot, 0 to 3.
	port: number,
	--- The strip's left edge.
	x: number,
	--- The strip's top edge.
	y: number,
	--- The strip's width.
	w: number,
	--- The strip's height.
	h: number,
}

--- A fighter's sticks, buttons and trigger this frame, as the game read them from the controller
--- (or a computer player). In fighter_input, change the fields and the fighter acts on your values.
--- UCF's cardinal snapping is done here.
--- See https://textures.gg/docs/mods/latest/reference/events#fighter_input
export type Input = {
	--- The control stick, -1 to 1 on each axis; a change past that is held to it. Changeable with
	--- tgg.change.
	stick_x: number,
	--- The control stick, -1 to 1 on each axis; a change past that is held to it. Changeable with
	--- tgg.change.
	stick_y: number,
	--- The C-stick, -1 to 1 on each axis; a change past that is held to it. Changeable with
	--- tgg.change.
	cstick_x: number,
	--- The C-stick, -1 to 1 on each axis; a change past that is held to it. Changeable with
	--- tgg.change.
	cstick_y: number,
	--- The buttons held, as tgg.button.* bits, as the controller (or the computer player) has them.
	--- Change them and the game works out the rest from yours, as it does from a controller: L, R or
	--- the trigger hold the shield, Z holds A and the shield, and a button counts as pressed on the
	--- frame it goes down. START can't be changed. Changeable with tgg.change.
	buttons: number,
	--- How far the further analog trigger is pressed, 0 to 1, past the game's dead zone. A change past
	--- that is held to it. Changeable with tgg.change.
	trigger: number,
}

--- A tilt turn that hasn't turned yet, checked for a dashback, as the fighter_turn event passes it.
--- See https://textures.gg/docs/mods/latest/reference/events#fighter_turn
export type Turn = {
	--- True makes it a smash turn: the fighter turns now and dashes back if its stick still points the
	--- new way. Changeable with tgg.change.
	smash: boolean,
	--- With `smash`: true makes the follower of the pair (Nana) dash back with it, as it would have
	--- had it read the same stick. Changeable with tgg.change.
	follower_too: boolean,
}

--- One of the game's checks, about to be decided, as the fighter_check and stage_check events pass
--- it.
--- See https://textures.gg/docs/mods/latest/reference/events#fighter_check
export type Check = {
	--- Which check this is, a `tgg.check.*`.
	kind: number,
	--- What the game decided; a subscriber may change it to overrule the game. Each subscriber sees
	--- the previous one's value. Changeable with tgg.change.
	pass: boolean,
}

--- Damage being added to a fighter's percent, as the fighter_damage event passes it (to change) and
--- the fighter_damaged event (to read).
--- See https://textures.gg/docs/mods/latest/reference/events#fighter_damage
export type Damage = {
	--- The percent to add. In fighter_damage, set it to change the percent added; 0 cancels it.
	--- Knockback is not affected. Changeable with tgg.change.
	amount: number,
	--- The fighter whose hit dealt it, or nil for damage from anything else (an item, a stage hazard)
	--- or that isn't a hit. The game adds up a frame's hits on a fighter and applies them at once:
	--- when several dealt it, this is the one that dealt the most.
	source: Fighter?,
	--- What dealt it: `tgg.source.FIGHTER` (then `source` says who), `tgg.source.ITEM`,
	--- `tgg.source.STAGE`, or `tgg.source.NONE` for damage that isn't a hit.
	source_kind: number,
	--- With `tgg.source.ITEM`: the item that dealt it. nil otherwise.
	item: Item?,
	--- How hard the hit launches, before the game adjusts it for crouching, a charging smash and
	--- armor. 0 when the damage doesn't launch. In fighter_damage, set it to change the launch. It
	--- stays between the game's weakest and strongest launch, and damage that doesn't launch can't be
	--- made to. Changeable with tgg.change.
	knockback: number,
}

--- A landing during an aerial, about to get its landing lag, as the fighter_land event passes it
--- (to read).
--- See https://textures.gg/docs/mods/latest/reference/events#fighter_land
export type Landing = {
	--- The aerial it lands from: `tgg.action.ATTACK_AIR_N` to `_LW` (tgg/action.h), or a fighter's own
	--- (Peach's float attacks).
	action: number,
	--- True when the aerial's landing lag applies: 0 is an auto-cancel, with nothing to L-cancel.
	lag_applies: boolean,
	--- Frames since L, R or Z was last pressed.
	press_age: number,
	--- The L-cancel window: the landing lag is halved when press_age is below it (7 frames).
	window: number,
}

--- A KO, as the fighter_ko event passes it.
export type Ko = {
	--- The player who gets the KO, or nil for a self-destruct.
	by: Player?,
}

--- Where a player starts the match, as the player_spawn event passes it (to change).
--- See https://textures.gg/docs/mods/latest/reference/events#player_spawn
export type Spawn = {
	--- The player slot (0 is port 1).
	port: number,
	--- Where the player appears, in stage units; a change is held to -10000 to 10000. Changeable with
	--- tgg.change.
	x: number,
	--- Where the player appears, in stage units; a change is held to -10000 to 10000. Changeable with
	--- tgg.change.
	y: number,
	--- 1 facing right, -1 facing left. Changeable with tgg.change.
	facing: number,
	--- True in a team match.
	teams: boolean,
}

--- The results screen, about to open, as the results_enter event passes it.
--- See https://textures.gg/docs/mods/latest/reference/events#results_enter
export type Results = {
	--- Set it to true to skip the screen: the game goes on to what follows it, as when a player leaves
	--- it. Changeable with tgg.change.
	skip: boolean,
}

--- A stage the stage select would show, as the stage_offered event passes it.
--- See https://textures.gg/docs/mods/latest/reference/events#stage_offered
export type StageOffered = {
	--- The stage, as a content id ("melee/battlefield").
	stage: string,
	--- `tgg.offer.ON`, `tgg.offer.OFF` or `tgg.offer.HIDDEN`. A subscriber may change it; each sees
	--- the previous one's. Changeable with tgg.change.
	state: number,
}

local on = {}

--- Event `tick` (sim, sim.luau): Each logic frame, before the game's objects run, in every scene,
--- menus included. Check tgg.in_match() if you only care about matches.
function on.tick(fn: () -> ()) end

--- Event `tick_end` (sim, sim.luau): Each logic frame, after the game's objects ran, in every
--- scene: the pair of `tick`. A frame runs pad_read, tick, the game's objects, then tick_end. It
--- runs while the match is on the game's own pause screen (the objects ran paused;
--- gm_GetDbPauseFlag(1) is nonzero), and not while tgg.control.pause holds the simulation, when no
--- logic frame runs at all. Synctest runs each frame from tick to tick_end twice, from the input
--- pad_read left.
function on.tick_end(fn: () -> ()) end

--- Event `frame` (present, view.luau): Once per displayed frame, before the next one starts. It
--- never runs during a re-run, so it's the place for logging, timing and anything that must happen
--- once.
function on.frame(fn: () -> ()) end

--- Event `advance` (present, view.luau): Before each logic frame runs, in every scene, once per
--- frame and never during a re-run. Nothing a subscriber does here is part of the simulation. Set
--- `adv.hold` to keep the frame from running until the next displayed frame; call tgg_rollback
--- (tgg/rollback.h) to run earlier frames again first. Netplay reads the network here. With the
--- game running behind, several logic frames run per displayed frame, each with its own advance.
function on.advance(fn: (adv: Advance) -> ()) end

--- Event `quit` (present, view.luau): The game is about to exit (the window closed, the replay
--- check or TGG_EXIT_FRAME ended the run). The last chance to save or say goodbye; keep it short.
--- Not called on a crash.
function on.quit(fn: () -> ()) end

--- Event `hud_draw` (present, view.luau): Each displayed frame, after the scene is drawn and before
--- it is shown, in every scene. The tgg/draw.h calls work here: rectangles, text in the game's font
--- and the game's images, in the 640x480 screen. Subscribers draw in load order, so a later mod
--- draws over an earlier one. Nothing drawn is part of the game's state.
function on.hud_draw(fn: () -> ()) end

--- Event `character_select_panel_draw` (present, view.luau): Each displayed frame on a character
--- select, after hud_draw, once for each open player panel: the strip at the bottom of the panel
--- where a name tag shows (`panel`). Draw there with tgg/draw.h: a player's name, their ping.
--- Nothing drawn is part of the game's state.
function on.character_select_panel_draw(fn: (panel: Panel) -> ()) end

--- Event `snapshot_loaded` (present, view.luau): A snapshot was loaded (tgg/snapshot.h), at the
--- boundary before the next logic frame, which runs from it. For presentation code that counts or
--- records things: a trainer's rate, a replay recorder, which should stop recording the match (its
--- replay can't play back past a jump).
function on.snapshot_loaded(fn: () -> ()) end

--- Event `match_setup` (sim, sim.luau): A match's setup starts (the matches match_start reports),
--- before the stage and the players draw from the game's RNG: where a replay or netplay sets the
--- seed the match starts from (tgg/game/). `match` is the setup the match is made from, to read: a
--- mod chooses a match with tgg.control.boot_match. tgg.in_match() is still 0.
function on.match_setup(fn: (match: Match) -> ()) end

--- Event `match_start` (sim, sim.luau): A match of any mode is set up, before its first frame.
--- `match` is the match's setup (rules, stage, players). Reset your per-match state here.
function on.match_start(fn: (match: Match) -> ()) end

--- Event `match_end` (sim, sim.luau): A match scene is leaving, after GAME! or a quit.
--- tgg.in_match() is still nonzero while it runs.
function on.match_end(fn: () -> ()) end

--- Event `fighter_spawn` (sim, sim.luau): A fighter appears, at the start of a match and after each
--- KO.
function on.fighter_spawn(fn: (fighter: Fighter) -> ()) end

--- Event `fighter_input` (sim, sim.luau): A fighter's input was read this frame and is about to be
--- acted on. Change `input` and the fighter acts on your values; each subscriber sees the previous
--- one's change. L, R, or the trigger hold shield, Z holds A and shield, and START cannot be
--- changed. Its state and stick timers are already set; the shield timers, which buttons went down,
--- and every later read in the frame (`fighter.buttons` included) follow your changes. This changes
--- how the game plays, so every code mod counts for netplay.
function on.fighter_input(fn: (fighter: Fighter, input: Input) -> ()) end

--- Event `fighter_update` (sim, sim.luau): After a fighter's update each frame.
function on.fighter_update(fn: (fighter: Fighter) -> ()) end

--- Event `fighter_turn` (sim, sim.luau): A fighter in a tilt turn that hasn't turned yet checks its
--- input. Its facing is already the direction it is turning to. Set `turn.smash` to nonzero to make
--- it a smash turn: the fighter turns now and dashes back if its stick still points the new way.
--- Set `turn.follower_too` as well so the follower (Nana) dashes back on the same frame.
function on.fighter_turn(fn: (fighter: Fighter, turn: Turn) -> ()) end

--- Event `fighter_check` (sim, sim.luau): The game is about to decide one of its checks
--- (`check.kind`), at the point it does so, after its other conditions held. Change `check.pass` to
--- overrule it.
function on.fighter_check(fn: (fighter: Fighter, check: Check) -> ()) end

--- Event `stage_check` (sim, sim.luau): The stage is about to decide one of its checks
--- (`check.kind`), at the point it does so. Change `check.pass` to overrule it.
function on.stage_check(fn: (check: Check) -> ()) end

--- Event `fighter_damage` (sim, sim.luau): Before damage is added to a fighter's percent. Change
--- `dmg.amount` to change the percent added, or set it to 0 to cancel it. Change `dmg.knockback` to
--- change how hard a launching hit launches (before crouching, charging smash, and armor
--- reductions, which still apply; capped at 2500, and non-launching damage of 0 cannot be made to
--- launch). Damage the fighter can't take isn't reported.
function on.fighter_damage(fn: (fighter: Fighter, dmg: Damage) -> ()) end

--- Event `fighter_damaged` (sim, sim.luau): After that damage was added, with what was added (read
--- only).
function on.fighter_damaged(fn: (fighter: Fighter, dmg: Damage) -> ()) end

--- Event `fighter_land` (sim, sim.luau): A fighter lands during an aerial, before the game picks
--- the landing lag (read only). `land.lag_applies` is nonzero unless the aerial auto-canceled;
--- landing lag is halved (an L-cancel) when `land.press_age` is below `land.window` (7). Only
--- landings during an aerial come.
function on.fighter_land(fn: (fighter: Fighter, land: Landing) -> ()) end

--- Event `fighter_ko` (sim, sim.luau): A fighter is KO'd, as the game takes the stock and counts
--- the KO. `ko.by` is the player who gets the KO, as the results count it, or nil for a
--- self-destruct. A fighter hit by its own attack counts for its own player. Comes in every mode,
--- stock or not.
function on.fighter_ko(fn: (fighter: Fighter, ko: Ko) -> ()) end

--- Event `player_spawn` (sim, sim.luau): As a multiplayer match is set up, each player's starting
--- point is set; change `spawn.x`, `spawn.y`, and `spawn.facing` (1 right, -1 left) to move or turn
--- the player. Use `tgg.stage.current`, `tgg.stage.spawn_x`, and `tgg.stage.spawn_y` for the
--- stage's own starting points.
function on.player_spawn(fn: (spawn: Spawn) -> ()) end

--- Event `results_enter` (sim, sim.luau): The results screen after a match is about to open; set
--- `results.skip` to nonzero to go on without it. Records, KOs, and unlock checks still count.
function on.results_enter(fn: (results: Results) -> ()) end

--- Event `save_loaded` (present, view.luau): The save's main block is ready, loaded from the memory
--- card or made new: change it with tgg/save.h. It can come more than once at boot.
function on.save_loaded(fn: () -> ()) end

--- Event `rules_reset` (present, view.luau): The game set the rules to its defaults, at boot before
--- the save loads: set other defaults with tgg.save.set_rule.
function on.rules_reset(fn: () -> ()) end

--- Event `stage_offered` (present, view.luau): The stage select opens (VS and the other multiplayer
--- modes), and asks about each stage it would show. A subscriber may turn a stage off (shown dimmed
--- in its place, and it can't be picked) or hide it. Stages the player hasn't unlocked aren't asked
--- about. Random picks follow the game's Random Stage Switch, not this.
function on.stage_offered(fn: (stage: StageOffered) -> ()) end

--- Runs `fn` once at startup, after the mod's settings are read, where a C mod's TGG_INIT runs: for
--- what needs a setting before the game starts, such as `tgg.control.boot_mode`. (view.luau)
function on.init(fn: () -> ()) end

--- Runs `fn` once for each value sim.luau gives `tgg.post`, when the frame it was posted on is
--- final, so a rollback can't take it back and a re-run doesn't give it twice. In the order they
--- were posted, before `advance`'s handlers. (view.luau)
function on.posted(fn: (value: any) -> ()) end

local change = {}

--- Event `fighter_input` (sim, sim.luau): A fighter's input was read this frame and is about to be
--- acted on. Change `input` and the fighter acts on your values; each subscriber sees the previous
--- one's change. L, R, or the trigger hold shield, Z holds A and shield, and START cannot be
--- changed. Its state and stick timers are already set; the shield timers, which buttons went down,
--- and every later read in the frame (`fighter.buttons` included) follow your changes. This changes
--- how the game plays, so every code mod counts for netplay. A handler may change `stick_x`,
--- `stick_y`, `cstick_x`, `cstick_y`, `buttons`, `trigger`. Changing it makes the mod gameplay.
function change.fighter_input(fn: (fighter: Fighter, input: Input) -> ()) end

--- Event `fighter_turn` (sim, sim.luau): A fighter in a tilt turn that hasn't turned yet checks its
--- input. Its facing is already the direction it is turning to. Set `turn.smash` to nonzero to make
--- it a smash turn: the fighter turns now and dashes back if its stick still points the new way.
--- Set `turn.follower_too` as well so the follower (Nana) dashes back on the same frame. A handler
--- may change `smash`, `follower_too`. Changing it makes the mod gameplay.
function change.fighter_turn(fn: (fighter: Fighter, turn: Turn) -> ()) end

--- Event `fighter_check` (sim, sim.luau): The game is about to decide one of its checks
--- (`check.kind`), at the point it does so, after its other conditions held. Change `check.pass` to
--- overrule it. A handler may change `pass`. Changing it makes the mod gameplay.
function change.fighter_check(fn: (fighter: Fighter, check: Check) -> ()) end

--- Event `stage_check` (sim, sim.luau): The stage is about to decide one of its checks
--- (`check.kind`), at the point it does so. Change `check.pass` to overrule it. A handler may
--- change `pass`. Changing it makes the mod gameplay.
function change.stage_check(fn: (check: Check) -> ()) end

--- Event `fighter_damage` (sim, sim.luau): Before damage is added to a fighter's percent. Change
--- `dmg.amount` to change the percent added, or set it to 0 to cancel it. Change `dmg.knockback` to
--- change how hard a launching hit launches (before crouching, charging smash, and armor
--- reductions, which still apply; capped at 2500, and non-launching damage of 0 cannot be made to
--- launch). Damage the fighter can't take isn't reported. A handler may change `amount`,
--- `knockback`. Changing it makes the mod gameplay.
function change.fighter_damage(fn: (fighter: Fighter, dmg: Damage) -> ()) end

--- Event `player_spawn` (sim, sim.luau): As a multiplayer match is set up, each player's starting
--- point is set; change `spawn.x`, `spawn.y`, and `spawn.facing` (1 right, -1 left) to move or turn
--- the player. Use `tgg.stage.current`, `tgg.stage.spawn_x`, and `tgg.stage.spawn_y` for the
--- stage's own starting points. A handler may change `x`, `y`, `facing`. Changing it makes the mod
--- gameplay.
function change.player_spawn(fn: (spawn: Spawn) -> ()) end

--- Event `results_enter` (sim, sim.luau): The results screen after a match is about to open; set
--- `results.skip` to nonzero to go on without it. Records, KOs, and unlock checks still count. A
--- handler may change `skip`. Changing it makes the mod gameplay.
function change.results_enter(fn: (results: Results) -> ()) end

--- Event `stage_offered` (present, view.luau): The stage select opens (VS and the other multiplayer
--- modes), and asks about each stage it would show. A subscriber may turn a stage off (shown dimmed
--- in its place, and it can't be picked) or hide it. Stages the player hasn't unlocked aren't asked
--- about. Random picks follow the game's Random Stage Switch, not this. A handler may change
--- `state` (never reaches a match).
function change.stage_offered(fn: (stage: StageOffered) -> ()) end

local mode = {}

--- The game mode now, a `tgg.mode.*`. (read; sim; since 1.0)
function mode.current(): number return nil :: any end

--- True while a match is on its pause screen. (read; sim; since 1.0)
function mode.pause_screen(): boolean return nil :: any end

--- True in a 1P mode: Classic, Adventure, All-Star, the Stadium modes, Training and the special VS
--- that are played alone. (read; sim; since 1.0)
function mode.single_player(): boolean return nil :: any end

mode.TITLE = 0
mode.MENU = 1
mode.VS = 2
mode.CLASSIC = 3
mode.ADVENTURE = 4
mode.ALL_STAR = 5
mode.DEBUG = 6
mode.DEBUG_SOUND_TEST = 7
mode.HANYU_CSS = 8
mode.HANYU_SSS = 9
mode.CAMERA_MODE = 10
mode.TOY_GALLERY = 11
mode.TOY_LOTTERY = 12
mode.TOY_COLLECTION = 13
mode.DEBUG_VS = 14
mode.TARGET_TEST = 15
mode.SUPER_SUDDEN_DEATH_VS = 16
mode.INVISIBLE_VS = 17
mode.SLOMO_VS = 18
mode.LIGHTNING_VS = 19
mode.CHALLENGER_APPROACH = 20
mode.CLASSIC_GAME_OVER = 21
mode.ADVENTURE_GAME_OVER = 22
mode.ALL_STAR_GAME_OVER = 23
mode.OPENING_MOVIE = 24
mode.DEBUG_CUTSCENE = 25
mode.DEBUG_GAME_OVER = 26
mode.TOURNAMENT = 27
mode.TRAINING = 28
mode.TINY_VS = 29
mode.GIANT_VS = 30
mode.STAMINA_VS = 31
mode.HOME_RUN_CONTEST = 32
mode.TEN_MAN_VS = 33
mode.HUNDRED_MAN_VS = 34
mode.THREE_MINUTE_VS = 35
mode.FIFTEEN_MINUTE_VS = 36
mode.ENDLESS_VS = 37
mode.CRUEL_VS = 38
mode.PROGRESSIVE_SCAN = 39
mode.BOOT = 40
mode.MEMORY_CARD = 41
mode.CAMERA_VS = 42
mode.EVENT = 43
mode.SINGLE_BUTTON_VS = 44

local fighter = {}

--- The fighter in player slot `port` (0 to 5), the follower of the pair when `follower` is nonzero,
--- or `nil` when there isn't one now. (read; sim; since 1.0)
function fighter.at(port: number, follower: boolean): Fighter? return nil :: any end

local match = {}

--- A new match with the game's own defaults, the same on every machine (never this save's rules): a
--- time match with no time limit, items on, every player slot empty, no stage. (read; sim; since
--- 1.0)
function match.new(): Match return nil :: any end

--- The match being played, as its match_start event handed it, or nil outside a match. (read; sim;
--- since 1.0)
function match.current(): Match? return nil :: any end

--- Starts a VS match set up as `match` says, on every game in the session (offline, just this one).
--- From a screen: in sim.luau, a shared screen's code, and in view.luau a screen that isn't shared.
--- The screen's `frame` doesn't run again until the match ends and the screen comes back. Gives
--- true, or false and why: no screen is shown, or the match names a character or stage that isn't
--- installed (tgg.match.missing). (write; shared code; changes a match; in sim.luau only from a
--- shared screen's code; since 1.0)
function match.play(match: Match): (boolean, string?) return nil :: any, nil :: any end

--- From a screen: the players pick on the game's own character select, then its stage select unless
--- `how.stage` fixes the stage. Then `done` runs once with what they chose, or nil if they backed
--- out. From a shared screen's code `done` is shared code too, and every game gets the same match.
--- Gives false when no screen is shown. (write; shared code; changes a match; in sim.luau only from
--- a shared screen's code; since 1.0)
function match.choose(how: ChooseHow?, done: (match: Match?) -> ()): (boolean, string?) return nil :: any, nil :: any end

--- Ends the match that's running, as if it had reached its end: the game leaves it at the end of
--- this displayed frame and goes on to what follows (back to the screen that started it, or the
--- results). Call it from presentation code. Returns 0, or -1 when no match is running. (write;
--- present; view.luau only; since 1.0)
function match.finish(): number return nil :: any end

--- The first character or stage `match` names that isn't installed, as its content id, or nil when
--- it has them all. For a match from somewhere else (another game, a file): tgg.match.play gives
--- false and why for such a match, rather than an error.
function match.missing(match: Match): string? return nil :: any end

local session = {}

--- How many games play together: 1 offline. (read; present; since 1.0)
function session.players(): number return nil :: any end

--- This game's place in the session, from 0; 0 is the host. 0 offline. (read; present; view.luau
--- only; since 1.0)
function session.me(): number return nil :: any end

--- Player `player`'s menu input this tick, as tgg.menu.* bits (tgg/input.h), the same on every
--- game. In a shared screen's frame. Offline, player 0's is this machine's (tgg.input.menu) and the
--- others' are 0. (read; shared code; changes a match; sim.luau only, from a shared screen's code;
--- since 1.0)
function session.menu_input(player: number): number return nil :: any end

--- Player `player`'s name, for showing: the Name Tag they picked on the character select, else the
--- name their game set with tgg_session_set_name, else nil (show "P2" and so on). Each game's own
--- goes to the others. A tag in kana, which the port's font can't draw, counts as none. (read;
--- present; view.luau only; since 1.0)
function session.name(player: number): string? return nil :: any end

--- A roll of the session's shared random numbers: 0 to `n` - 1 (`n` from 1), the same on every
--- game. From a shared screen's code; in a match, tgg.random. (write; shared code; changes a match;
--- sim.luau only, from a shared screen's code; since 1.0)
function session.random(n: number): number return nil :: any end

local stage = {}

--- The stage being played, as a content id ("melee/battlefield"), or nil outside a match. (read;
--- sim; since 1.0)
function stage.current(): string? return nil :: any end

--- Where the stage's own starting point `index` (0 to 3) is, across; 0 outside a match. (read; sim;
--- since 1.0)
function stage.spawn_x(index: number): number return nil :: any end

--- Where the stage's own starting point `index` (0 to 3) is, up; 0 outside a match. (read; sim;
--- since 1.0)
function stage.spawn_y(index: number): number return nil :: any end

--- The camera's bounds: how far left it goes, in stage units; 0 outside a match. (read; sim; since
--- 1.0)
function stage.camera_left(): number return nil :: any end

--- How far right the camera goes, in stage units; 0 outside a match. (read; sim; since 1.0)
function stage.camera_right(): number return nil :: any end

--- How high the camera goes, in stage units; 0 outside a match. (read; sim; since 1.0)
function stage.camera_top(): number return nil :: any end

--- How low the camera goes, in stage units; 0 outside a match. (read; sim; since 1.0)
function stage.camera_bottom(): number return nil :: any end

--- The left blast zone: a fighter past it is KO'd. In stage units; 0 outside a match. (read; sim;
--- since 1.0)
function stage.blast_zone_left(): number return nil :: any end

--- The right blast zone: a fighter past it is KO'd. In stage units; 0 outside a match. (read; sim;
--- since 1.0)
function stage.blast_zone_right(): number return nil :: any end

--- The top blast zone: a fighter knocked up past it is KO'd (one that only jumps or flies up there
--- isn't). In stage units; 0 outside a match. (read; sim; since 1.0)
function stage.blast_zone_top(): number return nil :: any end

--- The bottom blast zone: a fighter below it is KO'd. In stage units; 0 outside a match. (read;
--- sim; since 1.0)
function stage.blast_zone_bottom(): number return nil :: any end

local save = {}

--- A rule's value in the save, a `tgg.rule.*`: `tgg.rule.STOCKS` is the stock count,
--- `tgg.rule.DAMAGE_RATIO` tenths (10 is 1.0), `tgg.rule.ITEM_FREQUENCY` -1 for items off and 0 to
--- 4 from very low to very high. -1 for an unknown rule. (read; present; view.luau only; since 1.0)
function save.rule(rule: number): number return nil :: any end

--- Sets a rule in the save, as the rules screen would. (write; present; view.luau only; since 1.0)
function save.set_rule(rule: number, value: number): () end

--- A rule's value in a new save: a save whose value is still this one most likely never had it
--- changed. (read; present; view.luau only; since 1.0)
function save.rule_default(rule: number): number return nil :: any end

--- True when the Random Stage Switch list has the stage on: random picks choose among those. (read;
--- present; view.luau only; since 1.0)
function save.random_stage(stage: string): boolean return nil :: any end

--- Turns a stage on or off in the Random Stage Switch list. (write; present; view.luau only; since
--- 1.0)
function save.set_random_stage(stage: string, on: boolean): () end

--- True while the Random Stage Switch list is a new save's, every stage on. (read; present;
--- view.luau only; since 1.0)
function save.random_stages_untouched(): boolean return nil :: any end

--- Unlocks every character, stage, option and trophy, as the game's debug build does. True when the
--- save had something still locked. (write; present; view.luau only; since 1.0)
function save.unlock_all(): boolean return nil :: any end

local pad = {}

--- The control stick of controller `port` (0 to 3) in this frame's input, raw: -128 to 127, as the
--- controller reports it. 0 with no controller. (read; sim; since 1.0)
function pad.stick_x(port: number): number return nil :: any end

--- The control stick of controller `port` in this frame's input, raw, up positive. (read; sim;
--- since 1.0)
function pad.stick_y(port: number): number return nil :: any end

--- The C-stick of controller `port` in this frame's input, raw. (read; sim; since 1.0)
function pad.cstick_x(port: number): number return nil :: any end

--- The C-stick of controller `port` in this frame's input, raw, up positive. (read; sim; since 1.0)
function pad.cstick_y(port: number): number return nil :: any end

--- How far the stick must point, -1 to 1, for a turn to become a dash back. 0 before the game has
--- read its fighter data (PlCo.dat). (read; sim; since 1.0)
function pad.dash_threshold(): number return nil :: any end

--- How far the stick must point for smash DI. 0 before the game has read its fighter data
--- (PlCo.dat). (read; sim; since 1.0)
function pad.sdi_threshold(): number return nil :: any end

--- How far the stick must point sideways to get out of tumble. 0 before the game has read its
--- fighter data (PlCo.dat). (read; sim; since 1.0)
function pad.tumble_threshold(): number return nil :: any end

--- How far down the stick (or C-stick) must point for a spot dodge (a negative number). 0 before
--- the game has read its fighter data (PlCo.dat). (read; sim; since 1.0)
function pad.spot_dodge_threshold(): number return nil :: any end

--- Frames within which a sideways stick counts as a roll rather than a hold. 0 before the game has
--- read its fighter data (PlCo.dat). (read; sim; since 1.0)
function pad.roll_frames(): number return nil :: any end

local draw = {}

--- The part of the screen the player sees, in the game's 640 by 480 coordinates: (0, 0, 640, 480)
--- in a 4:3 window, and wider on both sides in a wider one (x below 0 and past 640). Lay out
--- against it to use a widescreen window's edges; anything kept inside 0 to 640 is seen in every
--- window. (read; present; view.luau only; since 1.0)
function draw.bounds(): Rect return nil :: any end

--- Fills a rectangle; alpha below 255 blends with what's under it. (write; present; view.luau only;
--- since 1.0)
function draw.rect(x: number, y: number, w: number, h: number, color: Color): () end

--- Draws one line of text in the game's font (the one its menus and HUD use). `size` is the line's
--- height in screen units (the menus' text is about 20 to 30); `y` is the line's top. Characters
--- the font has no glyph for are left out. Returns the width drawn. (write; present; view.luau
--- only; since 1.0)
function draw.text(x: number, y: number, size: number, color: Color, align: number, text: string): number return nil :: any end

--- The width `text` takes at `size`, without drawing it. Works anywhere. (read; present; view.luau
--- only; since 1.0)
function draw.text_width(size: number, text: string): number return nil :: any end

--- Like tgg.draw.text_fit, but keeps the end of `text` and cuts its start (".../Slippi/2026-08"):
--- for paths. (read; present; view.luau only; since 1.0)
function draw.text_fit_end(size: number, width: number, text: string): string return nil :: any end

--- Text cut to fit `width`: the longest start of `text` that fits, with "..." when it was cut,
--- written to `out` (`cap` bytes). Works anywhere. (read; present; view.luau only; since 1.0)
function draw.text_fit(size: number, width: number, text: string): string return nil :: any end

--- Limits the drawing that follows to a rectangle (a scrolling list, say); nil draws everywhere
--- again. Set it back to nil when done: a clip lasts until the frame's drawing ends. (write;
--- present; view.luau only; since 1.0)
function draw.clip(rect: Rect?): () end

--- Where a point in the stage's world (a fighter's `fighter.x` and `fighter.y`) is on the screen,
--- in the coordinates drawing uses: its x and y, and whether it's inside the camera's view. Outside
--- a match there's no stage camera, so it's 0, 0, false. (read; present; view.luau only; since 1.0)
function draw.world_to_screen(x: number, y: number): (number, number, boolean) return nil :: any, nil :: any, nil :: any end

--- Draws a straight line from (x0, y0) to (x1, y1), `width` across. Every shape, rectangles
--- included, counts toward the tgg.draw.MAX_SHAPES a mod draws in a frame, and a shape past that is
--- an error. (write; present; view.luau only; since 1.0)
function draw.line(x0: number, y0: number, x1: number, y1: number, width: number, color: Color): () end

--- Fills the triangle with corners (x0, y0), (x1, y1) and (x2, y2). (write; present; view.luau
--- only; since 1.0)
function draw.triangle(x0: number, y0: number, x1: number, y1: number, x2: number, y2: number, color: Color): () end

--- Fills a convex polygon. `points` holds its corners in order as x, y pairs, `{x0, y0, x1, y1, x2,
--- y2, ...}`: 3 to tgg.draw.MAX_POINTS corners. A polygon that isn't convex comes out wrong (it's
--- filled as triangles from the first corner). (write; present; view.luau only; since 1.0)
function draw.polygon(points: {number}, color: Color): () end

--- Draws a polygon's outline, `width` across and centered on its edges, the last corner joined back
--- to the first. `points` is as tgg.draw.polygon takes it. Any shape works, convex or not. (write;
--- present; view.luau only; since 1.0)
function draw.polygon_outline(points: {number}, width: number, color: Color): () end

--- Draws a rectangle's outline, `width` across, inside the rectangle. (write; present; view.luau
--- only; since 1.0)
function draw.rect_outline(x: number, y: number, w: number, h: number, width: number, color: Color): () end

--- Fills a circle around (x, y). (write; present; view.luau only; since 1.0)
function draw.circle(x: number, y: number, radius: number, color: Color): () end

--- Draws a circle's outline, `width` across and centered on the circle. (write; present; view.luau
--- only; since 1.0)
function draw.circle_outline(x: number, y: number, radius: number, width: number, color: Color): () end

--- Draws a line between two points in the stage's world (like tgg.draw.world_to_screen's), `width`
--- across on the screen. Draws nothing outside a match. (write; present; view.luau only; since 1.0)
function draw.world_line(x0: number, y0: number, x1: number, y1: number, width: number, color: Color): () end

--- Draws the outline of a box in the stage's world, from corner (x0, y0) to corner (x1, y1) (around
--- a fighter, or the blast zones), `width` across on the screen. Draws nothing outside a match.
--- (write; present; view.luau only; since 1.0)
function draw.world_box(x0: number, y0: number, x1: number, y1: number, width: number, color: Color): () end

--- Tints a fighter's model on the next frame drawn, as the game's hit and invincibility flashes do:
--- `color`'s alpha blends `color`'s RGB over the model (alpha 0 leaves it alone). Does not touch
--- the simulation, so display mods can use it online. Call it from hud_draw or frame while the
--- flash lasts; it clears after the next scene is drawn. (write; present; view.luau only; since
--- 1.0)
function draw.fighter_tint(fighter: Fighter, color: Color): () end

--- Draws an image stretched over a rectangle, its colors multiplied by `tint` (TGG_RGBA(255, 255,
--- 255, 255) leaves them as they are). nil draws nothing. (write; present; view.luau only; since
--- 1.0)
function draw.image(image: Image, x: number, y: number, w: number, h: number, tint: Color?): () end

draw.MAX_SHAPES = 2000
draw.MAX_POINTS = 64

local sound = {}

--- Plays one of the game's sound effects by its number, `id` (bank * 10000 + index, as the game's
--- sound tables count them). You only hear a sound whose bank is loaded: the menu and common sounds
--- anywhere, and in a match the fighters' and the stage's. `volume` goes from 0 to 1 and `pan` from
--- -1 (left) to 1 (right). The sound is only heard, it's never part of the match. Up to 16 play at
--- once, each for 10 seconds at most, and they stop when their bank goes. Call it from hud_draw or
--- a screen's draw function. (write; present; view.luau only; since 1.0)
function sound.play(id: number, volume: number, pan: number): () end

--- Plays one of the game's menu sounds, as its own menus do: moving the cursor, accepting, going
--- back, or a choice that can't be made. Does nothing while a match is running. (write; present;
--- view.luau only; since 1.0)
function sound.menu(sound: number): () end

sound.BACK = 0
sound.ACCEPT = 1
sound.MOVE = 2
sound.ERROR = 3

local image = {}

--- The stock icon of a fighter in a costume, as the game's HUD shows it: `character` is its content
--- id ("melee/fox") and `costume` its color, 0 to 5. nil when the game has none. Works anywhere;
--- the first call for an image reads it from the disc. (read; present; view.luau only; since 1.0)
function image.stock_icon(character: string, costume: number): Image? return nil :: any end

--- A stage's icon from the stage select (the picture on its button, 64 by 56), by its content id
--- ("melee/battlefield"), or nil for a stage the stage select doesn't show. (read; present;
--- view.luau only; since 1.0)
function image.stage(stage: string): Image? return nil :: any end

--- A stage's name as the stage select shows it under the grid, as an image (white letters, 224 by
--- 56), by its content id, or nil. (read; present; view.luau only; since 1.0)
function image.stage_name(stage: string): Image? return nil :: any end

--- A PNG from the mod's own assets/ folder (`name` is its path inside it, "icons/star.png"), or nil
--- when it won't load: it's missing, it isn't a PNG, or it's over 1024 pixels on a side. The first
--- call reads it and the port keeps it; the log says why one won't load. Mods can have 256 images
--- and 64 MB of them between them. Call it from the mod's event subscribers or its screen's draw
--- function, where the port knows which mod is asking. (read; present; view.luau only; since 1.0)
function image.asset(name: string): Image? return nil :: any end

--- The image's size in its own pixels. (read; present; view.luau only; since 1.0)
function image.size(image: Image): (number, number) return nil :: any, nil :: any end

local snapshot = {}

--- Saves the simulation at the next boundary between logic frames (before the next one runs, or on
--- the next displayed frame while paused), from presentation code: `frame`, `advance`, a screen.
--- Returns the snapshot, which holds the state from then on, or nil (and why in the log) outside a
--- match or during a netplay session. Free it with tgg.snapshot.free. (read; present; view.luau
--- only; since 1.0)
function snapshot.save(): Snapshot? return nil :: any end

--- Loads `s` at the next boundary between logic frames, as tgg.snapshot.save saves: the next logic
--- frame runs from it, and the `snapshot_loaded` event comes. 0, or a tgg.snapshot.* reason it
--- won't. A snapshot loads only into the match it was saved in. Loading one saved the same frame is
--- fine: the save happens first. (write; present; changes a match; view.luau only; since 1.0)
function snapshot.load(s: Snapshot): number return nil :: any end

--- Frees `s` (nil does nothing), including one not saved yet. (write; present; view.luau only;
--- since 1.0)
function snapshot.free(s: Snapshot): () end

--- The memory every live snapshot takes together, in bytes. (read; present; view.luau only; since
--- 1.0)
function snapshot.bytes(): number return nil :: any end

snapshot.OK = 0
snapshot.ONLINE = 1
snapshot.OTHER_MATCH = 2
snapshot.INVALID = 3

local control = {}

--- Starts the game straight into `match`, with no opening, title or menus. Call it from
--- tgg.on.init: once the game has started it does nothing. Gives true, or false and why (a
--- character or stage that isn't installed). After the match the game goes on to its results and
--- menus as usual. (write; present; view.luau only; since 1.0)
function control.boot_match(match: Match): (boolean, string?) return nil :: any, nil :: any end

--- Starts the game in game mode `mode` (a `tgg.mode.*`, tgg/mode.h) instead of the opening and the
--- title: `tgg.mode.MENU` is the main menu, `tgg.mode.VS` VS mode's character select,
--- `tgg.mode.TRAINING` Training mode's. The game goes there as it would after Start on the title:
--- the unlock checks run, and a waiting challenger comes first. `tgg.mode.TITLE` skips only the
--- opening. A home with no save makes one without a button press; a save is loaded as usual. It
--- applies to every boot, a reset's too. Call it from TGG_INIT; once the game has started it does
--- nothing. If more than one mod calls it, the last call wins, and a boot match wins over it.
--- (write; present; view.luau only; since 1.0)
function control.boot_mode(mode: number): () end

--- Pauses the simulation (nonzero) or lets it go on (0). While paused, no logic frame runs, so
--- nothing in the game moves, but the game keeps drawing the scene and the frame event keeps
--- running, once per displayed frame. Not the game's own pause: no pause screen, and nothing a
--- replay or a peer could see. (write; present; view.luau only; since 1.0)
function control.pause(paused: boolean): () end

--- True while tgg.control.pause holds the simulation. (read; present; view.luau only; since 1.0)
function control.paused(): boolean return nil :: any end

--- While paused, runs `frames` more logic frames, one per displayed frame, then holds again. Steps
--- add up. Does nothing while not paused. (write; present; view.luau only; since 1.0)
function control.step(frames: number): () end

--- Runs the game at `speed` times real time, from 1/16 to 4: 0.5 is half speed, 2 twice as fast.
--- Faster than 1 runs several logic frames per displayed frame, as the game does to catch up after
--- a slow frame; slower spaces them out. Sound effects play at their own speed. 1 is the default.
--- (write; present; view.luau only; since 1.0)
function control.set_speed(speed: number): () end

--- The speed tgg.control.set_speed set. (read; present; view.luau only; since 1.0)
function control.speed(): number return nil :: any end

--- Runs the next `frames` logic frames as fast as the machine can, offline: a replay player
--- skipping to minute 6. Each is drawn without being shown, as a re-run is, over as many displayed
--- frames as it takes (about 12 ms of each); `advance` comes before each, `frame` once per
--- displayed frame, and snapshots asked for on the way are taken. Replaces a fast forward under
--- way; 0 stops one. Does nothing during a netplay session, or outside a match. See
--- https://textures.gg/docs/mods/latest/native/game-control#fast-forward (write; present; view.luau
--- only; since 1.0)
function control.fast_forward(frames: number): () end

--- The logic frames a fast forward has left to run, 0 for none. (read; present; view.luau only;
--- since 1.0)
function control.fast_forwarding(): number return nil :: any end

local input = {}

--- Port `port`'s controller (0 is port 1) this displayed frame. Returns its `connected`; a port
--- with nothing plugged in reads as all zeros. (read; present; view.luau only; since 1.0)
function input.controller(port: number): Controller? return nil :: any end

--- This displayed frame's menu input from every controller and the keyboard together, as tgg.menu.*
--- bits. A button counts on the frame it goes down. A direction (the control stick, the D-pad, the
--- arrow keys) counts when it goes down and then repeats while it is held, at the game's own menu
--- pace, so a list scrolls the way the game's menus do. (read; present; view.luau only; since 1.0)
function input.menu(): number return nil :: any end

--- True while `key` is held, when the game's window has the keyboard. (read; present; view.luau
--- only; since 1.0)
function input.key_down(key: number): boolean return nil :: any end

--- True when `key` went down since the last displayed frame. (read; present; view.luau only; since
--- 1.0)
function input.key_pressed(key: number): boolean return nil :: any end

local menu = {}

--- From an entry's action in a submenu: goes back to the entry it opened from, as B does (without
--- calling `leave`). (write; present; view.luau only; since 1.0)
function menu.back(): () end

--- From an entry's action in a submenu: opens the game's own Name Entry keyboard, for up to four
--- characters (a room code). `done` gets what was typed, in ASCII, or nil when the player backs
--- out, on the next displayed frame; the submenu is back on the entry. 0, or -1 outside a submenu.
--- (write; present; view.luau only; since 1.0)
function menu.keyboard(done: (text: string?) -> ()): boolean return nil :: any end

--- The id of entry `i` (from 0) among the main menu's entries that play online (`shared`, with a
--- screen), in the menu's order: "main/first-to-3". nil past the last. For a mod that lists the
--- modes there are to play online, such as a match maker. (read; present; view.luau only; since
--- 1.0)
function menu.shared(i: number): string? return nil :: any end

--- Entry `id`'s label, or nil when there's no such entry. (read; present; view.luau only; since
--- 1.0)
function menu.label(id: string): string? return nil :: any end

--- Picks the main menu's shared entry `id` as if the player had: opens its screen, and on the host
--- of a netplay session, on every game. From presentation code. 0, or -1 when `id` isn't a shared
--- entry with a screen or the screen can't open. (write; present; view.luau only; since 1.0)
function menu.pick(id: string): number return nil :: any end

--- Adds an entry to one of the game's menus, by its id ("main/drills": the menu, then the entry's
--- own name). Called while view.luau loads. (view.luau)
function menu.add(id: string, entry: MenuEntry): () end

--- Changes one of the game's own entries ("main/vs"): what's given replaces it. Called while
--- view.luau loads; one mod changes an entry. (view.luau)
function menu.change(id: string, entry: MenuEntry): () end

menu.UP = 1
menu.DOWN = 2
menu.LEFT = 4
menu.RIGHT = 8
menu.ACCEPT = 16
menu.BACK = 32
menu.X = 64
menu.Y = 128
menu.Z = 256
menu.L = 512
menu.R = 1024
menu.START = 2048

local screen = {}

--- Shows `screen` (one a mod declared with TGG_SCREEN) in place of the current one: from the main
--- menu, the Mods page or another screen. The switch happens at the end of the displayed frame. In
--- a session, a shared screen the host opens opens on every game, and the other games can't open
--- one themselves. Returns 0, or -1 when the game isn't on one of those (in a match, say) or it's
--- another game's to open, and nothing happens. (write; present; view.luau only; since 1.0)
function screen.open(screen: Screen): boolean return nil :: any end

--- Leaves the shown screen for where the player came from: the Mods page for a screen opened from
--- it, else the main menu. Does nothing when no screen is shown. (write; shared code; changes a
--- match; in sim.luau only from a shared screen's code; since 1.0)
function screen.close(): () end

--- Adds a screen, `id` a-z, 0-9, '.', '-' and '_'. Called while the file loads. With a `title` it's
--- a row on the Mods page; open it from code with tgg.screen.open, or from a menu entry. In
--- sim.luau it's a shared screen: its `enter`, `frame` and `leave` run in step on every game in a
--- session, and view.luau adds the same id with `draw` only.
function screen.add(id: string, screen: ScreenSpec): Screen return nil :: any end

local files = {}

--- True when `name` ends with `suffix`, letter case aside (".slp"). (read; present; view.luau only;
--- since 1.0)
function files.has_suffix(name: string, suffix: string): boolean return nil :: any end

--- Offline only: converts `data_file` from the mod's data folder as `disc_path` (for example
--- "PlFxNr.dat" or "GrPs.dat"), maps its archives, routes future offline loads of `disc_path` to
--- it, and swaps matching live fighters in-place without restarting the match. Returns ok,
--- looks_only, any reason or error, and whether a live fighter was swapped in-place. (view.luau;
--- since 1.1)
function files.hotload(disc_path: string, data_file: string): (boolean, boolean, string?, boolean) return nil :: any, nil :: any, nil :: any, nil :: any end

--- Clears one offline hotload override for `disc_path`, or all of them when nil, refreshing
--- matching live fighters in-place. Returns true if any live fighter was swapped. (view.luau; since
--- 1.1)
function files.hotload_clear(disc_path: string?): boolean return nil :: any end

local content = {}

--- (read; sim; since 1.0)
function content.costume(player: number): string? return nil :: any end

--- (read; sim; since 1.0)
function content.stage_name(id: string): string? return nil :: any end

--- Every stage there is, its own and the mods' added ones, as content ids ("melee/battlefield").
function content.stages(): { string } return nil :: any end

--- Every character there is, its own and the mods' added ones, as content ids ("melee/fox").
function content.characters(): { string } return nil :: any end

--- Resolves a disc filename ("PlFxOr.dat", "GrPs.dat") against the game's tables: returns
--- ("costume", character_id, costume_slot), ("stage", stage_id, nil), or nil for other files.
--- (since 1.1)
function content.resolve_file(disc_path: string): (string?, string?, number?) return nil :: any, nil :: any, nil :: any end

local player = {}

--- The player with this number (0 to 5), or nil out of that range.
function player.at(n: number): Player? return nil :: any end

player.HUMAN = 0
player.CPU = 1
player.DEMO = 2
player.NONE = 3

local item = {}

--- The item with this number (1 to 2147483647), or nil out of that range.
function item.at(n: number): Item? return nil :: any end

local data = {}

--- A file from the mod's data folder (`mod-data/<id>` in the port's data folder), or nil when
--- there's none. Names are a-z, 0-9, '.', '-' and '_', up to 64 characters. (view.luau)
function data.read(name: string): string? return nil :: any end

--- Writes a file to the mod's data folder, whole, replacing it: false when it can't. Up to 1 MB.
--- (view.luau)
function data.write(name: string, text: string): boolean return nil :: any end

--- The names of the files in the mod's data folder, sorted. (view.luau)
function data.list(): { string } return nil :: any end

--- Removes a file from the mod's data folder: false when there was none. (view.luau)
function data.remove(name: string): boolean return nil :: any end

local status = {}

--- Sets or clears a custom MEP-2 state topic under this mod's namespace (`x.mod.<mod_id>.<key>`, or
--- `x.mod.<mod_id>` when `key` is nil or empty). `value` is encoded as compact JSON (tables,
--- strings, finite numbers, booleans), or pass `nil` to clear the topic. Returns true on success.
--- (view.luau; since 1.2)
function status.set(key: string?, value: any): boolean return nil :: any end

--- Broadcasts a one-shot custom MEP-2 event under this mod's namespace (`x.mod.<mod_id>.<event>`).
--- `value` is encoded as compact JSON, defaulting to `{}` when nil or omitted. Returns true on
--- success. (view.luau; since 1.2)
function status.emit(event: string, value: any?): boolean return nil :: any end

local handoff = {}

--- Registers a capability-gated MEP-3 handoff handler for `x.mod.<mod_id>.<action>`, or unregisters
--- it when `callback` is nil. Call at the top level of `view.luau` or in `tgg.on.init` so the
--- capability is advertised in the MEP-3 handshake. Returning `true` or `nil` acknowledges OK;
--- returning `false, reason` or raising an error acknowledges REJECTED with that reason.
--- (view.luau; since 1.2)
function handoff.on(action: string, callback: ((payload: { [string]: any }) -> (boolean?, string?))?): boolean return nil :: any end

local action = {}

action.DEAD_DOWN = 0
action.DEAD_LEFT = 1
action.DEAD_RIGHT = 2
action.DEAD_UP = 3
action.DEAD_UP_STAR = 4
action.DEAD_UP_STAR_ICE = 5
action.DEAD_UP_FALL = 6
action.DEAD_UP_FALL_HIT_CAMERA = 7
action.DEAD_UP_FALL_HIT_CAMERA_FLAT = 8
action.DEAD_UP_FALL_ICE = 9
action.DEAD_UP_FALL_HIT_CAMERA_ICE = 10
action.SLEEP = 11
action.REBIRTH = 12
action.REBIRTH_WAIT = 13
action.WAIT = 14
action.WALK_SLOW = 15
action.WALK_MIDDLE = 16
action.WALK_FAST = 17
action.TURN = 18
action.TURN_RUN = 19
action.DASH = 20
action.RUN = 21
action.RUN_DIRECT = 22
action.RUN_BRAKE = 23
action.KNEE_BEND = 24
action.JUMP_F = 25
action.JUMP_B = 26
action.JUMP_AERIAL_F = 27
action.JUMP_AERIAL_B = 28
action.FALL = 29
action.FALL_F = 30
action.FALL_B = 31
action.FALL_AERIAL = 32
action.FALL_AERIAL_F = 33
action.FALL_AERIAL_B = 34
action.FALL_SPECIAL = 35
action.FALL_SPECIAL_F = 36
action.FALL_SPECIAL_B = 37
action.DAMAGE_FALL = 38
action.SQUAT = 39
action.SQUAT_WAIT = 40
action.SQUAT_RV = 41
action.LANDING = 42
action.LANDING_FALL_SPECIAL = 43
action.ATTACK11 = 44
action.ATTACK12 = 45
action.ATTACK13 = 46
action.ATTACK100_START = 47
action.ATTACK100_LOOP = 48
action.ATTACK100_END = 49
action.ATTACK_DASH = 50
action.ATTACK_S3_HI = 51
action.ATTACK_S3_HI_S = 52
action.ATTACK_S3_S = 53
action.ATTACK_S3_LW_S = 54
action.ATTACK_S3_LW = 55
action.ATTACK_HI3 = 56
action.ATTACK_LW3 = 57
action.ATTACK_S4_HI = 58
action.ATTACK_S4_HI_S = 59
action.ATTACK_S4_S = 60
action.ATTACK_S4_LW_S = 61
action.ATTACK_S4_LW = 62
action.ATTACK_HI4 = 63
action.ATTACK_LW4 = 64
action.ATTACK_AIR_N = 65
action.ATTACK_AIR_F = 66
action.ATTACK_AIR_B = 67
action.ATTACK_AIR_HI = 68
action.ATTACK_AIR_LW = 69
action.LANDING_AIR_N = 70
action.LANDING_AIR_F = 71
action.LANDING_AIR_B = 72
action.LANDING_AIR_HI = 73
action.LANDING_AIR_LW = 74
action.DAMAGE_HI1 = 75
action.DAMAGE_HI2 = 76
action.DAMAGE_HI3 = 77
action.DAMAGE_N1 = 78
action.DAMAGE_N2 = 79
action.DAMAGE_N3 = 80
action.DAMAGE_LW1 = 81
action.DAMAGE_LW2 = 82
action.DAMAGE_LW3 = 83
action.DAMAGE_AIR1 = 84
action.DAMAGE_AIR2 = 85
action.DAMAGE_AIR3 = 86
action.DAMAGE_FLY_HI = 87
action.DAMAGE_FLY_N = 88
action.DAMAGE_FLY_LW = 89
action.DAMAGE_FLY_TOP = 90
action.DAMAGE_FLY_ROLL = 91
action.LIGHT_GET = 92
action.HEAVY_GET = 93
action.LIGHT_THROW_F = 94
action.LIGHT_THROW_B = 95
action.LIGHT_THROW_HI = 96
action.LIGHT_THROW_LW = 97
action.LIGHT_THROW_DASH = 98
action.LIGHT_THROW_DROP = 99
action.LIGHT_THROW_AIR_F = 100
action.LIGHT_THROW_AIR_B = 101
action.LIGHT_THROW_AIR_HI = 102
action.LIGHT_THROW_AIR_LW = 103
action.HEAVY_THROW_F = 104
action.HEAVY_THROW_B = 105
action.HEAVY_THROW_HI = 106
action.HEAVY_THROW_LW = 107
action.LIGHT_THROW_F4 = 108
action.LIGHT_THROW_B4 = 109
action.LIGHT_THROW_HI4 = 110
action.LIGHT_THROW_LW4 = 111
action.LIGHT_THROW_AIR_F4 = 112
action.LIGHT_THROW_AIR_B4 = 113
action.LIGHT_THROW_AIR_HI4 = 114
action.LIGHT_THROW_AIR_LW4 = 115
action.HEAVY_THROW_F4 = 116
action.HEAVY_THROW_B4 = 117
action.HEAVY_THROW_HI4 = 118
action.HEAVY_THROW_LW4 = 119
action.SWORD_SWING1 = 120
action.SWORD_SWING3 = 121
action.SWORD_SWING4 = 122
action.SWORD_SWING_DASH = 123
action.BAT_SWING1 = 124
action.BAT_SWING3 = 125
action.BAT_SWING4 = 126
action.BAT_SWING_DASH = 127
action.PARASOL_SWING1 = 128
action.PARASOL_SWING3 = 129
action.PARASOL_SWING4 = 130
action.PARASOL_SWING_DASH = 131
action.HARISEN_SWING1 = 132
action.HARISEN_SWING3 = 133
action.HARISEN_SWING4 = 134
action.HARISEN_SWING_DASH = 135
action.STAR_ROD_SWING1 = 136
action.STAR_ROD_SWING3 = 137
action.STAR_ROD_SWING4 = 138
action.STAR_ROD_SWING_DASH = 139
action.LIPSTICK_SWING1 = 140
action.LIPSTICK_SWING3 = 141
action.LIPSTICK_SWING4 = 142
action.LIPSTICK_SWING_DASH = 143
action.ITEM_PARASOL_OPEN = 144
action.ITEM_PARASOL_FALL = 145
action.ITEM_PARASOL_FALL_SPECIAL = 146
action.ITEM_PARASOL_DAMAGE_FALL = 147
action.LGUN_SHOOT = 148
action.LGUN_SHOOT_AIR = 149
action.LGUN_SHOOT_EMPTY = 150
action.LGUN_SHOOT_AIR_EMPTY = 151
action.FIRE_FLOWER_SHOOT = 152
action.FIRE_FLOWER_SHOOT_AIR = 153
action.ITEM_SCREW = 154
action.ITEM_SCREW_AIR = 155
action.DAMAGE_SCREW = 156
action.DAMAGE_SCREW_AIR = 157
action.ITEM_SCOPE_START = 158
action.ITEM_SCOPE_RAPID = 159
action.ITEM_SCOPE_FIRE = 160
action.ITEM_SCOPE_END = 161
action.ITEM_SCOPE_AIR_START = 162
action.ITEM_SCOPE_AIR_RAPID = 163
action.ITEM_SCOPE_AIR_FIRE = 164
action.ITEM_SCOPE_AIR_END = 165
action.ITEM_SCOPE_START_EMPTY = 166
action.ITEM_SCOPE_RAPID_EMPTY = 167
action.ITEM_SCOPE_FIRE_EMPTY = 168
action.ITEM_SCOPE_END_EMPTY = 169
action.ITEM_SCOPE_AIR_START_EMPTY = 170
action.ITEM_SCOPE_AIR_RAPID_EMPTY = 171
action.ITEM_SCOPE_AIR_FIRE_EMPTY = 172
action.ITEM_SCOPE_AIR_END_EMPTY = 173
action.LIFT_WAIT = 174
action.LIFT_WALK1 = 175
action.LIFT_WALK2 = 176
action.LIFT_TURN = 177
action.GUARD_ON = 178
action.GUARD = 179
action.GUARD_OFF = 180
action.GUARD_SET_OFF = 181
action.GUARD_REFLECT = 182
action.DOWN_BOUND_U = 183
action.DOWN_WAIT_U = 184
action.DOWN_DAMAGE_U = 185
action.DOWN_STAND_U = 186
action.DOWN_ATTACK_U = 187
action.DOWN_FOWARD_U = 188
action.DOWN_BACK_U = 189
action.DOWN_SPOT_U = 190
action.DOWN_BOUND_D = 191
action.DOWN_WAIT_D = 192
action.DOWN_DAMAGE_D = 193
action.DOWN_STAND_D = 194
action.DOWN_ATTACK_D = 195
action.DOWN_FOWARD_D = 196
action.DOWN_BACK_D = 197
action.DOWN_SPOT_D = 198
action.PASSIVE = 199
action.PASSIVE_STAND_F = 200
action.PASSIVE_STAND_B = 201
action.PASSIVE_WALL = 202
action.PASSIVE_WALL_JUMP = 203
action.PASSIVE_CEIL = 204
action.SHIELD_BREAK_FLY = 205
action.SHIELD_BREAK_FALL = 206
action.SHIELD_BREAK_DOWN_U = 207
action.SHIELD_BREAK_DOWN_D = 208
action.SHIELD_BREAK_STAND_U = 209
action.SHIELD_BREAK_STAND_D = 210
action.FURAFURA = 211
action.CATCH = 212
action.CATCH_PULL = 213
action.CATCH_DASH = 214
action.CATCH_DASH_PULL = 215
action.CATCH_WAIT = 216
action.CATCH_ATTACK = 217
action.CATCH_CUT = 218
action.THROW_F = 219
action.THROW_B = 220
action.THROW_HI = 221
action.THROW_LW = 222
action.CAPTURE_PULLED_HI = 223
action.CAPTURE_WAIT_HI = 224
action.CAPTURE_DAMAGE_HI = 225
action.CAPTURE_PULLED_LW = 226
action.CAPTURE_WAIT_LW = 227
action.CAPTURE_DAMAGE_LW = 228
action.CAPTURE_CUT = 229
action.CAPTURE_JUMP = 230
action.CAPTURE_NECK = 231
action.CAPTURE_FOOT = 232
action.ESCAPE_F = 233
action.ESCAPE_B = 234
action.ESCAPE_N = 235
action.ESCAPE_AIR = 236
action.REBOUND_STOP = 237
action.REBOUND = 238
action.THROWN_F = 239
action.THROWN_B = 240
action.THROWN_HI = 241
action.THROWN_LW = 242
action.THROWNLW_WOMEN = 243
action.PASS = 244
action.OTTOTTO = 245
action.OTTOTTO_WAIT = 246
action.FLY_REFLECT_WALL = 247
action.FLY_REFLECT_CEIL = 248
action.STOP_WALL = 249
action.STOP_CEIL = 250
action.MISS_FOOT = 251
action.CLIFF_CATCH = 252
action.CLIFF_WAIT = 253
action.CLIFF_CLIMB_SLOW = 254
action.CLIFF_CLIMB_QUICK = 255
action.CLIFF_ATTACK_SLOW = 256
action.CLIFF_ATTACK_QUICK = 257
action.CLIFF_ESCAPE_SLOW = 258
action.CLIFF_ESCAPE_QUICK = 259
action.CLIFF_JUMP_SLOW1 = 260
action.CLIFF_JUMP_SLOW2 = 261
action.CLIFF_JUMP_QUICK1 = 262
action.CLIFF_JUMP_QUICK2 = 263
action.APPEAL_SR = 264
action.APPEAL_SL = 265
action.SHOULDERED_WAIT = 266
action.SHOULDERED_WALK_SLOW = 267
action.SHOULDERED_WALK_MIDDLE = 268
action.SHOULDERED_WALK_FAST = 269
action.SHOULDERED_TURN = 270
action.THROWN_FF = 271
action.THROWN_FB = 272
action.THROWN_FHI = 273
action.THROWN_FLW = 274
action.CAPTURE_CAPTAIN = 275
action.CAPTURE_YOSHI = 276
action.YOSHI_EGG = 277
action.CAPTURE_KOOPA = 278
action.CAPTURE_DAMAGE_KOOPA = 279
action.CAPTURE_WAIT_KOOPA = 280
action.THROWN_KOOPA_F = 281
action.THROWN_KOOPA_B = 282
action.CAPTURE_KOOPA_AIR = 283
action.CAPTURE_DAMAGE_KOOPA_AIR = 284
action.CAPTURE_WAIT_KOOPA_AIR = 285
action.THROWN_KOOPA_AIR_F = 286
action.THROWN_KOOPA_AIR_B = 287
action.CAPTURE_KIRBY = 288
action.CAPTURE_WAIT_KIRBY = 289
action.THROWN_KIRBY_STAR = 290
action.THROWN_COPY_STAR = 291
action.THROWN_KIRBY = 292
action.BARREL_WAIT = 293
action.BURY = 294
action.BURY_WAIT = 295
action.BURY_JUMP = 296
action.DAMAGE_SONG = 297
action.DAMAGE_SONG_WAIT = 298
action.DAMAGE_SONG_RV = 299
action.DAMAGE_BIND = 300
action.CAPTURE_MEWTWO = 301
action.CAPTURE_MEWTWO_AIR = 302
action.THROWN_MEWTWO = 303
action.THROWN_MEWTWO_AIR = 304
action.WARP_STAR_JUMP = 305
action.WARP_STAR_FALL = 306
action.HAMMER_WAIT = 307
action.HAMMER_WALK = 308
action.HAMMER_TURN = 309
action.HAMMER_KNEE_BEND = 310
action.HAMMER_FALL = 311
action.HAMMER_JUMP = 312
action.HAMMER_LANDING = 313
action.KINOKO_GIANT_START = 314
action.KINOKO_GIANT_START_AIR = 315
action.KINOKO_GIANT_END = 316
action.KINOKO_GIANT_END_AIR = 317
action.KINOKO_SMALL_START = 318
action.KINOKO_SMALL_START_AIR = 319
action.KINOKO_SMALL_END = 320
action.KINOKO_SMALL_END_AIR = 321
action.ENTRY = 322
action.ENTRY_START = 323
action.ENTRY_END = 324
action.DAMAGE_ICE = 325
action.DAMAGE_ICE_JUMP = 326
action.CAPTURE_MASTER_HAND = 327
action.CAPTURE_DAMAGE_MASTER_HAND = 328
action.CAPTURE_WAIT_MASTER_HAND = 329
action.THROWN_MASTER_HAND = 330
action.CAPTURE_KIRBY_YOSHI = 331
action.KIRBY_YOSHI_EGG = 332
action.CAPTURE_LEADEAD = 333
action.CAPTURE_LIKELIKE = 334
action.DOWN_REFLECT = 335
action.CAPTURE_CRAZY_HAND = 336
action.CAPTURE_DAMAGE_CRAZY_HAND = 337
action.CAPTURE_WAIT_CRAZY_HAND = 338
action.THROWN_CRAZY_HAND = 339
action.BARREL = 340
action.FIGHTER_FIRST = 341

local rule = {}

rule.MODE = 0
rule.TIME_LIMIT = 1
rule.STOCKS = 2
rule.HANDICAP = 3
rule.DAMAGE_RATIO = 4
rule.RANDOM_STAGE = 5
rule.STOCK_TIME_LIMIT = 6
rule.FRIENDLY_FIRE = 7
rule.PAUSE = 8
rule.SCORE_DISPLAY = 9
rule.SELF_DESTRUCTS = 10
rule.ITEM_FREQUENCY = 11

local rule_mode = {}

rule_mode.TIME = 0
rule_mode.STOCK = 1
rule_mode.COIN = 2
rule_mode.BONUS = 3

local attribute = {}

--- How hard the fighter is to launch. Most are 70 to 130.
attribute.WEIGHT = 0
--- How fast the fighter speeds up falling, each frame.
attribute.GRAVITY = 1
--- The fighter's top falling speed.
attribute.FALL_SPEED = 2
--- The fighter's falling speed in a fast fall.
attribute.FAST_FALL_SPEED = 3
--- The fighter's top walking speed.
attribute.WALK_SPEED = 4
--- The speed a dash starts at.
attribute.DASH_SPEED = 5
--- The fighter's top running speed.
attribute.RUN_SPEED = 6
--- How fast the fighter slows down on the ground.
attribute.TRACTION = 7
--- The fighter's top sideways speed in the air.
attribute.AIR_SPEED = 8
--- How fast the fighter slows down sideways in the air.
attribute.AIR_FRICTION = 9
--- The upward speed of a full jump.
attribute.JUMP_SPEED = 10
--- The upward speed of a short hop.
attribute.SHORT_HOP_SPEED = 11
--- How high an air jump goes, against a full jump.
attribute.AIR_JUMP_MULTIPLIER = 12

local source = {}

--- Damage that isn't a hit.
source.NONE = 0
--- A fighter's hit: `source` says who.
source.FIGHTER = 1
--- An item.
source.ITEM = 2
--- The stage: a hazard.
source.STAGE = 3

local check = {}

--- In hitlag, a stick past the SDI magnitude moves the fighter if it moved within the SDI window.
--- pass is the window test.
check.SDI = 0
--- The same on a shield in hitlag, along the floor, from the x axis alone.
check.SHIELD_SDI = 1
--- In tumble, a sideways stick past the threshold ends it if it crossed within the window. pass is
--- the window test.
check.TUMBLE_FALL = 2
--- In the crouch's release, the stick no longer held down enough: pass is the stick above the
--- threshold.
check.SQUAT_RELEASE = 3
--- Shield held, a stick down drops through a platform: pass is the stick at or below the threshold.
check.PLATFORM_DROP = 4
--- Offscreen damage: the fighter counts as off screen this frame, so it takes offscreen damage when
--- that's due. pass is the game's answer: the fighter shows in a magnifying bubble.
check.OFFSCREEN_DAMAGE = 5
--- Pokémon Stadium's big screen keeps its close-up of the fighter. pass is the game's answer: the
--- close-up is still in the camera's view. Leaving it draws from the random numbers.
check.STADIUM_CLOSE_UP = 6
--- A spot dodge from a standing state, with the shield button held and the stick down.
check.SPOT_DODGE = 7
--- A spot dodge from the shield, with the stick or C-stick down.
check.SPOT_DODGE_SHIELD = 8
--- Pokémon Stadium goes on with its transformations this frame (a stage_check). pass is the game's
--- answer: yes, except in Training Mode.
check.STADIUM_TRANSFORM = 9
--- The fighter counts toward the side the other fighters are on, which decides which way Whispy
--- Woods blows and where some attacks aim. Asked for each awake opponent. pass is the game's
--- answer: yes.
check.COUNTS_FOR_SIDE = 10

local offer = {}

--- Shown, and the player can pick it: what the game does.
offer.ON = 0
--- Shown dimmed, where the game puts it, and it can't be picked.
offer.OFF = 1
--- Not shown.
offer.HIDDEN = 2

local align = {}

align.LEFT = 0
align.CENTER = 1
align.RIGHT = 2

local button = {}

button.LEFT = 1
button.RIGHT = 2
button.DOWN = 4
button.UP = 8
button.Z = 16
button.R = 32
button.L = 64
button.A = 256
button.B = 512
button.X = 1024
button.Y = 2048
button.START = 4096

local key = {}

key.A = 4
key.DIGIT_1 = 30
key.DIGIT_0 = 39
key.RETURN = 40
key.ESCAPE = 41
key.BACKSPACE = 42
key.TAB = 43
key.SPACE = 44
key.MINUS = 45
key.EQUALS = 46
key.COMMA = 54
key.PERIOD = 55
key.SLASH = 56
key.F1 = 58
key.HOME = 74
key.PAGEUP = 75
key.DELETE = 76
key.END = 77
key.PAGEDOWN = 78
key.RIGHT = 79
key.LEFT = 80
key.DOWN = 81
key.UP = 82
key.LCTRL = 224
key.LSHIFT = 225
key.LALT = 226
key.RCTRL = 228
key.RSHIFT = 229
key.RALT = 230

--- A roll of the game's random numbers: 0 to `n` - 1 (`n` from 1). Rolls back with the match.
--- (write; sim; changes a match; from any sim event; sim.luau only; since 1.0)
local function random(n: number): number return nil :: any end

--- A roll of the game's random numbers: at least 0 and below 1. Rolls back with the match. (write;
--- sim; changes a match; from any sim event; sim.luau only; since 1.0)
local function random_float(): number return nil :: any end

--- True from the `match_start` event until the `match_end` event, so while a match scene is
--- running. Use it in `tick` to skip the menus. (read; sim; since 1.0)
local function in_match(): boolean return nil :: any end

--- The current match's frame: how many logic frames the match ran before this one, so 0 is its
--- first. In simulation code it's the frame being run, re-runs included; in the advance event (and
--- other presentation code) it's the next frame to run. -1 outside a match, or when rollback is
--- off. It counts every logic frame, the game's own pause included, and is the same on every
--- machine that plays the match. (read; sim; since 1.0)
local function frame(): number return nil :: any end

--- The newest frame that is final: it and every frame before it will never run again, either
--- confirmed (tgg_rollback_confirm) or older than the frames kept. INT_MAX when rollback isn't on
--- in this match, or outside a match: then every frame is final once it has run. For presentation
--- code that reports on frames for good, such as a mod that writes a replay: call it from the
--- advance event, before the next frame runs. (read; present; view.luau only; since 1.0)
local function frame_final(): number return nil :: any end

--- The mod `id` when it's loaded and on, or nil: a table of the functions it offers scripts (a
--- native mod's `assets/script-api.json`), empty for a mod that offers none. Its functions are
--- called as presentation code, from view.luau. A mod that needs another lists it in its manifest's
--- "depends"; one that only uses it when it's there checks for nil. (view.luau)
local function mod(id: string): { [string]: (...any) -> any }? return nil :: any end

--- sim.luau's state: everything that changes between frames. Called once, at the top of sim.luau,
--- with the starting values; numbers, booleans, strings, handles and tables of those, up to 64 KB.
--- The port writes it out at every save and rebuilds it after every restore. In view.luau, called
--- once at the top with the same defaults, it's a read-only copy of sim.luau's, as it is on each
--- shown frame.
local function state<T>(defaults: T): T return defaults end

--- The mod's settings, by key, as its manifest's "settings" declares them: a yes or no is a
--- boolean, a whole number a number, a choice its text, and text a string. They change only between
--- matches.
local settings: { [string]: any } = {}

--- A line in the game's log, under the mod's id. Dropped while frames are re-run.
local function log(text: string): () end

--- The number rounded to a 32-bit float, as the game holds it.
local function f32(x: number): number return x end

--- Gives `value` to view.luau's `tgg.on.posted` once, when this frame is final. Use it to count
--- something once. A frame run again posts again, and only its last run's posts count. Takes what
--- state holds, up to 4 KB. Each is kept 600 frames, 256 at a time. (sim.luau)
local function post(value: any): () end

return {
	on = on,
	change = change,
	mode = mode,
	fighter = fighter,
	match = match,
	session = session,
	stage = stage,
	save = save,
	pad = pad,
	draw = draw,
	sound = sound,
	image = image,
	snapshot = snapshot,
	control = control,
	input = input,
	menu = menu,
	screen = screen,
	files = files,
	content = content,
	player = player,
	item = item,
	data = data,
	status = status,
	handoff = handoff,
	action = action,
	rule = rule,
	rule_mode = rule_mode,
	attribute = attribute,
	source = source,
	check = check,
	offer = offer,
	align = align,
	button = button,
	key = key,
	random = random,
	random_float = random_float,
	in_match = in_match,
	frame = frame,
	frame_final = frame_final,
	mod = mod,
	state = state,
	settings = settings,
	log = log,
	f32 = f32,
	post = post,
}
