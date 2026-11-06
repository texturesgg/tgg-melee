/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Reading the controllers each logic frame, and the pad_read event
 * (tgg/events.h) right after: the scene loop (gmscene.c) calls
 * host_pads_read where the game calls lb_800198E0, which takes the oldest
 * report from the pad queue into HSD_PadMasterStatus.
 *
 * Subscribers may change each port's status and the report it was made
 * from. Where one changes `button`, the edges are worked out again as the
 * game does when it reads a report, from the button state before the read:
 * `trigger` and `release` from `last_button`, and `repeat` and its count
 * from the count before the read.
 *
 * tgg_pad_process (tgg/events.h) makes a port's state from a report a
 * subscriber has, as the game's read does (HSD_PadProcessReport).
 */
#include <melee/lb/lb_0195.h>
#include <sysdolphin/baselib/controller.h>

#include "host.h"
#include "tgg/emit.h"

static void redo_edges(HSD_PadStatus* mp, s32 count_before)
{
    const PadLibData* lib = &HSD_PadLibData;
    mp->trigger = mp->button & (mp->last_button ^ mp->button);
    mp->release = mp->last_button & (mp->last_button ^ mp->button);
    if (mp->last_button ^ mp->button) {
        mp->repeat = mp->trigger;
        mp->repeat_count = lib->repeat_start;
    } else if ((mp->repeat_count = count_before - 1) != 0) {
        mp->repeat = 0;
    } else {
        mp->repeat = mp->button;
        mp->repeat_count = lib->repeat_interval;
    }
}

void host_pads_read(void)
{
    s32 count_before[4];
    for (int port = 0; port < 4; port++) {
        count_before[port] = HSD_PadMasterStatus[port].repeat_count;
    }
    lb_800198E0();
    host_replay_pad();

    PadLibData* lib = &HSD_PadLibData;
    const int newest = lib->qread == 0 ? lib->qnum - 1 : lib->qread - 1;
    tgg_pads pads = { HSD_PadMasterStatus, lib->queue[newest].stat };
    u32 read[4];
    for (int port = 0; port < 4; port++) {
        read[port] = HSD_PadMasterStatus[port].button;
    }
    tgg_emit_pad_read(&pads);
    for (int port = 0; port < 4; port++) {
        if (HSD_PadMasterStatus[port].button != read[port]) {
            redo_edges(&HSD_PadMasterStatus[port], count_before[port]);
        }
    }
}

void tgg_pad_process(HSD_PadStatus* status, const PADStatus* raw)
{
    HSD_PadProcessReport(status, raw);
}
