/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Between the stable API's handles and the game's own structures: the game
 * tier (tgg/game/tier.h). A game-tier mod uses the stable calls and events
 * too, and turns what they hand it into the game's types here.
 *
 *     static void on_update(tgg_fighter f)
 *     {
 *         Fighter* fp = GET_FIGHTER(tgg_fighter_gobj(f));
 *         ...
 *     }
 *     TGG_ON(fighter_update, on_update);
 */
#ifndef TGG_GAME_BRIDGE_H
#define TGG_GAME_BRIDGE_H

#include "tgg/fighter.h"
#include "tgg/game/tier.h"
#include "tgg/match.h"

#ifdef __cplusplus
extern "C" {
#endif

/* As the game declares them (sysdolphin/baselib/forward.h, melee/mn/forward.h). */
typedef struct HSD_GObj HSD_GObj;
typedef struct StartMeleeData StartMeleeData;

/** The fighter's object, or NULL when there's no such fighter now. */
HSD_GObj* tgg_fighter_gobj(tgg_fighter fighter);

/** The fighter an object is, or TGG_NO_FIGHTER when it isn't a fighter. */
tgg_fighter tgg_fighter_of(HSD_GObj* gobj);

/**
 * Fills `data` from `match`: every field the console's bytes hold, and the
 * callbacks its flags ask for (TGG_MATCH_NO_PAUSE); the rest as
 * gm_SetupRulesDefaults sets them.
 */
void tgg_match_to_game(const tgg_match* match, StartMeleeData* data);

/** Fills `match` from `data`: the reverse of tgg_match_to_game. */
void tgg_match_from_game(tgg_match* match, const StartMeleeData* data);

#ifdef __cplusplus
}
#endif

#endif
