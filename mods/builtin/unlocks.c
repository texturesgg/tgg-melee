/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg.unlocks: a new save starts with every character, stage, unlockable
 * and trophy flag unlocked, a built-in module on by default. TGG_UNLOCK_ALL=0
 * turns it off, for players who want to unlock things by playing.
 *
 * It runs after the game sets up a save from scratch (a memory card with no
 * save, or erasing it) with the game's own unlock-everything calls, the ones
 * its debug build runs. A save that was loaded keeps what it has. It touches
 * only save data, but like every built-in module it counts toward the mod-set
 * id: peers with it on and off don't match, because nothing proves a save
 * can't reach play.
 */
#define TGG_BUILTIN_MODULE unlocks
#include "tgg/builtin.h"

#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_16F1.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/types.h>

/* gmMainLib_8015F600(1, _) resets the main save block, the one holding the
 * unlocks. */
static void after_save_reset(int block, int from_card)
{
    (void) from_card;
    if (block != 1) {
        return;
    }
    gmMainLib_GetCardData()->save_data.x186C = 0xFF; /* unlocked features */
    gm_80164F18();                                   /* characters */
    gm_8016468C();                                   /* stages */
    gm_8017297C();                                   /* unlockables */
    gm_801741FC();                                   /* trophies */
}
TGG_AFTER(gmMainLib_8015F600, after_save_reset);

TGG_BUILTIN("tgg.unlocks", "1.0.0", "TGG_UNLOCK_ALL");
