/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_GEN_HANDLES_H
#define TGG_TGG_GEN_HANDLES_H

#include "tgg/version.h"
#include <stdint.h>

/**
 * A fighter: player slot * 2 + 1 for the follower of a pair (Nana). The same
 * number on every machine, and safe to keep in TGG_STATE. A handle whose
 * fighter is gone is no fighter: the calls that take one check it.
 */
typedef int32_t tgg_fighter;
#define TGG_NO_FIGHTER ((tgg_fighter) -1)

/**
 * A player: its slot, 0 to 5. The same number on every machine, and safe to
 * keep in TGG_STATE.
 */
typedef int32_t tgg_player;
#define TGG_NO_PLAYER ((tgg_player) -1)

/**
 * An item: a number the port gives each item when it appears in a match,
 * counting up from 1 in the order the game makes them. The same on every
 * machine, and safe to keep in TGG_STATE. A handle whose item is gone is no
 * item: the calls that take one check it.
 */
typedef int32_t tgg_item;
#define TGG_NO_ITEM ((tgg_item) -1)

#endif
