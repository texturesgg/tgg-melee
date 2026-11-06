/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Rollback for mods (tgg/rollback.h): the scene loop runs each logic frame
 * through host_logic_frame, which keeps a ring of saved states in a match
 * and runs earlier frames again when a mod asks.
 *
 * Every logic frame, in every scene:
 *   1. The frame boundary (in a match with rollback on): the disc, ARAM and
 *      memory card work the last frame started is finished and delivered,
 *      and the alarms that are due fire (host_io_drain). So no request is
 *      in flight when a state is saved, and a request a frame posts is
 *      complete before the next frame starts, on every machine and in every
 *      re-run, whatever the disc's speed.
 *   2. The advance event (PRESENT): a mod reads its network, may ask for a
 *      rollback (tgg_rollback) and may hold the frame.
 *   3. A rollback, if one was asked for: the state saved before the frame
 *      asked for is restored, and each frame from it up to this one runs
 *      again as a re-run (tgg_resim() nonzero), each from its own boundary,
 *      with the controller reports its first run read.
 *   4. The state is saved, and the frame runs, with interrupts and alarms
 *      held: GX callbacks wait for the end of the frame, alarms fire only at
 *      the boundary, and the only completions inside the frame are the ones
 *      the game waits for (an ARAM copy, a disc read at a wait point,
 *      host_io_wait), each in the same place on every run.
 *   5. The frame's checksum is kept for tgg_frame_checksum.
 *
 * What a restore leaves as it is, because it belongs to the world outside the
 * simulation: the controller queue the poll alarm fills, the alarms
 * themselves, and the video interface's frame buffer state.
 *
 * The RNG seed: presentation (particles, sound) draws from the game's RNG
 * too, between logic frames and a different number of times on each machine.
 * With rollback on, each frame starts from the seed the frame before it
 * left, so those draws never reach the simulation.
 *
 * TGG_ROLLBACK_TEST=<n>: every frame of a match rolls back n frames and runs
 * them again with the same input, and each re-run's checksum is compared
 * with the frame's first run. It turns rollback on for n + 1 frames.
 */
#include <melee/gm/gmvs.h>
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/random.h>
#include <sysdolphin/baselib/video.h>

#include <aurora/aurora.h>
#include <dolphin/os.h>
#include <dolphin/vi.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "host.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/emit.h"
#include "tgg/rollback.h"
#include "tgg_mods.h"

#define SUMS 256

typedef struct Sum {
    int frame;
    uint64_t part[HOST_SUM_PARTS];
} Sum;

static struct {
    int window;  /* states kept; 0 is off */
    int test;    /* TGG_ROLLBACK_TEST */
    int active;  /* saving states in this match */
    int frame;   /* the frame being run, or the next to run */
    int request; /* the frame a mod asked to roll back to, or INT_MAX */
    int in_advance;
    int barrier;   /* the oldest frame whose saved state can be restored */
    int confirmed; /* the newest frame a mod confirmed */
    HostState* ring[TGG_ROLLBACK_MAX + 1];
    int ring_frame[TGG_ROLLBACK_MAX + 1];
    /* The controller reports each frame's first run read, for its re-runs */
    PADStatus reports[TGG_ROLLBACK_MAX + 1][4];
    const PADStatus* rerun_report;
    Sum sums[SUMS];
    Sum first[SUMS]; /* TGG_ROLLBACK_TEST: each frame's first run */
    /* Saved with the state: the seed the last frame left */
    u32 sim_seed;
    /* Statistics */
    unsigned rollbacks, reruns, max_depth, mismatches, display_waits;
    unsigned saves;
    uint64_t save_ns, restore_ns, rerun_ns;
    size_t state_bytes;
} rb = { .request = INT_MAX, .confirmed = -1 };

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000000ull + (uint64_t) ts.tv_nsec;
}

static int slot(int frame)
{
    return frame % (rb.window + 1);
}

int tgg_rollback_init(int frames)
{
    if (frames < 1) {
        frames = 1;
    } else if (frames > TGG_ROLLBACK_MAX) {
        frames = TGG_ROLLBACK_MAX;
    }
    if (rb.active) {
        fprintf(stderr, "rollback: tgg_rollback_init does nothing during a match\n");
        return rb.window;
    }
    if (frames > rb.window) {
        rb.window = frames;
    }
    return rb.window;
}

int tgg_frame(void)
{
    return rb.active ? rb.frame : -1;
}

int tgg_rollback(int frame)
{
    if (rb.window == 0 || !rb.active) {
        return TGG_ROLLBACK_OFF;
    }
    if (!rb.in_advance) {
        return TGG_ROLLBACK_NOT_NOW;
    }
    if (frame >= rb.frame) {
        return TGG_ROLLBACK_NOT_RUN;
    }
    if (frame < rb.frame - rb.window || frame < rb.barrier || frame <= rb.confirmed ||
        rb.ring_frame[slot(frame)] != frame)
    {
        return TGG_ROLLBACK_TOO_OLD;
    }
    if (frame < rb.request) {
        rb.request = frame;
    }
    return 0;
}

void tgg_rollback_confirm(int frame)
{
    if (frame > rb.confirmed) {
        rb.confirmed = frame;
    }
}

int tgg_frame_checksum(int frame, uint64_t* sum)
{
    const Sum* s = &rb.sums[(unsigned) frame % SUMS];
    if (!rb.active || frame < 0 || s->frame != frame) {
        return -1;
    }
    uint64_t h = 0xcbf29ce484222325ull;
    for (int i = 0; i < HOST_SUM_PARTS; i++) {
        h = (h ^ s->part[i]) * 0x100000001b3ull;
    }
    *sum = h;
    return 0;
}

int host_rollback_final_frame(void)
{
    if (rb.window == 0 || !rb.active) {
        return INT_MAX;
    }
    return rb.confirmed;
}

bool host_rollback_enabled(void)
{
    return rb.window != 0;
}

/* The controller reports: a first run records what it read, a re-run reads
 * the same (host_pads_read) */
const PADStatus* host_rollback_rerun_report(void)
{
    return rb.rerun_report;
}

void host_rollback_record_report(const PADStatus* report)
{
    if (rb.active && rb.window != 0 && !tgg_resim()) {
        memcpy(rb.reports[slot(rb.frame)], report, sizeof(rb.reports[0]));
    }
}

static void init(void)
{
    static int done;
    if (done) {
        return;
    }
    done = 1;
    const char* test = getenv("TGG_ROLLBACK_TEST");
    if (test != NULL && atoi(test) > 0) {
        rb.test = atoi(test);
        if (rb.test > TGG_ROLLBACK_MAX - 1) {
            rb.test = TGG_ROLLBACK_MAX - 1;
        }
        tgg_rollback_init(rb.test + 1);
    }
    if (rb.window != 0) {
        host_state_add_extra(&rb.sim_seed, sizeof rb.sim_seed);
        fprintf(stderr, "rollback: on, %d frames kept%s\n", rb.window,
                rb.test != 0 ? " (rollback test)" : "");
    }
}

/* What a restore leaves as it is: the world outside the simulation */
typedef struct Live {
    HostPadQueue pads;
    HostAlarms alarms;
    HSD_VIInfo vi;
} Live;

static void live_save(Live* live)
{
    host_pads_queue_save(&live->pads);
    host_alarms_save(&live->alarms);
    live->vi = HSD_VIData;
}

static void live_load(const Live* live)
{
    host_pads_queue_load(&live->pads);
    host_alarms_load(&live->alarms);
    HSD_VIData = live->vi;
}

static void save_state(int frame)
{
    const uint64_t t = now_ns();
    HostState** s = &rb.ring[slot(frame)];
    if (*s == NULL) {
        *s = host_state_new();
    }
    host_state_save(*s);
    rb.ring_frame[slot(frame)] = frame;
    rb.state_bytes = host_state_bytes(*s);
    rb.save_ns += now_ns() - t;
    rb.saves++;
}

static void keep_sum(Sum* sums, int frame)
{
    Sum* s = &sums[(unsigned) frame % SUMS];
    s->frame = frame;
    host_state_checksum(s->part, NULL);
}

/* One run of a frame: from the seed the frame before left, interrupts and
 * alarms held */
static void run(void (*frame_fn)(void), int frame)
{
    rb.frame = frame;
    *HSD_RandSeedPtr = rb.sim_seed;
    host_hold_interrupts(true);
    host_hold_alarms(true);
    const u32 retrace = VIGetRetraceCount();
    frame_fn();
    host_hold_alarms(false);
    host_hold_interrupts(false);
    if (VIGetRetraceCount() != retrace) {
        /* The frame waited for the display (a load): the retrace moved state
         * the host keeps, so no earlier frame can be run again */
        rb.display_waits++;
        rb.barrier = frame + 1;
    }
    rb.sim_seed = *HSD_RandSeedPtr;
    keep_sum(rb.sums, frame);
}

static void compare_test(int frame)
{
    const Sum* first = &rb.first[(unsigned) frame % SUMS];
    const Sum* again = &rb.sums[(unsigned) frame % SUMS];
    if (first->frame != frame) {
        return;
    }
    for (int i = 0; i < HOST_SUM_PARTS; i++) {
        if (first->part[i] != again->part[i]) {
            if (rb.mismatches < 20) {
                fprintf(stderr, "rollback test: frame %d: %s differ after a re-run\n", frame,
                        host_sum_names[i]);
            }
            rb.mismatches++;
            break;
        }
    }
}

/* Runs frames `from` up to the frame before rb.frame again. Returns 0 if the
 * scene left during them (a corrected input ended the match sooner). */
static int roll_back(int from, void (*frame_fn)(void), int (*leaving)(void))
{
    const int end = rb.frame;
    const uint64_t t0 = now_ns();
    static Live live;
    live_save(&live);
    host_state_restore(rb.ring[slot(from)]);
    live_load(&live);
    rb.restore_ns += now_ns() - t0;
    rb.rollbacks++;
    if ((unsigned) (end - from) > rb.max_depth) {
        rb.max_depth = (unsigned) (end - from);
    }
    tgg_mods_set_resim(true);
    int left = 0;
    for (int f = from; f < end; f++) {
        if (f != from) {
            host_io_drain();
            save_state(f);
        }
        /* The controller reports the first run read, in a queue of their
         * own; the live queue goes back after the frame */
        static HostPadQueue queue;
        host_pads_queue_save(&queue);
        rb.rerun_report = rb.reports[slot(f)];
        run(frame_fn, f);
        rb.rerun_report = NULL;
        host_pads_queue_load(&queue);
        rb.reruns++;
        if (rb.test != 0) {
            compare_test(f);
        }
        if (leaving()) {
            rb.frame = f + 1;
            left = 1;
            break;
        }
    }
    tgg_mods_set_resim(false);
    if (!left) {
        rb.frame = end;
    }
    rb.rerun_ns += now_ns() - t0;
    return !left;
}

/* The advance event; returns nonzero to hold the frame */
static int advance(void)
{
    tgg_advance adv = { .frame = tgg_frame(), .hold = 0 };
    rb.in_advance = 1;
    tgg_emit_advance(&adv);
    rb.in_advance = 0;
    return adv.hold;
}

/* Runs the rollback a mod asked for, if any; 0 if the scene left in it */
static int pending_rollback(void (*frame_fn)(void), int (*leaving)(void))
{
    if (rb.request == INT_MAX) {
        return 1;
    }
    const int from = rb.request;
    rb.request = INT_MAX;
    return roll_back(from, frame_fn, leaving);
}

int host_logic_frame(void (*frame_fn)(void), int (*leaving)(void))
{
    init();
    if (rb.window == 0 || !tgg_in_match()) {
        if (rb.active) {
            rb.active = 0;
            host_archives_tick(0);
        }
        if (advance()) {
            HSD_PadFlushQueue(HSD_PAD_FLUSH_QUEUE_LEAVE1);
            return 0;
        }
        frame_fn();
        return 1;
    }
    if (!rb.active) {
        /* The match's first frame */
        rb.active = 1;
        rb.frame = 0;
        rb.barrier = 0;
        rb.confirmed = -1;
        rb.request = INT_MAX;
        rb.sim_seed = *HSD_RandSeedPtr;
        for (int i = 0; i <= TGG_ROLLBACK_MAX; i++) {
            rb.ring_frame[i] = -1;
        }
        for (int i = 0; i < SUMS; i++) {
            rb.sums[i].frame = -1;
            rb.first[i].frame = -1;
        }
    }
    host_io_drain();
    if (rb.test != 0) {
        tgg_rollback_confirm(rb.frame - rb.test - 1);
    }
    host_replay_commit(rb.confirmed);
    if (advance()) {
        HSD_PadFlushQueue(HSD_PAD_FLUSH_QUEUE_LEAVE1);
        return 0;
    }
    if (rb.test != 0 && rb.frame - rb.test >= rb.barrier) {
        rb.in_advance = 1;
        tgg_rollback(rb.frame - rb.test);
        rb.in_advance = 0;
    }
    if (!pending_rollback(frame_fn, leaving)) {
        return 1;
    }
    host_archives_tick((unsigned) rb.window + 2);
    save_state(rb.frame);
    const int frame = rb.frame;
    run(frame_fn, frame);
    if (rb.test != 0) {
        rb.first[(unsigned) frame % SUMS] = rb.sums[(unsigned) frame % SUMS];
    }
    rb.frame = frame + 1;
    /* The match is over: the scene doesn't leave it before the mod has
     * confirmed its last frame, which a corrected input could still change */
    while (leaving() && rb.confirmed < frame && rb.test == 0) {
        host_io_drain();
        host_replay_commit(rb.confirmed);
        if (advance() && rb.request == INT_MAX) {
            usleep(1000);
            continue;
        }
        if (rb.request == INT_MAX) {
            /* The mod let the frame go without confirming it */
            break;
        }
        if (!pending_rollback(frame_fn, leaving)) {
            break;
        }
        if (!leaving()) {
            break;
        }
    }
    return 1;
}

void host_rollback_report(void)
{
    if (rb.window == 0) {
        return;
    }
    const double ms = 1e-6;
    fprintf(stderr,
            "rollback: %u rollbacks, %u frames re-run, deepest %u; state %.1f MB, save %.2f ms, "
            "restore %.2f ms on average; %u frames waited for the display\n",
            rb.rollbacks, rb.reruns, rb.max_depth, (double) rb.state_bytes / (1 << 20),
            rb.saves != 0 ? (double) rb.save_ns * ms / rb.saves : 0.0,
            rb.rollbacks != 0 ? (double) rb.restore_ns * ms / rb.rollbacks : 0.0,
            rb.display_waits);
    if (rb.test != 0) {
        fprintf(stderr, "rollback test: %u frames re-run, %u mismatched\n", rb.reruns,
                rb.mismatches);
    }
}
