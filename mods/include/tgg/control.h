/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Driving the game from a mod: starting it straight into a match or a game
 * mode, and frame
 * control (pause, single step, speed).
 *
 *     static void init(void)
 *     {
 *         static tgg_match match;
 *         tgg_match_defaults(&match);
 *         ...
 *         tgg_boot_match(&match);
 *     }
 *     TGG_INIT(init);
 *
 * Frame control changes when logic frames run, never what a frame does, so
 * the simulation comes out the same at any speed. Call it from presentation
 * code (the frame event).
 *
 * Docs: https://textures.gg/docs/mods/latest/native/game-control
 */
#ifndef TGG_CONTROL_H
#define TGG_CONTROL_H

#include "tgg/match.h"
#include "tgg/mod.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Starts the game straight into a VS match set up as `match` says: its rules
 * and its players (tgg/match.h, as the match_start event hands it). No opening, title or menus; a home with no save makes one
 * without a button press. The game copies `match`, and uses it as given, in
 * place of what the character and stage selects and the saved rules would
 * set. After the match the game goes on to its results and menus as usual.
 *
 * Call it from TGG_INIT; once the game has started it does nothing. If more
 * than one mod calls it, the last call wins, and TGG_BOOT_MATCH set in the
 * environment wins over every mod. The log says which.
 *
 * See https://textures.gg/docs/mods/latest/native/game-control#starting-a-match
 */
void tgg_boot_match(const tgg_match* match);

/**
 * Starts the game in game mode `mode` (a `TGG_MODE_*`, tgg/mode.h)
 * instead of the opening and the title: `TGG_MODE_MENU` is the main menu,
 * `TGG_MODE_VS` VS mode's character select, `TGG_MODE_TRAINING` Training
 * mode's. The game goes there as it would after Start on the title: the
 * unlock checks run, and a waiting challenger comes first. `TGG_MODE_TITLE`
 * skips only the opening. A home with no save makes one without a button
 * press; a save is loaded as usual. It applies to every boot, a reset's too.
 *
 * Call it from TGG_INIT; once the game has started it does nothing. If more
 * than one mod calls it, the last call wins, and a boot match wins over it.
 *
 * See https://textures.gg/docs/mods/latest/native/game-control#starting-in-a-game-mode
 */
void tgg_boot_mode(int mode);

/**
 * Pauses the simulation (nonzero) or lets it go on (0). While paused, no
 * logic frame runs, so nothing in the game moves, but the game keeps
 * drawing the scene and the frame event keeps running, once per displayed
 * frame. Not the game's own pause: no pause screen, and nothing a
 * replay or a peer could see.
 * See https://textures.gg/docs/mods/latest/native/game-control#frame-control
 */
void tgg_pause(int paused);

/** Nonzero while tgg_pause holds the simulation. */
int tgg_paused(void);

/**
 * While paused, runs `frames` more logic frames, one per displayed frame,
 * then holds again. Steps add up. Does nothing while not paused.
 * See https://textures.gg/docs/mods/latest/native/game-control#frame-control
 */
void tgg_step(int frames);

/**
 * Runs the game at `speed` times real time, from 1/16 to 4: 0.5 is half
 * speed, 2 twice as fast. Faster than 1 runs several logic frames per
 * displayed frame, as the game does to catch up after a slow frame; slower
 * spaces them out. Sound effects play at their own speed. 1 is the default.
 * See https://textures.gg/docs/mods/latest/native/game-control#frame-control
 */
void tgg_set_speed(float speed);

/** The speed tgg_set_speed set. */
float tgg_speed(void);

/**
 * Runs the next `frames` logic frames as fast as the machine can, offline: a
 * replay player skipping to minute 6. Each is drawn without being shown, as
 * a re-run is, over as many displayed frames as it takes (about 12 ms of
 * each); `advance` comes before each, `frame` once per displayed frame, and
 * snapshots asked for on the way are taken. Replaces a fast forward under
 * way; 0 stops one. Does nothing during a netplay session, or outside a
 * match. See https://textures.gg/docs/mods/latest/native/game-control#fast-forward
 */
void tgg_fast_forward(int frames);

/** The logic frames a fast forward has left to run, 0 for none. */
int tgg_fast_forwarding(void);

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * Holds the game's saves to the memory card (`hold` nonzero), or lets them go
 * (0). Holding first finishes a save being written; while any mod holds, a
 * save the game makes waits, and the last hold let go makes it. Holds add up:
 * let go of each one. For a mod that changes the save in memory for a while
 * (a session's unlocks) and puts it back before the game writes it.
 * See https://textures.gg/docs/mods/latest/native/game-control#saves
 */
void tgg_save_hold(int hold);
#endif

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * Asks that matches start the same wherever they're played (`fresh` nonzero),
 * or lets go (0). The game carries a little stage state from one match to the
 * next: Princess Peach's Castle's wind and Kongo Jungle's log bridge. While
 * any mod asks, a match starts with them as a freshly booted game has them, as
 * Slippi does. A session (and any match with rollback on) always does. For a
 * mod that records matches or plays them back. Asks add up: let go of each one.
 * See https://textures.gg/docs/mods/latest/native/game-control#matches-that-start-the-same
 */
void tgg_match_start_fresh(int fresh);
#endif

#ifdef __cplusplus
}
#endif

#endif
