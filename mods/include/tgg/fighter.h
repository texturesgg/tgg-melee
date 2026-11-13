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

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** A fighter: player slot * 2 + 1 for the follower. TGG_NO_FIGHTER is none. */
typedef int32_t tgg_fighter;

#define TGG_NO_FIGHTER ((tgg_fighter) -1)

/**
 * The fighter in player slot `port` (0 to 5), the follower of the pair when
 * `follower` is nonzero, or TGG_NO_FIGHTER when there isn't one now.
 */
tgg_fighter tgg_fighter_at(int port, int follower);

/** The fighter's player slot (0 to 5), or -1 for TGG_NO_FIGHTER. */
int tgg_fighter_port(tgg_fighter fighter);

/** Nonzero for the follower of a pair (Nana). */
int tgg_fighter_follower(tgg_fighter fighter);

#ifdef __cplusplus
}
#endif

/* What the fighter is doing: the curated layer's reads (docs/curated.md) */
#include "tgg/gen/fighter.h"

#endif
