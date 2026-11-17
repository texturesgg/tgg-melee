/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_RANDOM_H
#define TGG_TGG_RANDOM_H

#include "tgg/version.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A roll of the game's random numbers: 0 to `n` - 1 (`n` from 1). Rolls back
 * with the match.
 * (write, sim, from any sim event, since 1.0)
 */
int tgg_random(int n);

/**
 * A roll of the game's random numbers: at least 0 and below 1. Rolls back with
 * the match.
 * (write, sim, from any sim event, since 1.0)
 */
float tgg_random_float(void);

#ifdef __cplusplus
}
#endif

#endif
