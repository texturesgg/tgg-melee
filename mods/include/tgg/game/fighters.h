/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Fighters: asking which fighter a fighter is.
 *
 *     if (tgg_fighter_is(fp, Ft_Kind_Zelda)) { ... }
 *
 * Mods can add fighters, each with a base: a clone of Zelda has its own kind
 * (fp->kind is a number from 0x22 up) and behaves as Zelda everywhere the game
 * asks. So ask the same way: tgg_fighter_is(fp, Ft_Kind_Zelda), or
 * FT_CODE(fp->kind) == Ft_Kind_Zelda, or switch (FT_CODE(fp->kind)). Comparing
 * fp->kind itself is false for the clone, and the mod build warns where a mod
 * does it. fp->kind is still the fighter's own number: what to store, and what
 * the game's per-fighter tables are indexed by.
 */
#ifndef TGG_GAME_FIGHTERS_H
#define TGG_GAME_FIGHTERS_H

#include "tgg/game/tier.h"

#include <stdbool.h>

#include <melee/ft/types.h>

/* Whether the fighter is `kind` or a fighter a mod added that behaves as it */
static inline bool tgg_fighter_is(const Fighter* fp, FighterKind kind)
{
    return fp != NULL && FT_CODE(fp->kind) == (int) kind;
}

#endif
