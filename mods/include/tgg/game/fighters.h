/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Fighters: asking which fighter a fighter is.
 *
 *     if (FT_CODE(fp->kind) == Ft_Kind_Zelda) { ... }
 *
 * Mods can add fighters, each with a base: a clone of Zelda has its own kind
 * (fp->kind is a number from 0x22 up) and behaves as Zelda everywhere the game
 * asks. So ask the same way: FT_CODE(fp->kind) == Ft_Kind_Zelda, or
 * switch (FT_CODE(fp->kind)), or by handle, tgg_fighter_behaves_as. Comparing
 * fp->kind itself is false for the clone, and the mod build warns where a mod
 * does it. fp->kind is still the fighter's own number: what to store, and what
 * the game's per-fighter tables are indexed by.
 */
#ifndef TGG_GAME_FIGHTERS_H
#define TGG_GAME_FIGHTERS_H

#include "tgg/game/tier.h"

#include <melee/ft/types.h>

#endif
