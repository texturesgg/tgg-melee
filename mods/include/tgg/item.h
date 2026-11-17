/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_ITEM_H
#define TGG_TGG_ITEM_H

#include "tgg/version.h"
#include "tgg/gen/handles.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The item's kind, the game's own number for it, or -1 for TGG_NO_ITEM.
 * (read, sim, since 1.0)
 */
int tgg_item_kind(tgg_item item);

/**
 * The item's position, x.
 * (read, sim, since 1.0)
 */
float tgg_item_x(tgg_item item);

/**
 * The item's position, y.
 * (read, sim, since 1.0)
 */
float tgg_item_y(tgg_item item);

/**
 * The fighter holding or that last threw the item, or TGG_NO_FIGHTER.
 * (read, sim, since 1.0)
 */
tgg_fighter tgg_item_owner(tgg_item item);

#ifdef __cplusplus
}
#endif

#endif
