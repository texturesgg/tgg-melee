/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_STAGE_H
#define TGG_TGG_STAGE_H

#include "tgg/version.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The stage being played, as a content id ("melee/battlefield"), or NULL
 * outside a match.
 * (read, sim, since 1.0)
 */
const char* tgg_stage(void);

/**
 * Where the stage's own starting point `index` (0 to 3) is, across; 0 outside
 * a match.
 * (read, sim, since 1.0)
 */
float tgg_stage_spawn_x(int index);

/**
 * Where the stage's own starting point `index` (0 to 3) is, up; 0 outside a
 * match.
 * (read, sim, since 1.0)
 */
float tgg_stage_spawn_y(int index);

/**
 * The camera's bounds: how far left it goes, in stage units; 0 outside a
 * match.
 * (read, sim, since 1.0)
 */
float tgg_stage_camera_left(void);

/**
 * How far right the camera goes, in stage units; 0 outside a match.
 * (read, sim, since 1.0)
 */
float tgg_stage_camera_right(void);

/**
 * How high the camera goes, in stage units; 0 outside a match.
 * (read, sim, since 1.0)
 */
float tgg_stage_camera_top(void);

/**
 * How low the camera goes, in stage units; 0 outside a match.
 * (read, sim, since 1.0)
 */
float tgg_stage_camera_bottom(void);

/**
 * The left blast zone: a fighter past it is KO'd. In stage units; 0 outside a
 * match.
 * (read, sim, since 1.0)
 */
float tgg_stage_blast_zone_left(void);

/**
 * The right blast zone: a fighter past it is KO'd. In stage units; 0 outside a
 * match.
 * (read, sim, since 1.0)
 */
float tgg_stage_blast_zone_right(void);

/**
 * The top blast zone: a fighter knocked up past it is KO'd (one that only
 * jumps or flies up there isn't). In stage units; 0 outside a match.
 * (read, sim, since 1.0)
 */
float tgg_stage_blast_zone_top(void);

/**
 * The bottom blast zone: a fighter below it is KO'd. In stage units; 0 outside
 * a match.
 * (read, sim, since 1.0)
 */
float tgg_stage_blast_zone_bottom(void);

#ifdef __cplusplus
}
#endif

#endif
