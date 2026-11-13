/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-melee events: named points in the game where it calls into mods. A mod
 * subscribes with a record, type-checked against the event:
 *
 *     static void on_damage(tgg_fighter fighter, tgg_damage* dmg)
 *     {
 *         dmg->amount *= 1.5f;
 *     }
 *     TGG_ON(fighter_damage, on_damage);
 *
 * Subscribers run in mod load order, which puts a mod after the mods it
 * depends on. Subscriptions are fixed when the mods load.
 *
 * SIM events run inside the logic tick, and again when the port re-runs
 * frames after a rollback: they're part of the simulation, so a subscriber
 * keeps its state in game memory or TGG_STATE and draws randomness from the
 * game's RNG. PRESENT events run once per displayed frame and never while
 * frames are re-run, so a mod that only logs or draws uses them and never
 * thinks about rollback.
 *
 * Docs: https://textures.gg/docs/mods/latest/events
 *
 * A const pointer parameter is for reading. A pointer to a tgg_* struct may
 * be changed, and each subscriber sees the previous one's change.
 */
#ifndef TGG_EVENTS_H
#define TGG_EVENTS_H

#include "tgg/fighter.h"
#include "tgg/match.h"
#include "tgg/mod.h"

/* The events, their structs and subscriber types: written from
 * mods/api/curated.json */
#include "tgg/gen/events.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TGG_EVENT_TYPE_(phase, name, params, args)                              \
    _Static_assert(__builtin_types_compatible_p(tgg_event_##name##_fn, void params), \
        "tgg_event_" #name "_fn doesn't match TGG_EVENT_LIST");
TGG_EVENT_LIST(TGG_EVENT_TYPE_)
#undef TGG_EVENT_TYPE_

/**
 * Subscribes `fn` to the event named `event` (`tick`, `fighter_damage`, ...).
 * The compiler checks `fn` against the event's type, tgg_event_<event>_fn.
 *
 * Subscribers run in mod load order, and each sees the previous one's changes
 * to a tgg_* struct. A const pointer is for reading. SIM events run inside the
 * logic tick and again after a rollback, so keep state in game memory or
 * TGG_STATE; PRESENT events run once per displayed frame and never during a
 * re-run. Subscriptions are fixed when the mod loads. A subscriber that
 * changes the game counts like any code mod toward the mod-set id players
 * compare for netplay.
 *
 * @code
 * static void on_damage(tgg_fighter fighter, tgg_damage* dmg)
 * {
 *     dmg->amount *= 1.5f;
 * }
 * TGG_ON(fighter_damage, on_damage);
 * @endcode
 *
 * See https://textures.gg/docs/mods/latest/events
 */
#define TGG_ON(event, fn)                                                      \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&(fn)),             \
        tgg_event_##event##_fn*), "TGG_ON: " #fn " must have the type of the " \
        #event " event");                                                      \
    TGG_RECORD_(TGG_KIND_EVENT, #event, fn)

/**
 * Nonzero from the match_start event until the match_end event, so while a
 * match scene is running. Use it in `tick` to skip the menus.
 * See https://textures.gg/docs/mods/latest/events#match_end
 */
int tgg_in_match(void);

#ifdef __cplusplus
}
#endif

#endif
