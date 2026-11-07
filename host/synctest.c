/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Synctest: TGG_SYNCTEST=1 checks that every logic frame of a match can be
 * rolled back and run again with the same result, which rollback netplay
 * needs. Each frame it saves the simulation's state, runs the frame and
 * checksums the result, restores the state, runs the frame again as a
 * re-run (tgg_resim() is nonzero, PRESENT events don't run) and compares.
 *
 * The state saved and the checksum are state.c's.
 *
 * A frame that posts or delivers a disc, ARAM or card request, or sets,
 * cancels or fires an alarm, changes state outside these regions, so it is
 * run once and not compared. So is a frame whose re-run reaches an ARAM copy
 * the first run didn't (the per-mod re-run below can: without a mod's changes
 * the game may load an animation): a copy a fighter waits for is delivered at
 * once, the only completion a re-run delivers.
 *
 * Per-mod check, an author tool: every frame also gets a re-run with one mod's
 * hooks and event handlers skipped, a different mod each frame in load order
 * (tgg_mods_set_skip), compared with the first run apart from the skipped
 * mod's own TGG_STATE. A difference means that mod changes the game, which
 * a mod in the mod-set id may do and one that should be display-only must
 * not; it is reported once per mod and gates nothing. The state is restored
 * again before the re-run that all mods take part in, so the match goes on
 * from the frame as it was played.
 */
#include <melee/ft/forward.h>
#include <melee/gm/gmvs.h>
#include <melee/ft/types.h>
#include <melee/it/forward.h>
#include <melee/it/types.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/random.h>

#include <aurora/aurora.h>
#include <dolphin/dvd.h>
#include <dolphin/os.h>
#include <dolphin/vi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "tgg/emit.h"
#include "tgg_mods.h"

extern char tgg_game_data_begin[], tgg_game_data_end[];
extern char tgg_game_bss_begin[], tgg_game_bss_end[];


static struct {
    int enabled;
    HostState* saved;
    unsigned frames;
    unsigned skipped_display;
    unsigned skipped_async;
    unsigned mismatches;
    /* The mods with code, whose hooks the per-mod check skips in turn */
    int mods[64];
    unsigned changed_frame[64]; /* the first frame a mod changed the game */
    const char* changed_part[64];
    unsigned checked[64];
    int n_mods;
    unsigned cycle;
} st;

static void save(void)
{
    if (st.saved == NULL) {
        st.saved = host_state_new();
    }
    host_state_save(st.saved);
}

static void restore(void)
{
    host_state_restore(st.saved);
}


bool host_synctest_enabled(void)
{
    static int known = -1;
    if (known < 0) {
        const char* env = getenv("TGG_SYNCTEST");
        known = env != NULL && env[0] == '1';
    }
    return known;
}

/* The mods with code, in load order. */
static void list_mods(void)
{
    const int* order;
    const int n = tgg_mods_order(&order);
    st.n_mods = 0;
    for (int i = 0; i < n && st.n_mods < (int) (sizeof st.mods / sizeof st.mods[0]); i++) {
        if (tgg_mods_has_code(order[i])) {
            st.mods[st.n_mods++] = order[i];
        }
    }
}

void host_sim_step(void (*step)(void))
{
    static int initialized;
    if (!initialized) {
        initialized = 1;
        st.enabled = host_synctest_enabled();
        if (st.enabled && host_rollback_enabled()) {
            fprintf(stderr, "synctest: off: rollback is on, and TGG_ROLLBACK_TEST checks re-runs\n");
            st.enabled = 0;
        }
        if (st.enabled) {
            fprintf(stderr,
                    "synctest: on; game data %zu bytes, bss %zu bytes, MEM1 "
                    "%u bytes\n",
                    (size_t) (tgg_game_data_end - tgg_game_data_begin),
                    (size_t) (tgg_game_bss_end - tgg_game_bss_begin),
                    MEM1_DEFAULT_SIZE);
        }
    }
    if (st.enabled && tgg_in_match() && host_rollback_enabled()) {
        /* A mod turned rollback on for this match (netplay): its re-runs are
         * rollback's, and synctest leaves the match alone */
        static int told;
        if (!told) {
            told = 1;
            fprintf(stderr, "synctest: a match with rollback on isn't checked\n");
        }
        step();
        return;
    }
    if (!st.enabled || !tgg_in_match()) {
        if (st.enabled) {
            host_archives_tick(0);
        }
        step();
        return;
    }
    /* A frame that lets go of an archive copy may be restored to the state
     * that still uses it */
    host_archives_tick(2);
    uint64_t first[HOST_SUM_PARTS], again[HOST_SUM_PARTS];
    /* A disc read still running would write game memory while the frame is
     * rolled back */
    aurora_dvd_wait_idle();
    /* GX draw-done callbacks (aurora's FIFO thread) wait for the end of the
     * hold, so nothing else changes game state inside the frame */
    host_hold_interrupts(true);
    save();
    const u32 retrace = VIGetRetraceCount();
    const u32 posts = aurora_async_posts();
    const unsigned activity = host_async_activity();
    step();
    if (VIGetRetraceCount() != retrace) {
        /* The frame waited for the display (a load at a match's start):
         * the retrace callbacks moved the pad, display and disc state the
         * host keeps too, so the frame can't be run again */
        host_hold_interrupts(false);
        st.skipped_display++;
        return;
    }
    if (aurora_async_posts() != posts || host_async_activity() != activity) {
        /* A disc, ARAM or card request was posted or completed, or an alarm
         * set, cancelled or fired: state the host keeps outside the saved
         * regions moved, and a second run wouldn't see the same events */
        host_hold_interrupts(false);
        st.skipped_async++;
        return;
    }
    if (st.n_mods == 0) {
        list_mods();
    }
    /* The per-mod check: this frame skips mod number st.cycle in load order */
    const int skip = st.n_mods != 0 ? st.mods[st.cycle++ % (unsigned) st.n_mods] : -1;
    const char* skip_id = skip >= 0 ? tgg_mods_id(skip) : NULL;
    host_state_checksum(first, NULL);
    uint64_t first_skip[HOST_SUM_PARTS], again_skip[HOST_SUM_PARTS];
    if (skip >= 0) {
        host_state_checksum(first_skip, skip_id);
    }
    unsigned moved = 0;
    const u32 posts_rerun = aurora_async_posts();
    host_resim_arq_delivered();
    restore();
    host_hold_alarms(true);
    tgg_mods_set_resim(true);
    if (skip >= 0) {
        tgg_mods_set_skip(skip);
        step();
        tgg_mods_set_skip(-1);
        moved += host_resim_arq_delivered();
        host_state_checksum(again_skip, skip_id);
        restore();
    }
    step();
    moved += host_resim_arq_delivered();
    tgg_mods_set_resim(false);
    host_hold_alarms(false);
    host_hold_interrupts(false);
    if (moved != 0 || aurora_async_posts() != posts_rerun) {
        /* A re-run reached an ARAM copy the first run didn't (a mod left out
         * changed what the game did): it was delivered at once, and what the
         * re-runs saw can't be compared */
        st.skipped_async++;
        return;
    }
    host_state_checksum(again, NULL);
    if (skip >= 0) {
        int slot = 0;
        while (st.mods[slot] != skip) {
            slot++;
        }
        st.checked[slot]++;
        for (int i = 0; i < HOST_SUM_PARTS; i++) {
            if (first_skip[i] != again_skip[i]) {
                if (st.changed_part[slot] == NULL) {
                    st.changed_part[slot] = host_sum_names[i];
                    st.changed_frame[slot] = VIGetRetraceCount();
                    fprintf(stderr, "synctest: %s changes the game at frame %u: %s\n", skip_id,
                            st.changed_frame[slot], host_sum_names[i]);
                }
                break;
            }
        }
    }
    st.frames++;
    for (int i = 0; i < HOST_SUM_PARTS; i++) {
        if (first[i] != again[i]) {
            if (st.mismatches < 20) {
                fprintf(stderr, "synctest: frame %u: %s differ after the re-run\n",
                        VIGetRetraceCount(), host_sum_names[i]);
            }
            st.mismatches++;
            break;
        }
    }
}

void host_synctest_report(void)
{
    if (st.enabled) {
        fprintf(stderr,
                "synctest: %u frames re-run, %u mismatched, %u skipped "
                "(%u waited for the display, %u moved disc, ARAM, card or "
                "alarm state)\n",
                st.frames, st.mismatches,
                st.skipped_display + st.skipped_async, st.skipped_display,
                st.skipped_async);
        for (int i = 0; i < st.n_mods; i++) {
            if (st.changed_part[i] != NULL) {
                fprintf(stderr, "synctest: %s changes the game (first at frame %u: %s), %u frames checked\n",
                        tgg_mods_id(st.mods[i]), st.changed_frame[i], st.changed_part[i],
                        st.checked[i]);
            } else {
                fprintf(stderr, "synctest: %s doesn't change the game, %u frames checked\n",
                        tgg_mods_id(st.mods[i]), st.checked[i]);
            }
        }
    }
}
