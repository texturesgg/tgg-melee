/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_PLAYER_H
#define TGG_TGG_PLAYER_H

#include "tgg/version.h"
#include "tgg/gen/handles.h"
#include "tgg/match.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Who plays player `player` in the match now: `TGG_PLAYER_HUMAN`, `_CPU`,
 * `_DEMO` or `_NONE` (`tgg/match.h`).
 * (read, sim, since 1.0)
 */
int tgg_player_kind(tgg_player player);

/**
 * The player's team in a team match: 0 red, 1 blue, 2 green.
 * (read, sim, since 1.0)
 */
int tgg_player_team(tgg_player player);

/**
 * The player's stocks left.
 * (read, sim, since 1.0)
 */
int tgg_player_stocks(tgg_player player);

/**
 * The center of the player's percent on screen, in the coordinates drawing
 * uses; -1 when the player has no HUD (check hud_y < 0 on ultrawide, where
 * valid x values can be negative).
 * (read, present, since 1.0)
 */
float tgg_player_hud_x(tgg_player player);

/**
 * The bottom of the player's HUD on screen, in 640 by 480 screen units; -1
 * when the player has no HUD.
 * (read, present, since 1.0)
 */
float tgg_player_hud_y(tgg_player player);

#ifdef __cplusplus
}
#endif

#endif
