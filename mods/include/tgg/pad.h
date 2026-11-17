/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_PAD_H
#define TGG_TGG_PAD_H

#include "tgg/version.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The control stick of controller `port` (0 to 3) in this frame's input, raw:
 * -128 to 127, as the controller reports it. 0 with no controller.
 * (read, sim, since 1.0)
 */
int tgg_pad_stick_x(int port);

/**
 * The control stick of controller `port` in this frame's input, raw, up
 * positive.
 * (read, sim, since 1.0)
 */
int tgg_pad_stick_y(int port);

/**
 * The C-stick of controller `port` in this frame's input, raw.
 * (read, sim, since 1.0)
 */
int tgg_pad_cstick_x(int port);

/**
 * The C-stick of controller `port` in this frame's input, raw, up positive.
 * (read, sim, since 1.0)
 */
int tgg_pad_cstick_y(int port);

/**
 * How far the stick must point, -1 to 1, for a turn to become a dash back. 0
 * before the game has read its fighter data (PlCo.dat).
 * (read, sim, since 1.0)
 */
float tgg_pad_dash_threshold(void);

/**
 * How far the stick must point for smash DI. 0 before the game has read its
 * fighter data (PlCo.dat).
 * (read, sim, since 1.0)
 */
float tgg_pad_sdi_threshold(void);

/**
 * How far the stick must point sideways to get out of tumble. 0 before the
 * game has read its fighter data (PlCo.dat).
 * (read, sim, since 1.0)
 */
float tgg_pad_tumble_threshold(void);

/**
 * How far down the stick (or C-stick) must point for a spot dodge (a negative
 * number). 0 before the game has read its fighter data (PlCo.dat).
 * (read, sim, since 1.0)
 */
float tgg_pad_spot_dodge_threshold(void);

/**
 * Frames within which a sideways stick counts as a roll rather than a hold. 0
 * before the game has read its fighter data (PlCo.dat).
 * (read, sim, since 1.0)
 */
int tgg_pad_roll_frames(void);

#ifdef __cplusplus
}
#endif

#endif
