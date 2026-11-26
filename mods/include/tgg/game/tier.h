/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The game tier. Every header in tgg/game/ includes this: a source file that
 * includes one is compiled against this game's layout, carries its layout id
 * as a record, and loads only on a game with the same layout.
 *
 * A mod without any of tgg/game/ and without the game's own headers is a
 * stable-tier mod: built once, it loads on any game with its API version and
 * target, across decomp syncs. The build decides the tier from what a mod
 * includes and says why (https://textures.gg/docs/mods/latest/native/tiers).
 */
#ifndef TGG_GAME_TIER_H
#define TGG_GAME_TIER_H

#if defined(TGG_STABLE_BUILD)
#error "tgg/game/ is the game tier, and this mod is built as stable (its manifest says \"tier\": \"stable\", or the build found no game header in it)"
#endif

#include "tgg/mod.h"

#if !defined(TGG_RUNTIME)
#include "tgg/game/layout.h" /* written by the port's build: TGG_GAME_LAYOUT */

#include <stdbool.h>

/* The game's bool is an int, as in MSL; a one-byte bool moves the fields of
 * every game struct after it. The SDK defines bool as int for game-tier
 * builds, and C23, where bool is a keyword, can't be used. */
_Static_assert(sizeof(bool) == 4, "build with the SDK's definitions and -std=gnu17");

TGG_RECORD_(TGG_KIND_GAME_ABI, TGG_GAME_LAYOUT, 0);
#endif

#endif
