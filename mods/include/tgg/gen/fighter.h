/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_GEN_FIGHTER_H
#define TGG_TGG_GEN_FIGHTER_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The fighter's character as a content id (`"melee/fox"`). The follower of a
 * pair has the pair's.
 * (read, sim, since 0.9)
 */
const char* tgg_fighter_character(tgg_fighter fighter);

/**
 * The action state, a `TGG_ACTION_*` (`tgg/action.h`).
 * (read, sim, since 0.9)
 */
int tgg_fighter_action(tgg_fighter fighter);

/**
 * The frame of the action state's animation.
 * (read, sim, since 0.9)
 */
float tgg_fighter_action_frame(tgg_fighter fighter);

/**
 * The position, in stage units.
 * (read, sim, since 0.9)
 */
float tgg_fighter_x(tgg_fighter fighter);

/**
 * The position, in stage units.
 * (read, sim, since 0.9)
 */
float tgg_fighter_y(tgg_fighter fighter);

/**
 * 1 facing right, -1 facing left.
 * (read, sim, since 0.9)
 */
float tgg_fighter_facing(tgg_fighter fighter);

/**
 * Nonzero on the ground, 0 in the air.
 * (read, sim, since 0.9)
 */
int tgg_fighter_grounded(tgg_fighter fighter);

/**
 * Its own speed in the air: what it moves by from its own actions.
 * (read, sim, since 0.9)
 */
float tgg_fighter_speed_x(tgg_fighter fighter);

/**
 * Its own vertical speed.
 * (read, sim, since 0.9)
 */
float tgg_fighter_speed_y(tgg_fighter fighter);

/**
 * The speed knockback gives it.
 * (read, sim, since 0.9)
 */
float tgg_fighter_knockback_x(tgg_fighter fighter);

/**
 * The speed knockback gives it.
 * (read, sim, since 0.9)
 */
float tgg_fighter_knockback_y(tgg_fighter fighter);

/**
 * Its speed along the ground.
 * (read, sim, since 0.9)
 */
float tgg_fighter_ground_speed(tgg_fighter fighter);

/**
 * Its damage percent.
 * (read, sim, since 0.9)
 */
float tgg_fighter_percent(tgg_fighter fighter);

/**
 * Stocks left.
 * (read, sim, since 0.9)
 */
int tgg_fighter_stocks(tgg_fighter fighter);

/**
 * The shield's health.
 * (read, sim, since 0.9)
 */
float tgg_fighter_shield(tgg_fighter fighter);

/**
 * Frames of hitlag left.
 * (read, sim, since 0.9)
 */
float tgg_fighter_hitlag(tgg_fighter fighter);

/**
 * Jumps used since it last touched the ground or a ledge, the first jump
 * included.
 * (read, sim, since 0.9)
 */
int tgg_fighter_jumps_used(tgg_fighter fighter);

/**
 * Jumps it has in all, the first included.
 * (read, sim, since 0.9)
 */
int tgg_fighter_jumps_max(tgg_fighter fighter);

/**
 * Frames since L, R or Z was last pressed (up to 255), as the game counts them
 * for L-canceling: a landing's lag is halved when it's below the window
 * (`tgg_landing` in the fighter_land event).
 * (read, sim, since 0.9)
 */
int tgg_fighter_cancel_press_age(tgg_fighter fighter);

/**
 * Frames left of the intangibility a ledge grab gives.
 * (read, sim, since 0.9)
 */
int tgg_fighter_intangible(tgg_fighter fighter);

/**
 * Nonzero while a computer player controls it.
 * (read, sim, since 0.9)
 */
int tgg_fighter_cpu(tgg_fighter fighter);

/**
 * Nonzero while it's out of play: KO'd and not back yet, or still entering the
 * stage.
 * (read, sim, since 0.9)
 */
int tgg_fighter_out_of_play(tgg_fighter fighter);

#ifdef __cplusplus
}
#endif

#endif
