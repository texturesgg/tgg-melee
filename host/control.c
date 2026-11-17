/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Frame control (tgg/control.h): pause, single step and speed, for mods;
 * holding the game's saves (tgg_save_hold) and matches that start the same
 * (tgg_match_start_fresh), at the end.
 *
 * The scene loop (gmscene.c) runs one logic frame for each controller report
 * in the pad queue, which a periodic alarm on the OS clock fills once per
 * 1/60 s of game time, then draws the scene and waits for the retrace (VI).
 *
 * - Speed scales the game's OS clock (aurora's timescale): at 2 the alarm fills
 *   the queue twice per retrace and the loop runs two logic frames before it
 *   draws, as it does to catch up after a slow frame; at 0.5 the loop waits
 *   two retraces for each. The queue holds five reports, so the speed stops
 *   at 4. Under TGG_SYNC_DISC=1 the clock moves with the retrace count and
 *   100 us per read (sdk/clock.cpp), so below 1 the loop waits on reads,
 *   and runs slower than asked.
 * - Paused, the loop runs no logic frame and draws the scene again each
 *   retrace, so the window and the frame event go on. The queue is cut to
 *   its newest report each time, so nothing piles up to run at once when the
 *   pause ends. A step waits for a report and runs one frame.
 *
 * Neither changes what a logic frame does, only when it runs.
 */
#include <sysdolphin/baselib/controller.h>
#include <melee/lb/lb_0195.h>
#include <melee/lb/lbcardgame.h>

#include <aurora/aurora.h>

#include <stdio.h>

#include "host.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/control.h"

#define MIN_SPEED (1.0f / 16)
#define MAX_SPEED 4.0f

static struct {
    int paused;
    int steps;
    float speed;
} control = { .speed = 1.0f };

void tgg_pause(int paused)
{
    control.paused = paused != 0;
    if (!control.paused) {
        control.steps = 0;
    }
}

int tgg_paused(void)
{
    return control.paused;
}

void tgg_step(int frames)
{
    if (control.paused && frames > 0) {
        control.steps += frames;
    }
}

void tgg_set_speed(float speed)
{
    if (!(speed >= MIN_SPEED)) {
        speed = MIN_SPEED;
    } else if (speed > MAX_SPEED) {
        speed = MAX_SPEED;
    }
    control.speed = speed;
    aurora_set_timescale(speed);
}

float tgg_speed(void)
{
    return control.speed;
}

int host_frame_control(void)
{
    if (!control.paused) {
        return -1;
    }
    if (control.steps == 0) {
        /* Paused, a snapshot loads now, so the next drawing shows it */
        host_snapshots_boundary();
        HSD_PadFlushQueue(HSD_PAD_FLUSH_QUEUE_LEAVE1);
        return 0;
    }
    control.steps--;
    while (lb_80019894() == 0) {
        lb_800195D0();
    }
    HSD_PadFlushQueue(HSD_PAD_FLUSH_QUEUE_LEAVE1);
    return 1;
}

/* ---- Saves held (tgg_save_hold) ------------------------------------------ */

static struct {
    int holds;
    int waiting; /* the game saved while held */
} saves;

void tgg_save_hold(int hold)
{
    if (hold) {
        if (saves.holds++ == 0) {
            lb_8001CDB4(); /* a save being written finishes first */
        }
        return;
    }
    if (saves.holds > 0 && --saves.holds == 0) {
        host_saves_frame();
    }
}

int tgg_in_match(void);

/* The save that waited, once nothing holds saves and the card is set up: a
 * hold can end between a scene's reset and its card loading (a netplay
 * session closing as the game leaves a match), and the game can't save then */
void host_saves_frame(void)
{
    if (saves.holds == 0 && saves.waiting && !tgg_in_match() && lbCardGame_Enabled()) {
        saves.waiting = 0;
        printf("saves: writing the save that waited\n");
        lbCardGame_SaveChanges();
    }
}

/* ---- Matches that start the same (tgg_match_start_fresh) ----------------- */

static int fresh_asks;

void tgg_match_start_fresh(int fresh)
{
    if (fresh) {
        fresh_asks++;
    } else if (fresh_asks > 0) {
        fresh_asks--;
    }
}

int host_match_start_fresh(void)
{
    return fresh_asks > 0 || host_online() || host_rollback_enabled() || host_replay_enabled();
}

int host_save_held(void)
{
    if (saves.holds == 0) {
        return false;
    }
    if (!saves.waiting) {
        printf("saves: a mod is holding saves, so this one waits\n");
    }
    saves.waiting = 1;
    return true;
}
