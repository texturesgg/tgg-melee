/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Events that hand mods the game's own structures: the game tier
 * (tgg/game/tier.h). Subscribe with TGG_ON, as to the events in tgg/events.h.
 */
#ifndef TGG_GAME_EVENTS_H
#define TGG_GAME_EVENTS_H

#include "tgg/events.h"
#include "tgg/game/tier.h"

#ifdef __cplusplus
extern "C" {
#endif

/* As the game declares them (sysdolphin/baselib/forward.h, dolphin/pad.h). */
typedef struct HSD_PadStatus HSD_PadStatus;
typedef struct PADStatus PADStatus;

/**
 * Every controller port's input for this logic frame, as the pad_read event
 * passes it: two arrays of four, indexed by port, in the game's own memory.
 * Change what they hold and the frame runs on your values.
 * See https://textures.gg/docs/mods/latest/reference/events#pad_read
 */
typedef struct tgg_pads {
    /** What the frame uses, HSD_PadMasterStatus (sysdolphin/baselib/
     * controller.h): buttons, and sticks and triggers both as raw units and
     * from -1 to 1 (0 to 1 for triggers), already clamped and scaled. After
     * every subscriber the game works `trigger`, `release` and `repeat` out
     * again from `button`, so set `button` and leave those. */
    HSD_PadStatus* status;
    /** The controller reports `status` was made from (PADStatus, dolphin/
     * pad.h): the pad queue entry the game just read, where UCF reads raw
     * sticks. The game doesn't process it again, so set `status` as well,
     * or make it from the report with tgg_pad_process. */
    PADStatus* raw;
} tgg_pads;

/** The game tier's events, as TGG_EVENT_LIST lists the stable ones */
#define TGG_GAME_EVENT_LIST(X)                                                 \
    /* The game read its controllers for this logic frame, in any scene:     \
     * each port's input may be replaced before anything acts on it. */       \
    X(SIM, pad_read, (tgg_pads* pads), (pads))

/** Event `pad_read` (SIM): each logic frame, in every scene, right after the
 * game reads its controllers and before anything acts on them. `pads` points
 * at every port's state: change it and the frame runs on your input (a
 * recording, a remote player's). After every subscriber the game works out
 * `trigger`, `release` and `repeat` again from `button`. It is part of the
 * simulation and runs again for each frame a rollback re-runs, so keep what a
 * subscriber counts in TGG_STATE. See https://textures.gg/docs/mods/latest/reference/events#pad_read */
typedef void tgg_event_pad_read_fn(tgg_pads* pads);

#define TGG_EVENT_TYPE_(phase, name, params, args)                              \
    _Static_assert(__builtin_types_compatible_p(tgg_event_##name##_fn, void params), \
        "tgg_event_" #name "_fn doesn't match TGG_GAME_EVENT_LIST");
TGG_GAME_EVENT_LIST(TGG_EVENT_TYPE_)
#undef TGG_EVENT_TYPE_

/**
 * Makes a port's state from a controller report as the game does when it
 * reads one: the sticks and triggers clamped, the stick directions added to
 * the buttons, the -1 to 1 values worked out. For a mod that has only reports
 * (a remote player's, a recorded controller's): in pad_read, set
 * `pads->raw[port]` and call tgg_pad_process(&pads->status[port],
 * &pads->raw[port]). It leaves `last_button`, `trigger`, `release` and
 * `repeat`, which the game works out after pad_read. A report's `err` counts
 * as in the game's read: PAD_ERR_TRANSFER keeps the port's last state, and
 * any other error (no controller) releases it.
 * See https://textures.gg/docs/mods/latest/reference/events#pad_read
 */
void tgg_pad_process(HSD_PadStatus* status, const PADStatus* raw);

#ifdef __cplusplus
}
#endif

#endif
