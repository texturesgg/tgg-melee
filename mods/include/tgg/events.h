/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-melee events: named points in the game where it calls into mods. A mod
 * subscribes with a record, type-checked against the event:
 *
 *     static void on_damage(Fighter_GObj* gobj, tgg_damage* dmg)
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
 * A const pointer parameter is for reading. A pointer to a tgg_* struct may
 * be changed, and each subscriber sees the previous one's change.
 */
#ifndef TGG_EVENTS_H
#define TGG_EVENTS_H

#include "tgg/mod.h"

#ifdef __cplusplus
extern "C" {
#endif

/* As the game declares them (sysdolphin/baselib/forward.h, melee/ft/forward.h,
 * melee/mn/forward.h). */
typedef struct HSD_GObj HSD_GObj;
typedef struct HSD_GObj Fighter_GObj;
typedef struct StartMeleeData StartMeleeData;

/* Damage about to be added to a fighter's percent. */
typedef struct tgg_damage {
    /* The percent to add; 0 cancels it. */
    float amount;
    /* The object whose hit dealt it (a fighter, an item, a stage hazard), or
     * NULL for damage that isn't a hit, such as a timed effect's. */
    HSD_GObj* source;
} tgg_damage;

/* A fighter's control and C-stick this frame, as the game read them from the
 * controller (or a computer player), each axis -1 to 1. */
typedef struct tgg_input {
    float stick_x, stick_y;
    float cstick_x, cstick_y;
} tgg_input;

/* A tilt turn that hasn't turned yet, checked for a dashback. */
typedef struct tgg_turn {
    /* Nonzero makes it a smash turn: the fighter turns now and dashes back if
     * its stick still points the new way. */
    int smash;
} tgg_turn;

/* The game's own input checks a mod may overrule. */
typedef enum tgg_check_kind {
    /* In hitlag, a stick past the SDI magnitude moves the fighter if it moved
     * within the SDI window. pass is the window test. */
    TGG_CHECK_SDI,
    /* The same on a shield in hitlag, along the floor, from the x axis alone. */
    TGG_CHECK_SHIELD_SDI,
    /* In tumble, a sideways stick past the threshold ends it if it crossed
     * within the window. pass is the window test. */
    TGG_CHECK_TUMBLE_FALL,
    /* In the crouch's release, the stick no longer held down enough: pass is
     * the stick above the threshold. */
    TGG_CHECK_SQUAT_RELEASE,
    /* Shield held, a stick down drops through a platform: pass is the stick
     * at or below the threshold. */
    TGG_CHECK_PLATFORM_DROP,
} tgg_check_kind;

typedef struct tgg_check {
    tgg_check_kind kind;
    /* What the game decided; a subscriber may change it. */
    int pass;
} tgg_check;

/* Every event: its phase, name, parameters and arguments. */
#define TGG_EVENT_LIST(X)                                                      \
    /* Each logic frame, before the game's objects run, in every scene. */    \
    X(SIM, tick, (void), ())                                                   \
    /* Once per displayed frame, before the next one starts. */               \
    X(PRESENT, frame, (void), ())                                              \
    /* A match (any mode) is set up, before its first frame. */               \
    X(SIM, match_start, (const StartMeleeData* data), (data))                  \
    /* A match scene is leaving, after GAME! or a quit. */                    \
    X(SIM, match_end, (void), ())                                              \
    /* A fighter appears: at the start of a match, and after each KO. */      \
    X(SIM, fighter_spawn, (Fighter_GObj* gobj), (gobj))                        \
    /* A fighter's input was read this frame and is about to be acted on:    \
     * its sticks may be changed, and each subscriber sees the previous one's \
     * change. The fighter's state and input timers are already set. */      \
    X(SIM, fighter_input, (Fighter_GObj* gobj, tgg_input* input), (gobj, input)) \
    /* After a fighter's update each frame. */                                \
    X(SIM, fighter_update, (Fighter_GObj* gobj), (gobj))                       \
    /* A fighter in a tilt turn that hasn't turned yet checks its input: its  \
     * facing is already the direction it is turning to, and the turn state   \
     * and animation are as the game left them this frame. */                 \
    X(SIM, fighter_turn, (Fighter_GObj* gobj, tgg_turn* turn), (gobj, turn))   \
    /* The game is about to decide one of its input checks (tgg_check_kind), at \
     * the point it does so: its earlier conditions have held, its fighter's   \
     * input and timers are as the game sees them. */                          \
    X(SIM, fighter_check, (Fighter_GObj* gobj, tgg_check* check), (gobj, check)) \
    /* Before damage is added to a fighter's percent. Changing the amount     \
     * changes the percent added; knockback still comes from the hit. Damage  \
     * the game ignores (while the fighter can't take it) isn't reported. */  \
    X(SIM, fighter_damage, (Fighter_GObj* gobj, tgg_damage* dmg), (gobj, dmg))  \
    /* After that damage was added, with what was added. */                    \
    X(SIM, fighter_damaged, (Fighter_GObj* gobj, const tgg_damage* dmg), (gobj, dmg))

#define TGG_EVENT_TYPE_(phase, name, params, args) typedef void tgg_event_##name##_fn params;
TGG_EVENT_LIST(TGG_EVENT_TYPE_)
#undef TGG_EVENT_TYPE_

#define TGG_ON(event, fn)                                                      \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&(fn)),             \
        tgg_event_##event##_fn*), "TGG_ON: " #fn " must have the type of the " \
        #event " event");                                                      \
    TGG_RECORD_(TGG_KIND_EVENT, #event, fn)

/* Nonzero from match_start until match_end. */
int tgg_in_match(void);

#ifdef __cplusplus
}
#endif

#endif
