/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The session: the games playing together. Offline it's a session of one, and
 * everything here works the same way, so a mod written against it plays
 * offline and online with no netplay code of its own.
 *
 *     static void party_frame(void)               // a shared screen's frame
 *     {
 *         for (int p = 0; p < tgg_session_players(); p++) {
 *             if (tgg_session_menu_input(p) & TGG_MENU_ACCEPT) {
 *                 picked[p] = cursor[p];
 *             }
 *         }
 *         if (all_picked()) {
 *             tgg_match match = make_match(tgg_session_random() % 6);
 *             tgg_match_play(&match);
 *         }
 *     }
 *
 * Shared code is a shared screen's `frame` (tgg_screen.shared) and a match.
 * It runs the same way on every game: from the same inputs, with the same
 * random numbers, so it decides the same things. Keep its state in TGG_STATE
 * or in variables only shared code writes, and draw in `draw`, which isn't
 * shared.
 *
 * A netplay mod (tgg.netplay) provides the session; other mods only use the
 * calls above the provider section.
 *
 * Docs: https://textures.gg/docs/mods/latest/guides/screens#shared-screens
 */
#ifndef TGG_SESSION_H
#define TGG_SESSION_H

#include "tgg/match.h"
#include "tgg/mod.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The most games a session can ever hold, for sizing arrays. A session's
 * provider (tgg.netplay) may carry fewer: tgg_session_players() is the count. */
#define TGG_SESSION_MAX 8

/** How many games play together: 1 offline. */
int tgg_session_players(void);

/** This game's place in the session, from 0; 0 is the host. 0 offline. */
int tgg_session_me(void);

/**
 * Player `player`'s menu input this tick, as TGG_MENU_* bits (tgg/input.h),
 * the same on every game. In a shared screen's frame. Offline, player 0's is
 * this machine's (tgg_menu_input) and the others' are 0.
 */
uint32_t tgg_session_menu_input(int player);

/**
 * Player `player`'s name, for showing: the Name Tag they picked on the
 * character select, else the name their game set with tgg_session_set_name,
 * else NULL (show "P2" and so on). Each game's own goes to the others. A tag
 * in kana, which the port's font can't draw, counts as none.
 */
const char* tgg_session_name(int player);

/**
 * This game's player's name when they pick no Name Tag: their textures.gg
 * name, say. NULL or "" for none. The port copies it.
 */
void tgg_session_set_name(const char* name);

/**
 * The session's shared random numbers: the same sequence on every game, as
 * long as only shared code draws from them, the same number of times.
 */
uint32_t tgg_session_random(void);

/**
 * Starts a VS match set up as `match` says, on every game in the session: the
 * one call a mod makes to start a match, offline or online. From a screen;
 * in a session, from a shared screen's frame, where every game calls it with
 * the same `match`. The screen's `frame` doesn't run again until it comes
 * back when the match ends, as with tgg_screen_play_match. From a shared
 * screen online, the match starts once every game's check of the scripts'
 * state agrees, and a match that can't start ends the mode. Returns 0, or -1
 * when no screen is shown or the session can't start one.
 */
int tgg_match_play(const tgg_match* match);

/* ---- For netplay mods ---------------------------------------------------- */

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * What a netplay mod gives the port while a session is open. The port runs
 * shared screens in lockstep over it: each game sends its menu input a few
 * ticks ahead, and a shared frame runs once every player's input for that
 * tick is in.
 */
typedef struct tgg_session_provider {
    /** Games in the session, 2 to TGG_SESSION_MAX. */
    int (*players)(void);
    /** This game's place, from 0; 0 is the host. */
    int (*me)(void);
    /** A seed every game agrees on for this session. */
    uint32_t (*seed)(void);
    /** Sends this game's menu input for `tick` to every game. */
    void (*send_input)(uint32_t tick, uint32_t menu);
    /** Every player's input for `tick` into `out` (players() of them), this
     * game's own included: 1 when all are in, else 0. */
    int (*inputs)(uint32_t tick, uint32_t* out);
    /** Starts `match` on every game; every game calls it with the same
     * match. 0, or -1. */
    int (*play_match)(const tgg_match* match);
    /** Sends `len` bytes (up to 400) of the port's own to every other game,
     * which get them, in order, through tgg_session_posted. 0, or -1. */
    int (*post)(const void* data, int len);
    /** The host: the game's own menus (VS mode's character and stage selects)
     * set up `match`, which loads next; every game plays it, the
     * others through tgg_session_match_offered. It's called from the game's
     * VS mode, in simulation code: send what it queues on the next displayed
     * frame. 0, or -1. */
    int (*offer_match)(const tgg_match* match);
    /** The seed of the match offer_match or tgg_session_match_offered started:
     * every game sets the game's random numbers to it as it enters the match,
     * at the same point in the game's flow, before the stage draws any. */
    uint32_t (*match_seed)(void);
} tgg_session_provider;

/**
 * A netplay mod opened a session (`provider`) or closed it (NULL). One at a
 * time: returns 0, or -1 while another provider's session is open.
 */
int tgg_session_provide(const tgg_session_provider* provider);

/** A netplay mod passes on another game's post (`from`, its place). */
void tgg_session_posted(int from, const void* data, int len);

/** A netplay mod passes on the host's offer_match on every other game: the
 * game plays `match` next, through its own menus. */
void tgg_session_match_offered(const tgg_match* match);
#endif

#ifdef __cplusplus
}
#endif

#endif
