/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_GEN_FIGHTER_H
#define TGG_TGG_GEN_FIGHTER_H

#include "tgg/version.h"
#include "tgg/gen/handles.h"

/*
 * A fighter attribute for `tgg_fighter_attribute` and
 * `tgg_fighter_set_attribute`. Speeds are in units a frame.
 */
/** How hard the fighter is to launch. Most are 70 to 130. */
#define TGG_ATTRIBUTE_WEIGHT              0
/** How fast the fighter speeds up falling, each frame. */
#define TGG_ATTRIBUTE_GRAVITY             1
/** The fighter's top falling speed. */
#define TGG_ATTRIBUTE_FALL_SPEED          2
/** The fighter's falling speed in a fast fall. */
#define TGG_ATTRIBUTE_FAST_FALL_SPEED     3
/** The fighter's top walking speed. */
#define TGG_ATTRIBUTE_WALK_SPEED          4
/** The speed a dash starts at. */
#define TGG_ATTRIBUTE_DASH_SPEED          5
/** The fighter's top running speed. */
#define TGG_ATTRIBUTE_RUN_SPEED           6
/** How fast the fighter slows down on the ground. */
#define TGG_ATTRIBUTE_TRACTION            7
/** The fighter's top sideways speed in the air. */
#define TGG_ATTRIBUTE_AIR_SPEED           8
/** How fast the fighter slows down sideways in the air. */
#define TGG_ATTRIBUTE_AIR_FRICTION        9
/** The upward speed of a full jump. */
#define TGG_ATTRIBUTE_JUMP_SPEED          10
/** The upward speed of a short hop. */
#define TGG_ATTRIBUTE_SHORT_HOP_SPEED     11
/** How high an air jump goes, against a full jump. */
#define TGG_ATTRIBUTE_AIR_JUMP_MULTIPLIER 12

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The fighter in player slot `port` (0 to 5), the follower of the pair when
 * `follower` is nonzero, or `TGG_NO_FIGHTER` when there isn't one now.
 * (read, sim, since 1.0)
 */
tgg_fighter tgg_fighter_at(int port, int follower);

/**
 * The fighter's player slot (0 to 5), or -1 for `TGG_NO_FIGHTER`.
 * (read, sim, since 1.0)
 */
int tgg_fighter_port(tgg_fighter fighter);

/**
 * Nonzero for the follower of a pair (Nana).
 * (read, sim, since 1.0)
 */
int tgg_fighter_follower(tgg_fighter fighter);

/**
 * The fighter's character as a content id (`"melee/fox"`). The follower of a
 * pair has the pair's.
 * (read, sim, since 1.0)
 */
const char* tgg_fighter_character(tgg_fighter fighter);

/**
 * The action state, a `TGG_ACTION_*` (`tgg/action.h`).
 * (read, sim, since 1.0)
 */
int tgg_fighter_action(tgg_fighter fighter);

/**
 * The frame of the action state's animation.
 * (read, sim, since 1.0)
 */
float tgg_fighter_action_frame(tgg_fighter fighter);

/**
 * The position, in stage units.
 * (read, sim, since 1.0)
 */
float tgg_fighter_x(tgg_fighter fighter);

/**
 * The position, in stage units.
 * (read, sim, since 1.0)
 */
float tgg_fighter_y(tgg_fighter fighter);

/**
 * 1 facing right, -1 facing left.
 * (read, sim, since 1.0)
 */
float tgg_fighter_facing(tgg_fighter fighter);

/**
 * Nonzero on the ground, 0 in the air.
 * (read, sim, since 1.0)
 */
int tgg_fighter_grounded(tgg_fighter fighter);

/**
 * Its own speed in the air: what it moves by from its own actions.
 * (read, sim, since 1.0)
 */
float tgg_fighter_speed_x(tgg_fighter fighter);

/**
 * Its own vertical speed.
 * (read, sim, since 1.0)
 */
float tgg_fighter_speed_y(tgg_fighter fighter);

/**
 * The speed knockback gives it.
 * (read, sim, since 1.0)
 */
float tgg_fighter_knockback_x(tgg_fighter fighter);

/**
 * The speed knockback gives it.
 * (read, sim, since 1.0)
 */
float tgg_fighter_knockback_y(tgg_fighter fighter);

/**
 * Its speed along the ground.
 * (read, sim, since 1.0)
 */
float tgg_fighter_ground_speed(tgg_fighter fighter);

/**
 * Its damage percent.
 * (read, sim, since 1.0)
 */
float tgg_fighter_percent(tgg_fighter fighter);

/**
 * Stocks left.
 * (read, sim, since 1.0)
 */
int tgg_fighter_stocks(tgg_fighter fighter);

/**
 * The shield's health.
 * (read, sim, since 1.0)
 */
float tgg_fighter_shield(tgg_fighter fighter);

/**
 * Frames of hitlag left.
 * (read, sim, since 1.0)
 */
float tgg_fighter_hitlag(tgg_fighter fighter);

/**
 * Jumps used since it last touched the ground or a ledge, the first jump
 * included.
 * (read, sim, since 1.0)
 */
int tgg_fighter_jumps_used(tgg_fighter fighter);

/**
 * Jumps it has in all, the first included.
 * (read, sim, since 1.0)
 */
int tgg_fighter_jumps_max(tgg_fighter fighter);

/**
 * Frames since L, R or Z was last pressed (up to 255), as the game counts them
 * for L-canceling: a landing's lag is halved when it's below the window
 * (`tgg_landing` in the fighter_land event).
 * (read, sim, since 1.0)
 */
int tgg_fighter_cancel_press_age(tgg_fighter fighter);

/**
 * Frames left of the intangibility a ledge grab gives.
 * (read, sim, since 1.0)
 */
int tgg_fighter_intangible(tgg_fighter fighter);

/**
 * Nonzero while a computer player controls it.
 * (read, sim, since 1.0)
 */
int tgg_fighter_cpu(tgg_fighter fighter);

/**
 * Nonzero while it's out of play: KO'd and not back yet, or still entering the
 * stage.
 * (read, sim, since 1.0)
 */
int tgg_fighter_out_of_play(tgg_fighter fighter);

/**
 * Moves the fighter to `x`, as if it had moved there itself this frame. Held
 * to -10000 to 10000.
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
void tgg_fighter_set_x(tgg_fighter fighter, float x);

/**
 * Moves the fighter to `y`, as if it had moved there itself this frame. Held
 * to -10000 to 10000.
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
void tgg_fighter_set_y(tgg_fighter fighter, float y);

/**
 * Sets the fighter's own horizontal speed (not knockback), in units a frame,
 * held to -1000 to 1000.
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
void tgg_fighter_set_speed_x(tgg_fighter fighter, float speed);

/**
 * Sets the fighter's own vertical speed (not knockback), in units a frame, up
 * positive, held to -1000 to 1000.
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
void tgg_fighter_set_speed_y(tgg_fighter fighter, float speed);

/**
 * Sets the fighter's percent, 0 to 999, and the HUD's with it.
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
void tgg_fighter_set_percent(tgg_fighter fighter, float percent);

/**
 * Turns the fighter: 1 faces right, -1 left (the sign is what counts).
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
void tgg_fighter_set_facing(tgg_fighter fighter, float facing);

/**
 * Sets the stocks left of the fighter's player, 0 to 99.
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
void tgg_fighter_set_stocks(tgg_fighter fighter, int stocks);

/**
 * Puts the fighter in an action state the way the game itself enters it:
 * `TGG_ACTION_WAIT` on the ground, `TGG_ACTION_FALL` in the air. Returns 0,
 * changing nothing, for any other state, or one that doesn't fit where the
 * fighter is.
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
int tgg_fighter_enter_action(tgg_fighter fighter, int action);

/**
 * Makes the fighter intangible (hits pass through it) for at least `frames`
 * more frames, as respawning does. A longer timer it already has stays.
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
void tgg_fighter_set_intangible(tgg_fighter fighter, int frames);

/**
 * The fighter's own `attribute` (one of `TGG_ATTRIBUTE_*`): what
 * `tgg_fighter_set_attribute` set this match, or else its character's. A metal
 * box, a bunny hood or a size change changes the number the game uses but not
 * this one. 0 for one that isn't on the list.
 * (read, sim, since 1.0)
 */
float tgg_fighter_attribute(tgg_fighter fighter, int attribute);

/**
 * Sets the fighter's own `attribute` (one of `TGG_ATTRIBUTE_*`) for the rest
 * of the match, held to 0 to 1000. A metal box, a bunny hood or a size change
 * still changes it the way they do. Every fighter starts the next match with
 * its character's again.
 * (write, sim, from tick, fighter_spawn, fighter_update, fighter_damaged,
 * since 1.0)
 */
void tgg_fighter_set_attribute(tgg_fighter fighter, int attribute, float value);

/**
 * The content id of the fighter it behaves as: the same as
 * `tgg_fighter_character` for the game's own fighters, the one an added
 * fighter is built on for the others. Compare this, not the character, to
 * check what a fighter can do.
 * (read, sim, since 1.0)
 */
const char* tgg_fighter_behaves_as(tgg_fighter fighter);

/**
 * The controller port (0 to 3) the fighter is on, or -1 for none. A fighter
 * the computer plays has one too: `tgg_fighter_cpu` says whether the
 * controller is read.
 * (read, sim, since 1.0)
 */
int tgg_fighter_controller(tgg_fighter fighter);

/**
 * The control stick the fighter acts on this frame, -1 to 1, after
 * `fighter_input`.
 * (read, sim, since 1.0)
 */
float tgg_fighter_stick_x(tgg_fighter fighter);

/**
 * The control stick the fighter acts on this frame, -1 to 1 (up positive),
 * after `fighter_input`.
 * (read, sim, since 1.0)
 */
float tgg_fighter_stick_y(tgg_fighter fighter);

/**
 * The control stick the fighter acted on the frame before, -1 to 1.
 * (read, sim, since 1.0)
 */
float tgg_fighter_stick_prev_x(tgg_fighter fighter);

/**
 * The control stick the fighter acted on the frame before, -1 to 1 (up
 * positive).
 * (read, sim, since 1.0)
 */
float tgg_fighter_stick_prev_y(tgg_fighter fighter);

/**
 * The C-stick the fighter acts on this frame, -1 to 1, after `fighter_input`.
 * (read, sim, since 1.0)
 */
float tgg_fighter_cstick_x(tgg_fighter fighter);

/**
 * The C-stick the fighter acts on this frame, -1 to 1 (up positive), after
 * `fighter_input`.
 * (read, sim, since 1.0)
 */
float tgg_fighter_cstick_y(tgg_fighter fighter);

/**
 * The buttons the fighter acts on this frame, as TGG_BUTTON_* bits, after
 * `fighter_input`. As the game counts them: Z holds A too.
 * (read, sim, since 1.0)
 */
int tgg_fighter_buttons(tgg_fighter fighter);

/**
 * The buttons that went down this frame, as TGG_BUTTON_* bits, after
 * `fighter_input`. In hitlag the game adds up the presses until hitlag ends.
 * (read, sim, since 1.0)
 */
int tgg_fighter_buttons_pressed(tgg_fighter fighter);

/**
 * How far the fighter's shield is pressed this frame, 0 to 1, after
 * `fighter_input`. As the game counts it: L or R pressed all the way down is
 * 1, and Z is a light press.
 * (read, sim, since 1.0)
 */
float tgg_fighter_trigger(tgg_fighter fighter);

/**
 * Frames since the control stick's x last crossed the smash threshold (0 on
 * the frame it crossed). A move that uses the press sets it to 254.
 * (read, sim, since 1.0)
 */
int tgg_fighter_stick_x_age(tgg_fighter fighter);

/**
 * Frames since the control stick's y last crossed the smash threshold (0 on
 * the frame it crossed). A move that uses the press sets it to 254.
 * (read, sim, since 1.0)
 */
int tgg_fighter_stick_y_age(tgg_fighter fighter);

/**
 * Like `tgg_fighter_stick_x_age`, but no move resets it.
 * (read, sim, since 1.0)
 */
int tgg_fighter_stick_x_age_kept(tgg_fighter fighter);

/**
 * Like `tgg_fighter_stick_y_age`, but no move resets it.
 * (read, sim, since 1.0)
 */
int tgg_fighter_stick_y_age_kept(tgg_fighter fighter);

/**
 * Nonzero while the fighter stands on a platform it can drop through.
 * (read, sim, since 1.0)
 */
int tgg_fighter_on_platform(tgg_fighter fighter);

#ifdef __cplusplus
}
#endif

#endif
