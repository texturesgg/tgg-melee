/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_PLAYER_H
#define TGG_TGG_PLAYER_H

#include "tgg/match.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Who plays slot `port` in the match now: `TGG_PLAYER_HUMAN`, `_CPU`, `_DEMO`
 * or `_NONE` (`tgg/match.h`).
 * (read, sim, since 0.9)
 */
int tgg_player_kind(int port);

/**
 * The player's team in a team match: 0 red, 1 blue, 2 green.
 * (read, sim, since 0.9)
 */
int tgg_player_team(int port);

/**
 * The player's stocks left.
 * (read, sim, since 0.9)
 */
int tgg_player_stocks(int port);

/**
 * The center of the player's percent on screen, in 640 by 480 screen units; -1
 * when the player has no HUD.
 * (read, present, since 0.9)
 */
float tgg_player_hud_x(int port);

/**
 * The bottom of the player's HUD on screen, in 640 by 480 screen units; -1
 * when the player has no HUD.
 * (read, present, since 0.9)
 */
float tgg_player_hud_y(int port);

#ifdef __cplusplus
}
#endif

#endif
