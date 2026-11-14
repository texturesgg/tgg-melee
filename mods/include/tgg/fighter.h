/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Fighters, by handle.
 *
 *     static void on_spawn(tgg_fighter f)
 *     {
 *         tgg_log("P%d spawned%s", tgg_fighter_port(f) + 1,
 *                 tgg_fighter_follower(f) ? " (Nana)" : "");
 *     }
 *     TGG_ON(fighter_spawn, on_spawn);
 *
 * A tgg_fighter names a fighter by its player slot and whether it's the
 * follower of a pair (Nana): the same number on every machine, and safe to
 * keep in TGG_STATE. A handle whose fighter is gone is no fighter: the
 * calls that take one check it, and say so.
 */
#ifndef TGG_FIGHTER_H
#define TGG_FIGHTER_H

/* tgg_fighter, tgg_player and tgg_item */
#include "tgg/gen/handles.h"

/* What the fighter is doing: the curated layer's reads (docs/curated.md) */
#include "tgg/gen/fighter.h"

#endif
