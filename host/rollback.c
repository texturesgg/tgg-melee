/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Rollback for mods (tgg/rollback.h): the scene loop runs each logic frame
 * through host_logic_frame, which keeps a ring of saved states in a match
 * and runs earlier frames again when a mod asks.
 *
 * Every logic frame, in every scene:
 *   1. The frame boundary (in every match, rollback on or not): the disc, ARAM and
 *      memory card work the last frame started is finished and delivered,
 *      and the alarms that are due fire (host_io_drain). So no request is
 *      in flight when a state is saved, and a request a frame posts is
 *      complete before the next frame starts, on every machine and in every
 *      re-run, whatever the disc's speed.
 *      The sound mixer runs here too, as many 5 ms mixer frames as the logic
 *      frames so far call for: the game's sound code decides things the
 *      simulation reads (a voice free or not, a random pan), so it keeps
 *      time with the logic frames, and a re-run runs it again silently.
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
 * ARAM holds simulation state as well (the files the game streams into it),
 * and a restore undoes the copies into it since the state was saved (aram.c).
 *
 * What a restore leaves as it is, because it belongs to the world outside the
 * simulation: the controller queue the poll alarm fills, the alarms
 * themselves, and the video interface's frame buffer state.
 *
 * The RNG seed: presentation (particles, sound) draws from the game's RNG
 * too, between logic frames and a different number of times on each machine.
 * In a match each frame starts from the seed the frame before it left, so
 * those draws never reach the simulation.
 *
 * Steps 1, 4 (without the save) and the seed apply to every match: the
 * simulation's timing is the logic frame's on every machine, offline too, so a
 * replay or input script plays the same game however loaded the machine is.
 * Steps 3 and 5's saves are only for a match that started with rollback on.
 *
 * TGG_ROLLBACK_COPY=1 saves whole states instead of the pages written.
 * TGG_ROLLBACK_SUMS=<file> writes each confirmed frame's checksum parts.
 * TGG_ROLLBACK_KEEP=<n> turns rollback on, keeping n frames, without a mod.
 * TGG_ROLLBACK_TEST=<n>: every frame of a match rolls back n frames and runs
 * them again with the same input, and each re-run's checksum is compared
 * with the frame's first run. It turns rollback on for n + 1 frames. With
 * ",guess" (TGG_ROLLBACK_TEST=7,guess) a frame's first run plays each port's
 * input of the frame before instead, as netplay guesses, and only the re-runs
 * play the real input: each re-run is compared with the frame's first re-run,
 * and the replay check shows the corrections are whole. The report says how
 * many re-runs were compared, so a run that compared none can't pass.
 * With ",hold" every seventh frame is held for a displayed frame first, as
 * netplay holds one; with ",sparse" only every fifth frame rolls back, so
 * frames run once and frames run again mix, as on two machines.
 *
 * Drawing: the game's drawing writes a little state the next frame reads (the
 * camera, whether a fighter is on screen), so every logic frame is drawn
 * exactly once, as on a console: one logic frame per displayed frame, each
 * re-run frame drawn without being shown, and what a held displayed frame's
 * drawing writes undone (host_draw_begin, host_draw_end).
 */
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/random.h>
#include <sysdolphin/baselib/video.h>

#include <dolphin/os.h>
#include <dolphin/vi.h>

#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "host.h"
#include "platform.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/internal/emit.h"
#include "tgg/rollback.h"
#include "tgg_mods.h"

#define SUMS 256

typedef struct Sum {
    int frame;
    uint64_t part[HOST_SUM_PARTS];
    /* TGG_ROLLBACK_SUMS: each TGG_STATE variable's own hash */
    uint64_t state[16];
    /* The mod state part by mod (tgg_frame_checksum_parts) */
    int mods;
    const char* mod_id[TGG_FRAME_PARTS_MODS];
    size_t mod_id_len[TGG_FRAME_PARTS_MODS];
    uint64_t mod_sum[TGG_FRAME_PARTS_MODS];
} Sum;

static struct {
    int window;  /* states kept; 0 is off */
    int env_window; /* the least TGG_ROLLBACK_KEEP or TGG_ROLLBACK_TEST keeps */
    int test;    /* TGG_ROLLBACK_TEST */
    int guess;   /* and its first runs guess the input */
    int hold_test; /* and it holds a frame now and then */
    int sparse;    /* and rolls back only every fifth frame */
    int held;    /* this displayed frame ran no logic frame */
    int ran;     /* this displayed frame ran a logic frame */
    int drawing_held;
    HostTrackSave* draw_save;
    HostState* draw_copy;
    unsigned held_draws;
    int active;  /* a match is running on the frame boundary */
    int saving;  /* and saving states (rollback was on when it started) */
    int frame;   /* the frame being run, or the next to run */
    int request; /* the frame a mod asked to roll back to, or INT_MAX */
    int in_advance;
    int barrier;   /* the oldest frame whose saved state can be restored */
    int confirmed; /* the newest frame a mod confirmed */
    /* Each frame's save: by what changed (track.c) where the platform can
     * watch writes, else a whole copy */
    int tracked;
    unsigned match; /* host_match_number() of the match it runs */
    HostTrackSave* ring[TGG_ROLLBACK_MAX + 1];
    HostState* copies[TGG_ROLLBACK_MAX + 1];
    int ring_frame[TGG_ROLLBACK_MAX + 1];
    uint64_t ring_aram[TGG_ROLLBACK_MAX + 1]; /* the ARAM log's mark at each save */
    /* The controller reports each frame's first run read, for its re-runs */
    PADStatus reports[TGG_ROLLBACK_MAX + 1][4];
    const PADStatus* rerun_report;
    Sum sums[SUMS];
    Sum first[SUMS]; /* TGG_ROLLBACK_TEST: each frame's first run */
    /* Saved with the state: the seed the last frame left */
    u32 sim_seed;
    /* What frames' first runs and the boundaries did outside the game's own
     * state, by kind (host_io_counts) */
    unsigned io_frames[HOST_IO_KINDS], io_boundaries[HOST_IO_KINDS];
    unsigned aram_undone;
    /* Statistics */
    unsigned rollbacks, reruns, max_depth, mismatches, compared, display_waits;
    unsigned saves;
    uint64_t save_ns, restore_ns, rerun_ns;
    size_t state_bytes;
} rb = { .request = INT_MAX, .confirmed = -1 };

/* TGG_ROLLBACK_SUMS */
static FILE* sums_file;
/* init ran: the environment is read */
static int initialized;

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

/* The seed the last frame left is part of the state (rollback, snapshots) */
static void keep_seed(void)
{
    static int kept;
    if (!kept) {
        kept = 1;
        host_state_add_extra(&rb.sim_seed, sizeof rb.sim_seed);
    }
}

int tgg_rollback_init(int frames)
{
    if (frames < 0) {
        frames = 0;
    } else if (frames > TGG_ROLLBACK_MAX) {
        frames = TGG_ROLLBACK_MAX;
    }
    if (rb.active) {
        fprintf(stderr, "rollback: tgg_rollback_init does nothing during a match\n");
        return rb.window;
    }
    /* TGG_ROLLBACK_KEEP and TGG_ROLLBACK_TEST keep it on */
    const int before = rb.window;
    rb.window = frames > rb.env_window ? frames : rb.env_window;
    if (initialized && rb.window != before) {
        if (rb.window != 0) {
            fprintf(stderr, "rollback: on from the next match, %d frames kept\n", rb.window);
        } else {
            fprintf(stderr, "rollback: off from the next match\n");
        }
    }
    return rb.window;
}

int tgg_frame(void)
{
    return rb.active && rb.saving ? rb.frame : -1;
}

int tgg_rollback(int frame)
{
    if (!rb.active || !rb.saving) {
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

/* TGG_ROLLBACK_SUMS=<file>: each confirmed frame's checksum, part by part,
 * and each TGG_STATE variable's, one line per frame, for comparing two
 * machines' runs. A display or offline mod's variables are marked "local/":
 * another machine may not have the mod, so they aren't compared (nor in the
 * checksum) */
static int sums_written = -1;

static void write_sums(void)
{
    for (int f = sums_written + 1; f <= rb.confirmed; f++) {
        const Sum* s = &rb.sums[(unsigned) f % SUMS];
        if (s->frame == f) {
            fprintf(sums_file, "%d", f);
            for (int i = 0; i < HOST_SUM_PARTS; i++) {
                fprintf(sums_file, " %016llx", (unsigned long long) s->part[i]);
            }
            const tgg_state_region* state;
            const int n = tgg_mods_state(&state);
            for (int i = 0; i < n && i < 16; i++) {
                fprintf(sums_file, " %s%s=%016llx", state[i].local ? "local/" : "", state[i].name,
                        (unsigned long long) s->state[i]);
            }
            fprintf(sums_file, "\n");
        }
    }
    sums_written = rb.confirmed;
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

int tgg_frame_checksum_parts(int frame, tgg_frame_parts* out)
{
    const Sum* s = &rb.sums[(unsigned) frame % SUMS];
    if (!rb.active || frame < 0 || s->frame != frame) {
        return -1;
    }
    _Static_assert(TGG_FRAME_PARTS == HOST_SUM_PARTS, "the parts are the checksum's");
    memcpy(out->part, s->part, sizeof out->part);
    out->mods = s->mods;
    for (int i = 0; i < s->mods; i++) {
        snprintf(out->mod_id[i], sizeof out->mod_id[i], "%.*s", (int) s->mod_id_len[i], s->mod_id[i]);
        out->mod_sum[i] = s->mod_sum[i];
    }
    return 0;
}

int host_rollback_final_frame(void)
{
    if (!rb.active || !rb.saving) {
        return INT_MAX;
    }
    /* A frame older than the frames kept can't be rolled back either */
    const int kept = rb.frame - rb.window - 1;
    return rb.confirmed > kept ? rb.confirmed : kept;
}

int tgg_frame_final(void)
{
    return host_rollback_final_frame();
}

bool host_rollback_guessing(void)
{
    return rb.guess && rb.active && !tgg_resim();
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
    if (rb.active && rb.saving && !tgg_resim()) {
        memcpy(rb.reports[slot(rb.frame)], report, sizeof(rb.reports[0]));
    }
}

static void init(void)
{
    if (initialized) {
        return;
    }
    initialized = 1;
    keep_seed();
    const char* keep = getenv("TGG_ROLLBACK_KEEP");
    if (keep != NULL && atoi(keep) > 0) {
        rb.env_window = atoi(keep) < TGG_ROLLBACK_MAX ? atoi(keep) : TGG_ROLLBACK_MAX;
    }
    const char* test = getenv("TGG_ROLLBACK_TEST");
    if (test != NULL && atoi(test) > 0) {
        rb.test = atoi(test);
        rb.guess = strstr(test, "guess") != NULL;
        rb.hold_test = strstr(test, "hold") != NULL;
        rb.sparse = strstr(test, "sparse") != NULL;
        if (rb.test > TGG_ROLLBACK_MAX - 1) {
            rb.test = TGG_ROLLBACK_MAX - 1;
        }
        if (rb.test + 1 > rb.env_window) {
            rb.env_window = rb.test + 1;
        }
    }
    if (rb.env_window > rb.window) {
        rb.window = rb.env_window;
    }
    const char* sums = getenv("TGG_ROLLBACK_SUMS");
    if (sums != NULL && sums[0] != '\0') {
        sums_file = fopen(sums, "w");
        if (sums_file != NULL) {
            setvbuf(sums_file, NULL, _IOLBF, 0);
        }
    }
    keep_seed();
    if (rb.window != 0) {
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
    const int at = slot(frame);
    if (rb.tracked) {
        if (rb.ring[at] == NULL) {
            rb.ring[at] = host_track_save_new();
        }
        host_track_save(rb.ring[at]);
        rb.state_bytes = host_track_bytes(rb.ring[at]);
    } else {
        if (rb.copies[at] == NULL) {
            rb.copies[at] = host_state_new();
        }
        host_state_save(rb.copies[at]);
        rb.state_bytes = host_state_bytes(rb.copies[at]);
    }
    rb.ring_frame[at] = frame;
    rb.ring_aram[at] = host_aram_mark();
    /* What only saves older than the oldest kept would need is let go */
    const int oldest = frame - rb.window;
    if (oldest >= 0 && rb.ring_frame[slot(oldest)] == oldest) {
        host_aram_forget(rb.ring_aram[slot(oldest)]);
        if (rb.tracked) {
            host_track_forget(rb.ring[slot(oldest)]);
        }
    }
    rb.save_ns += now_ns() - t;
    rb.saves++;
}

static void restore_state(int frame)
{
    if (rb.tracked) {
        /* The archive table comes back with the pages: copies it no longer
         * uses are let go of, and the ones it uses again kept */
        host_archives_restore_begin();
        host_track_restore(rb.ring[slot(frame)]);
        host_archives_restore_end();
    } else {
        host_state_restore(rb.copies[slot(frame)]);
    }
    host_aram_undo(rb.ring_aram[slot(frame)]);
}

static void keep_sum(Sum* sums, int frame)
{
    Sum* s = &sums[(unsigned) frame % SUMS];
    s->frame = frame;
    host_state_checksum(s->part, NULL);
    s->mods = host_state_checksum_by_mod(s->mod_id, s->mod_id_len, s->mod_sum, TGG_FRAME_PARTS_MODS);
    if (sums_file != NULL) {
        const tgg_state_region* state;
        const int n = tgg_mods_state(&state);
        for (int i = 0; i < n && i < 16; i++) {
            uint64_t h = 0xcbf29ce484222325ull;
            const size_t len = state[i].plain ? tgg_mods_state_used(&state[i]) : state[i].len;
            for (size_t b = 0; b < len; b++) {
                h = (h ^ ((const uint8_t*) state[i].ptr)[b]) * 0x100000001b3ull;
            }
            s->state[i] = h;
        }
    }
}

/* The boundary before `frame`: the mixer runs up to the frame (a re-run's
 * sound isn't played again), then the disc, ARAM and card work posted so far,
 * the sound code's streaming included, is finished and the alarms due have
 * fired (host_io_drain) */
static void count_io(unsigned* into, const unsigned before[HOST_IO_KINDS])
{
    unsigned now[HOST_IO_KINDS];
    host_io_counts(now);
    for (int i = 0; i < HOST_IO_KINDS; i++) {
        into[i] += now[i] - before[i];
    }
}

static void boundary(int frame, bool output)
{
    unsigned before[HOST_IO_KINDS];
    host_io_counts(before);
    host_audio_sim_pump(frame, output);
    host_io_drain();
    if (output) {
        count_io(rb.io_boundaries, before);
    }
}

/* One run of a frame, from the seed the frame before left. The caller holds
 * alarms and interrupts. */
static void run(void (*frame_fn)(void), int frame)
{
    rb.frame = frame;
    *HSD_RandSeedPtr = rb.sim_seed;
    const u32 retrace = VIGetRetraceCount();
    frame_fn();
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
    Sum* first = &rb.first[(unsigned) frame % SUMS];
    const Sum* again = &rb.sums[(unsigned) frame % SUMS];
    if (first->frame != frame) {
        /* Guessing: the first run played other input, so the first re-run,
         * with the real input, is what the later ones must match */
        if (rb.guess) {
            *first = *again;
        }
        return;
    }
    rb.compared++;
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

/* Runs frames `from` up to the frame before rb.frame again, with alarms and
 * interrupts held by the caller. Returns 0 if the scene left during them (a
 * corrected input ended the match sooner). */
static int roll_back(int from, void (*frame_fn)(void), void (*draw_fn)(void), int (*leaving)(void))
{
    const int end = rb.frame;
    const uint64_t t0 = now_ns();
    static Live live;
    live_save(&live);
    restore_state(from);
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
            boundary(f, false);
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
        /* Every logic frame is drawn once, re-runs too: the drawing writes
         * state the next frame reads (the camera, a fighter on screen). Each
         * hidden re-run gets its own unshown aurora frame (as draw_unshown
         * does) so the displayed frame starts on a fresh EFB/depth buffer
         * instead of Z-fighting against the re-run's geometry. */
        static Live live;
        live_save(&live);
        host_vi_begin_unshown();
        draw_fn();
        live_load(&live);
        host_vi_flush_unshown();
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
    if (!left) {
        /* The boundary before the frame that runs next, again: the re-runs
         * may have started disc or ARAM work */
        boundary(end, false);
        rb.frame = end;
    }
    tgg_mods_set_resim(false);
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
static int pending_rollback(void (*frame_fn)(void), void (*draw_fn)(void), int (*leaving)(void))
{
    if (rb.request == INT_MAX) {
        return 1;
    }
    const int from = rb.request;
    rb.request = INT_MAX;
    return roll_back(from, frame_fn, draw_fn, leaving);
}

/* TGG_JITTER=<seed>: now and then, picked from the seed, a logic frame's
 * start reads the clock as if the frame ran 40 ms (site 0), and the GPU
 * thread's draw-done waits a few ms (site 1), so a run's timing differs from
 * another's on demand. The simulation must come out the same with any seed.
 * TGG_JITTER_SITES=<mask> limits it to some sites. */
static _Atomic int jitter_state; /* 0 = uninit, 1 = initializing, 2 = ready */
static int jitter_on;
static unsigned jitter_sites;
static _Atomic uint32_t jitter_x[2];

static void jitter_init(void)
{
    int expected = 0;
    if (atomic_compare_exchange_strong_explicit(&jitter_state, &expected, 1, memory_order_acq_rel,
                                                memory_order_acquire))
    {
        const char* env = getenv("TGG_JITTER");
        jitter_on = env != NULL && env[0] != '\0';
        const char* mask = getenv("TGG_JITTER_SITES");
        jitter_sites = mask != NULL && mask[0] != '\0' ? (unsigned) strtoul(mask, NULL, 0) : 3;
        for (int i = 0; i < 2; i++) {
            const uint32_t seed =
                jitter_on ? (((uint32_t) strtoul(env, NULL, 0) + (uint32_t) i) * 2654435761u) | 1u
                          : 0u;
            atomic_store_explicit(&jitter_x[i], seed, memory_order_relaxed);
        }
        atomic_store_explicit(&jitter_state, 2, memory_order_release);
    } else {
        while (atomic_load_explicit(&jitter_state, memory_order_acquire) != 2) {
        }
    }
}

void host_jitter(int site)
{
    if (atomic_load_explicit(&jitter_state, memory_order_acquire) != 2) {
        jitter_init();
    }
    const int idx = site & 1;
    if (!jitter_on || !(jitter_sites & (1u << idx))) {
        return;
    }
    uint32_t old = atomic_load_explicit(&jitter_x[idx], memory_order_relaxed);
    uint32_t v;
    do {
        v = old;
        v ^= v << 13;
        v ^= v >> 17;
        v ^= v << 5;
    } while (!atomic_compare_exchange_weak_explicit(&jitter_x[idx], &old, v, memory_order_relaxed,
                                                    memory_order_relaxed));
    if (site == 0) {
        /* The controller poll then fills the queue twice or more before one
         * drawing, as it does after a slow frame */
        if (v % 16 == 0) {
            for (int i = 0; i < 400; i++) {
                (void) OSGetTime();
            }
        }
    } else if (v % 8 == 0) {
        host_sleep_ms(((v >> 8) % 4u) + 1u);
    }
}

/* Draws the frame that just ran without showing it, as a re-run is drawn */
static void draw_unshown(void (*draw_fn)(void))
{
    /* GX callbacks wait for the drawing's end, or one that came during it
     * (the displayed frame's copy finishing) would be undone with the video
     * state, and the game would wait for that frame buffer forever */
    host_hold_interrupts(true);
    static Live live;
    live_save(&live);
    host_vi_begin_unshown();
    draw_fn();
    live_load(&live);
    host_hold_interrupts(false);
    /* Drawn, so the next frame may run before the displayed frame's
     * drawing, the displayed frame's own too */
    rb.ran = 0;
    host_vi_flush_unshown();
}

int host_logic_frame(void (*frame_fn)(void), void (*draw_fn)(void), int (*leaving)(void))
{
    init();
    host_jitter(0);
    /* Snapshots asked for since the last frame (snapshot.c) */
    host_snapshots_boundary();
    host_online_frame();
    host_menu_frame();
    host_saves_frame();
    /* A match that started with no frame out of a match between (sudden death
     * after a tie) is a new one: nothing before its first frame rolls back */
    const int new_match = rb.active && rb.match != host_match_number();
    if (!tgg_in_match() || new_match) {
        if (rb.active) {
            rb.active = 0;
            host_audio_sim(false);
            if (rb.saving) {
                host_archives_tick(0);
                host_aram_track(false);
                host_track_end();
            }
        }
    }
    if (!tgg_in_match()) {
        if (advance()) {
            HSD_PadFlushQueue(HSD_PAD_FLUSH_QUEUE_LEAVE1);
            return 0;
        }
        frame_fn();
        return 1;
    }
    if (rb.active && rb.ran) {
        /* Every logic frame is drawn once: the game's drawing writes state
         * the simulation reads. Under rollback that's one logic frame per
         * displayed frame, as on the console, however far behind the game
         * runs: behind, it runs slower rather than running several frames
         * before one drawing, and the other machine waits for it. Offline, a
         * second frame in a displayed frame (a speed above 1, catching up) is
         * allowed, once the frame before is drawn without being shown. */
        if (rb.saving) {
            HSD_PadFlushQueue(HSD_PAD_FLUSH_QUEUE_LEAVE1);
            return 0;
        }
        draw_unshown(draw_fn);
    }
    if (!rb.active) {
        /* The match's first frame */
        rb.active = 1;
        rb.match = host_match_number();
        rb.frame = 0;
        rb.barrier = 0;
        rb.confirmed = -1;
        rb.request = INT_MAX;
        sums_written = -1; /* each match's frames count from 0 */
        /* In a session every game starts the first frame from the match's
         * seed, whatever its setup drew: the setup reads this game's save
         * (a stage's alternate music is rolled for only where the save has
         * it unlocked, Ground_801C24F8) */
        u32 seed;
        if (host_session_match_seed(&seed) == 0) {
            *HSD_RandSeedPtr = seed;
        }
        rb.sim_seed = *HSD_RandSeedPtr;
        host_audio_sim(true);
        rb.saving = rb.window != 0;
        static int told;
        const char* copy = getenv("TGG_ROLLBACK_COPY");
        rb.tracked = rb.saving && !(copy != NULL && copy[0] == '1') && host_track_begin();
        if (rb.saving) {
            host_aram_track(true);
        }
        if (rb.saving && !told) {
            told = 1;
            fprintf(stderr, "rollback: saving %s\n",
                    rb.tracked ? "the pages each frame writes" : "the whole state every frame");
        }
        for (int i = 0; i <= TGG_ROLLBACK_MAX; i++) {
            rb.ring_frame[i] = -1;
        }
        for (int i = 0; i < SUMS; i++) {
            rb.sums[i].frame = -1;
            rb.first[i].frame = -1;
        }
    }
    /* From the boundary to the end of the frame nothing is delivered but by
     * the boundary itself and what a frame waits for (an ARAM copy, a disc
     * read at a wait point): a rollback never restores around a request in
     * flight */
    host_hold_alarms(true);
    boundary(rb.frame, true);
    if (rb.test != 0) {
        tgg_rollback_confirm(rb.frame - rb.test - 1);
    }
    if (!rb.saving) {
        /* Without rollback every frame is final once it has run */
        rb.confirmed = rb.frame - 1;
    }
    host_replay_commit(host_rollback_final_frame());
    if (sums_file != NULL) {
        write_sums();
    }
    int hold = advance();
    if (rb.hold_test && rb.frame % 7 == 0 && !rb.held) {
        /* TGG_ROLLBACK_TEST=<n>,hold: every seventh frame waits a displayed
         * frame, as netplay holds one */
        hold = 1;
    }
    if (rb.test != 0 && rb.frame - rb.test >= rb.barrier && (!rb.sparse || rb.frame % 5 == 0)) {
        rb.in_advance = 1;
        tgg_rollback(rb.frame - rb.test);
        rb.in_advance = 0;
    }
    /* GX callbacks from aurora's thread wait too: they write the video state
     * a restore leaves as it is. A rollback runs even when the frame is held,
     * so the frames run are always the latest */
    host_hold_interrupts(true);
    if (!pending_rollback(frame_fn, draw_fn, leaving)) {
        host_hold_interrupts(false);
        host_hold_alarms(false);
        return 1;
    }
    if (hold) {
        host_hold_interrupts(false);
        host_hold_alarms(false);
        HSD_PadFlushQueue(HSD_PAD_FLUSH_QUEUE_LEAVE1);
        rb.held = 1;
        return 0;
    }
    rb.held = 0;
    if (rb.saving) {
        host_archives_tick((unsigned) rb.window + 2);
        save_state(rb.frame);
    }
    const int frame = rb.frame;
    rb.ran = 1;
    unsigned before[HOST_IO_KINDS];
    host_io_counts(before);
    run(frame_fn, frame);
    count_io(rb.io_frames, before);
    host_hold_interrupts(false);
    host_hold_alarms(false);
    if (rb.test != 0) {
        rb.first[(unsigned) frame % SUMS] = rb.sums[(unsigned) frame % SUMS];
        if (rb.guess) {
            rb.first[(unsigned) frame % SUMS].frame = -1;
        }
    }
    rb.frame = frame + 1;
    /* The match is over: the scene doesn't leave it before the mod has
     * confirmed its last frame, which a corrected input could still change */
    while (rb.saving && leaving() && rb.confirmed < frame && rb.test == 0) {
        host_hold_alarms(true);
        boundary(rb.frame, true);
        host_replay_commit(host_rollback_final_frame());
        int hold = advance();
        if (rb.request == INT_MAX) {
            host_hold_alarms(false);
            if (!hold) {
                /* The mod let the frame go without confirming it */
                break;
            }
            host_sleep_ms(1);
            continue;
        }
        host_hold_interrupts(true);
        const int stayed = pending_rollback(frame_fn, draw_fn, leaving);
        host_hold_interrupts(false);
        host_hold_alarms(false);
        if (!stayed || !leaving()) {
            break;
        }
    }
    return 1;
}

void host_draw_begin(void)
{
    rb.ran = 0;
    if (!rb.active || !rb.held) {
        return;
    }
    /* Nothing is delivered while drawing: the boundary before the held frame
     * finished it all, and what came now would be undone with the drawing */
    rb.drawing_held = 1;
    rb.held_draws++;
    host_hold_alarms(true);
    if (rb.tracked) {
        if (rb.draw_save == NULL) {
            rb.draw_save = host_track_undo_new();
        }
        host_track_save(rb.draw_save);
    } else {
        if (rb.draw_copy == NULL) {
            rb.draw_copy = host_state_new();
        }
        host_state_save(rb.draw_copy);
    }
}

void host_draw_end(void)
{
    if (!rb.drawing_held) {
        return;
    }
    rb.drawing_held = 0;
    /* GX callbacks wait first: one between saving the live state and the
     * restore would be lost */
    host_hold_interrupts(true);
    static Live live;
    live_save(&live);
    if (rb.tracked) {
        host_archives_restore_begin();
        host_track_restore(rb.draw_save);
        host_archives_restore_end();
    } else {
        host_state_restore(rb.draw_copy);
    }
    live_load(&live);
    host_hold_interrupts(false);
    host_hold_alarms(false);
}

void host_rollback_report(void)
{
    if (rb.window == 0) {
        return;
    }
    const double ms = 1e-6;
    char kept[96];
    if (rb.tracked) {
        snprintf(kept, sizeof kept, "%.0f pages written per frame and %.0f KB copied",
                 rb.saves != 0 ? (double) host_track_faults() / rb.saves : 0.0,
                 (double) rb.state_bytes / 1024);
    } else {
        snprintf(kept, sizeof kept, "state %.1f MB", (double) rb.state_bytes / (1 << 20));
    }
    fprintf(stderr,
            "rollback: %u rollbacks, %u frames re-run, deepest %u; %s, save %.3f ms, "
            "restore %.3f ms on average; %u frames waited for the display\n",
            rb.rollbacks, rb.reruns, rb.max_depth, kept,
            rb.saves != 0 ? (double) rb.save_ns * ms / rb.saves : 0.0,
            rb.rollbacks != 0 ? (double) rb.restore_ns * ms / rb.rollbacks : 0.0,
            rb.display_waits);
    if (rb.held_draws != 0) {
        fprintf(stderr, "rollback: %u held frames drawn, the drawing undone\n", rb.held_draws);
    }
    const unsigned* f = rb.io_frames;
    const unsigned* b = rb.io_boundaries;
    fprintf(stderr,
            "rollback: in frames: %u ARAM copies, %u disc reads, %u alarms set, %u fired; at "
            "boundaries: %u ARAM copies, %u disc reads, %u card calls, %u alarms set, %u fired "
            "(and %u controller polls)\n",
            f[HOST_IO_ARAM], f[HOST_IO_DISC], f[HOST_IO_ALARM_SET], f[HOST_IO_ALARM_FIRE],
            b[HOST_IO_ARAM], b[HOST_IO_DISC], b[HOST_IO_CARD], b[HOST_IO_ALARM_SET],
            b[HOST_IO_ALARM_FIRE], b[HOST_IO_ALARM_PERIODIC]);
    if (rb.test != 0) {
        fprintf(stderr, "rollback test: %u frames re-run, %u mismatched, %u compared\n",
                rb.reruns, rb.mismatches, rb.compared);
    }
}

void host_rollback_loaded(void)
{
    /* The frames before the load are of another timeline: none runs again */
    if (rb.active) {
        rb.barrier = rb.frame;
        rb.request = INT_MAX;
        for (int i = 0; i <= TGG_ROLLBACK_MAX; i++) {
            rb.ring_frame[i] = -1;
        }
        if (rb.tracked) {
            host_track_reset();
        }
    }
}

/* snapshot.c: around putting a snapshot back, what rollback keeps across a
 * restore (the controllers' queue, alarms, VI), as roll_back does */
void host_live_keep(bool begin)
{
    static Live live;
    if (begin) {
        live_save(&live);
    } else {
        live_load(&live);
    }
}

/* ---- Fast forward (tgg_fast_forward) -------------------------------------------
 * Logic frames as fast as the machine runs them, offline: before each
 * displayed frame's own, as many as fit in about 12 ms, each drawn and not
 * shown, as a re-run is (the drawing writes state the next frame reads), and
 * each submitted as its own unshown frame so they don't fill one frame's buffers.
 * Everything else comes as usual: advance before each, the boundary with the
 * snapshots asked for, the frame event once per displayed frame. */

static int ff_left;

void tgg_fast_forward(int frames)
{
    if (host_online()) {
        return;
    }
    ff_left = frames > 0 ? frames : 0;
}

int tgg_fast_forwarding(void)
{
    return ff_left;
}

void host_fast_forward(void (*frame_fn)(void), void (*draw_fn)(void), int (*leaving)(void))
{
    if (ff_left <= 0) {
        return;
    }
    if (host_online() || !tgg_in_match()) {
        ff_left = 0;
        return;
    }
    const uint64_t start = now_ns();
    while (ff_left > 0 && !leaving() && now_ns() - start < 12000000) {
        if (!host_logic_frame(frame_fn, draw_fn, leaving)) {
            break; /* held: a mod is waiting on something */
        }
        ff_left--;
        draw_unshown(draw_fn);
    }
}
