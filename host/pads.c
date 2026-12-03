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
 * Under rollback (rollback.c) each first run records the reports it read,
 * and its re-runs read the same, so a port no mod plays gets the same input
 * every time.
 *
 * tgg_pad_process (tgg/events.h) makes a port's state from a report a
 * subscriber has, as the game's read does (HSD_PadProcessReport).
 */
#include <melee/lb/lb_0195.h>
#include <sysdolphin/baselib/controller.h>

#include <string.h>

#include "host.h"
#include "tgg_mods.h"
#include "tgg/internal/emit.h"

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
    /* A logic frame starts here: scripts' state as its bytes would rebuild it */
    tgg_scripts_frame();
    s32 count_before[4];
    for (int port = 0; port < 4; port++) {
        count_before[port] = HSD_PadMasterStatus[port].repeat_count;
    }
    PadLibData* lib = &HSD_PadLibData;
    /* A re-run reads the reports its first run read (host/rollback.c), from a
     * queue that holds just them */
    const PADStatus* rerun = host_rollback_rerun_report();
    if (rerun != NULL) {
        memcpy(lib->queue[lib->qread].stat, rerun, sizeof(lib->queue[0].stat));
        lib->qcount = 1;
        lib->qwrite = (u8) ((lib->qread + 1) % lib->qnum);
    }
    lb_800198E0();
    const int newest = lib->qread == 0 ? lib->qnum - 1 : lib->qread - 1;
    host_rollback_record_report(lib->queue[newest].stat);
    u32 read[4];
    u32 read_last[4];
    for (int port = 0; port < 4; port++) {
        read[port] = HSD_PadMasterStatus[port].button;
        read_last[port] = HSD_PadMasterStatus[port].last_button;
    }
    host_replay_pad();
    for (int port = 0; port < 4; port++) {
        if (HSD_PadMasterStatus[port].button != read[port] ||
            HSD_PadMasterStatus[port].last_button != read_last[port])
        {
            redo_edges(&HSD_PadMasterStatus[port], count_before[port]);
            read[port] = HSD_PadMasterStatus[port].button;
            read_last[port] = HSD_PadMasterStatus[port].last_button;
        }
    }

    tgg_pads pads = { HSD_PadMasterStatus, lib->queue[newest].stat };
    tgg_emit_pad_read(&pads);
    if (host_online_css()) {
        /* Online, on the character select: this game's controller drives its own door */
        host_online_pads();
    }
    if (host_rollback_guessing()) {
        /* TGG_ROLLBACK_TEST=<n>,guess: a frame's first run plays each port's
         * input of the frame before, as netplay guesses a remote player's,
         * and the re-runs play the real one */
        static HSD_PadStatus real_status[4];
        static PADStatus real_raw[4];
        for (int port = 0; port < 4; port++) {
            const HSD_PadStatus status = HSD_PadMasterStatus[port];
            const PADStatus raw = pads.raw[port];
            HSD_PadMasterStatus[port].button = real_status[port].button;
            HSD_PadMasterStatus[port].stickX = real_status[port].stickX;
            HSD_PadMasterStatus[port].stickY = real_status[port].stickY;
            HSD_PadMasterStatus[port].subStickX = real_status[port].subStickX;
            HSD_PadMasterStatus[port].subStickY = real_status[port].subStickY;
            HSD_PadMasterStatus[port].analogL = real_status[port].analogL;
            HSD_PadMasterStatus[port].analogR = real_status[port].analogR;
            HSD_PadMasterStatus[port].nml_stickX = real_status[port].nml_stickX;
            HSD_PadMasterStatus[port].nml_stickY = real_status[port].nml_stickY;
            HSD_PadMasterStatus[port].nml_subStickX = real_status[port].nml_subStickX;
            HSD_PadMasterStatus[port].nml_subStickY = real_status[port].nml_subStickY;
            HSD_PadMasterStatus[port].nml_analogL = real_status[port].nml_analogL;
            HSD_PadMasterStatus[port].nml_analogR = real_status[port].nml_analogR;
            pads.raw[port] = real_raw[port];
            real_status[port] = status;
            real_raw[port] = raw;
        }
    }
    for (int port = 0; port < 4; port++) {
        if (HSD_PadMasterStatus[port].button != read[port] ||
            HSD_PadMasterStatus[port].last_button != read_last[port])
        {
            redo_edges(&HSD_PadMasterStatus[port], count_before[port]);
        }
    }
}

_Static_assert(sizeof(HSD_PadData) * HOST_PAD_QUEUE_MAX <= sizeof(((HostPadQueue*) 0)->data),
               "HostPadQueue is too small");

void host_pads_queue_save(HostPadQueue* q)
{
    const PadLibData* lib = &HSD_PadLibData;
    q->qread = lib->qread;
    q->qwrite = lib->qwrite;
    q->qcount = lib->qcount;
    q->reset = lib->reset_switch;
    const size_t n = lib->qnum < HOST_PAD_QUEUE_MAX ? lib->qnum : HOST_PAD_QUEUE_MAX;
    memcpy(q->data, lib->queue, n * sizeof(HSD_PadData));
}

void host_pads_queue_load(const HostPadQueue* q)
{
    PadLibData* lib = &HSD_PadLibData;
    lib->qread = q->qread;
    lib->qwrite = q->qwrite;
    lib->qcount = q->qcount;
    lib->reset_switch = q->reset;
    const size_t n = lib->qnum < HOST_PAD_QUEUE_MAX ? lib->qnum : HOST_PAD_QUEUE_MAX;
    memcpy(lib->queue, q->data, n * sizeof(HSD_PadData));
}

void tgg_pad_process(HSD_PadStatus* status, const PADStatus* raw)
{
    HSD_PadProcessReport(status, raw);
}
