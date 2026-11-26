/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Snapshots: the whole simulation saved and loaded on demand, for save
 * states, taking over from a replay, and rewinding one.
 *
 *     static tgg_snapshot* saved;
 *
 *     static void on_frame(void)                      // presentation code
 *     {
 *         if (pressed_save) {
 *             tgg_snapshot_free(saved);
 *             saved = tgg_snapshot_save();
 *         } else if (pressed_load && saved != NULL) {
 *             tgg_snapshot_load(saved);
 *         }
 *     }
 *
 * A snapshot holds what rollback restores: the game's memory, ARAM, the
 * archives it loaded, the sound code's state and every mod's TGG_STATE. Not
 * the controllers' queue, alarms, the display, or pause and speed, which stay
 * as they are. Snapshots share what they have in common, so keeping one a
 * second for a minute costs what changed in that minute, not 60 copies.
 *
 * Offline only: while a netplay session is on, both save and load refuse.
 * See https://textures.gg/docs/mods/latest/native/game-control#snapshots
 */
#ifndef TGG_SNAPSHOT_H
#define TGG_SNAPSHOT_H

#include "tgg/mod.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tgg_snapshot tgg_snapshot;

/** Why tgg_snapshot_load refused. */
enum {
    TGG_SNAPSHOT_OK = 0,
    /** A netplay session is on. */
    TGG_SNAPSHOT_ONLINE = 1,
    /** The snapshot is of another match, or no match is on. */
    TGG_SNAPSHOT_OTHER_MATCH = 2,
    /** NULL, or a snapshot that couldn't be saved. */
    TGG_SNAPSHOT_INVALID = 3,
};

/**
 * Saves the simulation at the next boundary between logic frames (before the
 * next one runs, or on the next displayed frame while paused), from
 * presentation code: `frame`, `advance`, a screen. Returns the snapshot, which
 * holds the state from then on, or NULL (and why in the log) outside a match
 * or during a netplay session. Free it with tgg_snapshot_free.
 */
tgg_snapshot* tgg_snapshot_save(void);

/**
 * Loads `s` at the next boundary between logic frames, as tgg_snapshot_save
 * saves: the next logic frame runs from it, and the `snapshot_loaded` event
 * comes. 0, or a TGG_SNAPSHOT_* reason it won't. A snapshot loads only into
 * the match it was saved in. Loading one saved the same frame is fine: the
 * save happens first.
 */
int tgg_snapshot_load(const tgg_snapshot* s);

/** Frees `s` (NULL does nothing), including one not saved yet. */
void tgg_snapshot_free(tgg_snapshot* s);

/** The memory every live snapshot takes together, in bytes. */
size_t tgg_snapshot_bytes(void);

#ifdef __cplusplus
}
#endif

#endif
