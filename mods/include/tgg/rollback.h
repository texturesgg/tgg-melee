/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Rollback: the port saves the simulation's state before every logic frame of
 * a match, and a mod can put it back to an earlier frame and have the frames
 * since run again with other input. Rollback netplay is built on it:
 *
 *     static void init(void)
 *     {
 *         tgg_rollback_init(8);
 *     }
 *     TGG_INIT(init);
 *
 *     // Before each logic frame, outside the simulation
 *     static void on_advance(tgg_advance* adv)
 *     {
 *         int wrong = receive_inputs();      // the oldest frame guessed wrong
 *         if (wrong >= 0) {
 *             tgg_rollback(wrong);           // re-run from there, now
 *         }
 *         if (too_far_ahead(adv->frame)) {
 *             adv->hold = 1;                 // wait for the other side
 *         }
 *         tgg_rollback_confirm(last_frame_with_every_input());
 *     }
 *     TGG_ON(advance, on_advance);
 *
 *     // In the simulation: every run of a frame, re-runs included
 *     static void on_pads(tgg_pads* pads)
 *     {
 *         set_inputs(pads, tgg_frame());     // the best input known for it
 *     }
 *     TGG_ON(pad_read, on_pads);
 *
 * Re-runs happen inside one displayed frame: no drawing, no sound, no
 * PRESENT events, and tgg_resim() is nonzero. pad_read runs for every re-run
 * frame, so a mod hands each frame the input it now knows.
 *
 * Docs: https://textures.gg/docs/mods/latest/native/rollback
 */
#ifndef TGG_ROLLBACK_H
#define TGG_ROLLBACK_H

#include "tgg/mod.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/** The most frames tgg_rollback_init keeps. */
#define TGG_ROLLBACK_MAX 30

/** What tgg_rollback returns when it can't roll back. */
enum {
    /** Rollback isn't on (tgg_rollback_init), or no match is running. */
    TGG_ROLLBACK_OFF = -1,
    /** Called outside the advance event. */
    TGG_ROLLBACK_NOT_NOW = -2,
    /** The frame hasn't run yet. */
    TGG_ROLLBACK_NOT_RUN = -3,
    /** The frame is older than the frames kept, already confirmed
     * (tgg_rollback_confirm), or before a frame that waited for the display
     * (a load at a match's start), which can't be run again. */
    TGG_ROLLBACK_TOO_OLD = -4,
};

/**
 * Turns rollback on: from the next match on, the port saves the simulation's
 * state before every logic frame of a match and keeps the last `frames` (1 to
 * TGG_ROLLBACK_MAX), so a rollback can go back that far. 0 turns it off from
 * the next match on. A frame is saved by the pages of the game's memory it
 * writes, about 200 (800 KB), in about 0.15 ms. Call it from TGG_INIT, or
 * any time outside a match, such as when a netplay session starts, so
 * matches without it run as they always do. The last call wins. Returns the
 * frames kept.
 * See https://textures.gg/docs/mods/latest/native/rollback#turning-it-on
 */
int tgg_rollback_init(int frames);
#endif

/**
 * The current match's frame: how many logic frames the match ran before this
 * one, so 0 is its first. In simulation code it's the frame being run,
 * re-runs included; in the advance event (and other presentation code) it's
 * the next frame to run. -1 outside a match, or when rollback is off. It
 * counts every logic frame, the game's own pause included, and is
 * the same on every machine that plays the match.
 * See https://textures.gg/docs/mods/latest/native/rollback#frames
 */
int tgg_frame(void);

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * Rolls back to `frame`: before the next frame runs, the port restores the
 * state saved before `frame` ran and runs `frame` and every frame after it
 * again, up to the frame before the next one, within the same displayed
 * frame. Each re-run calls pad_read, with tgg_resim() nonzero, where the mod
 * gives the frame its corrected input. Call it from the advance event; if it
 * is called more than once before a frame, the oldest frame wins. Returns 0,
 * or a TGG_ROLLBACK_* value when it can't (and nothing happens).
 * See https://textures.gg/docs/mods/latest/native/rollback#rolling-back
 */
int tgg_rollback(int frame);
#endif

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * Says the input of every frame up to `frame` is final: they will never be
 * rolled back. The port can then report on them for good (the replay check
 * compares a frame with the console only once it's final), and holds the end
 * of a match until its last frame is confirmed, since a corrected input could
 * still change how it ends. A mod that turns rollback on confirms frames as it
 * learns their input. Calls with an older frame do nothing.
 * See https://textures.gg/docs/mods/latest/native/rollback#confirming-frames
 */
void tgg_rollback_confirm(int frame);
#endif

/**
 * The newest frame that is final: it and every frame before it will never
 * run again, either confirmed (tgg_rollback_confirm) or older than the
 * frames kept. INT_MAX when rollback isn't on in this match, or outside a
 * match: then every frame is final once it has run. For presentation code
 * that reports on frames for good, such as a mod that writes a replay: call
 * it from the advance event, before the next frame runs.
 * See https://textures.gg/docs/mods/latest/native/rollback#final-frames
 */
int tgg_frame_final(void);

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * The checksum of the simulation after `frame` ran, from its latest run, for
 * two machines to compare: the frame counter, the RNG seed, each fighter's and
 * each item's state, and every TGG_STATE variable (as synctest checks). Sets
 * `*sum` and returns 0 while the port still has it (the last 256 frames),
 * else returns -1. Compare a frame's checksum once it's confirmed: before
 * that, a rollback can still change it.
 * See https://textures.gg/docs/mods/latest/native/rollback#checksums
 */
int tgg_frame_checksum(int frame, uint64_t* sum);

#define TGG_FRAME_PARTS 5
#define TGG_FRAME_PARTS_MODS 32

/**
 * A frame's checksum in its parts, to find where two machines' simulations
 * differ once their checksums do: `part` holds the frame counter's, the RNG
 * seed's, the fighters', the items' and every mod's TGG_STATE together, in
 * that order, and `mod_id` and `mod_sum` the last apart, one per mod that has
 * state another game compares (display mods' isn't), in the order the mods
 * registered it.
 */
typedef struct tgg_frame_parts {
    uint64_t part[TGG_FRAME_PARTS];
    int mods;
    char mod_id[TGG_FRAME_PARTS_MODS][65];
    uint64_t mod_sum[TGG_FRAME_PARTS_MODS];
} tgg_frame_parts;

/**
 * The parts of the checksum tgg_frame_checksum gives for `frame`. Fills `*out`
 * and returns 0 while the port still has the frame, else returns -1.
 * See https://textures.gg/docs/mods/latest/native/rollback#checksums
 */
int tgg_frame_checksum_parts(int frame, tgg_frame_parts* out);
#endif

#ifdef __cplusplus
}
#endif

#endif
