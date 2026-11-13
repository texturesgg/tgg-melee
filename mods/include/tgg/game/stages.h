/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Stages with code of their own: the game tier (tgg/game/tier.h), since a
 * stage's code is the game's StageData.
 *
 * A stage a mod adds is in its manifest's "content" (its base, file, art and
 * music), and plays its base's code: a stage made by editing a vanilla stage's
 * file needs nothing more. For new behavior, give the stage the game's own
 * StageData (melee/gr/types.h): its callbacks, joints, and load and start
 * hooks.
 *
 *     #include <melee/gr/grlast.h>
 *     #include <melee/gr/types.h>
 *
 *     static StageData lava_rise;
 *     TGG_STAGE("lava-rise", lava_rise);
 *
 *     static void init(void)
 *     {
 *         lava_rise = grNLa_StageData;       // Final Destination's, then our own start
 *         lava_rise.on_start = lava_start;
 *     }
 *     TGG_INIT(init);
 *
 * The game reads it once every TGG_INIT has run. Its stage kind and file are
 * the stage's own, whatever the StageData says.
 */
#ifndef TGG_GAME_STAGES_H
#define TGG_GAME_STAGES_H

#include "tgg/game/tier.h"

/**
 * Gives the stage `id` (a stage in this mod's manifest "content") the
 * StageData `data`, a variable of the mod's.
 */
#define TGG_STAGE(id, data) TGG_RECORD_(TGG_KIND_CONTENT, "stage:" id, &(data))

#endif
