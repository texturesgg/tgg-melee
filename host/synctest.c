/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Synctest: TGG_SYNCTEST=1 checks that every logic frame of a match can be
 * rolled back and run again with the same result, which rollback netplay
 * needs. Each frame it saves the simulation's state, runs the frame and
 * checksums the result, restores the state, runs the frame again as a
 * re-run (tgg_resim() is nonzero, PRESENT events don't run) and compares.
 *
 * The state saved is what the simulation can write:
 *   - the game's .data and .bss, between the markers game_begin.c and
 *     game_end.c put around the game's objects;
 *   - MEM1, which holds the game's heaps;
 *   - the host's sound voices, which the game's sound code keeps in step
 *     with its own;
 *   - the converted archives the game has loaded, which it writes into;
 *   - the variables mods declared with TGG_STATE, and the runtime's own.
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
 *
 * The checksum covers values the simulation decides and peers can compare:
 * each fighter's position, velocity, percent, action and animation frame,
 * each item's kind, state, position and velocity, the RNG seed, and every
 * TGG_STATE variable. Not raw memory: that holds pointers, which differ
 * between machines.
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

/* An archive copy is checked before it's restored; everything else is
 * the simulation's for the whole run. */
enum { REGION_FIXED, REGION_ARCHIVE };

typedef struct Region {
    int kind;
    uint8_t* ptr;
    size_t len;
    uint8_t* saved;
    size_t cap;
} Region;

static struct {
    int enabled;
    Region* regions;
    size_t count;
    size_t capacity;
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

static void add_region(uint8_t* ptr, size_t len, void* user)
{
    int kind = user != NULL ? REGION_ARCHIVE : REGION_FIXED;
    if (st.count == st.capacity) {
        st.capacity = st.capacity != 0 ? st.capacity * 2 : 64;
        st.regions = realloc(st.regions, st.capacity * sizeof(*st.regions));
        memset(st.regions + st.count, 0,
               (st.capacity - st.count) * sizeof(*st.regions));
    }
    Region* r = &st.regions[st.count++];
    r->kind = kind;
    r->ptr = ptr;
    r->len = len;
    if (r->cap < len) {
        free(r->saved);
        r->saved = malloc(len);
        r->cap = len;
    }
    memcpy(r->saved, ptr, len);
}

static void save(void)
{
    st.count = 0;
    add_region((uint8_t*) tgg_game_data_begin,
               (size_t) (tgg_game_data_end - tgg_game_data_begin), NULL);
    add_region((uint8_t*) tgg_game_bss_begin,
               (size_t) (tgg_game_bss_end - tgg_game_bss_begin), NULL);
    add_region((uint8_t*) OSPhysicalToCached(0), MEM1_DEFAULT_SIZE, NULL);
    host_audio_each_state(add_region, NULL);
    static int archive;
    host_archives_each(add_region, &archive);
    const tgg_state_region* state;
    int n = tgg_mods_state(&state);
    for (int i = 0; i < n; i++) {
        add_region(state[i].ptr, state[i].len, NULL);
    }
}

static int still_loaded_found;
static void find_copy(uint8_t* copy, size_t size, void* user)
{
    const Region* r = user;
    if (copy == r->ptr && size == r->len) {
        still_loaded_found = 1;
    }
}

static void restore(void)
{
    for (size_t i = 0; i < st.count; i++) {
        Region* r = &st.regions[i];
        /* An archive copy the frame freed (it loaded something else into
         * the same buffer) is no longer the game's to restore */
        if (r->kind == REGION_ARCHIVE) {
            still_loaded_found = 0;
            host_archives_each(find_copy, r);
            if (!still_loaded_found) {
                continue;
            }
        }
        memcpy(r->ptr, r->saved, r->len);
    }
}

/* FNV-1a over the checksum's values; each part is hashed apart so a
 * mismatch can say which part differs. */
enum { PART_FRAME, PART_RNG, PART_FIGHTERS, PART_ITEMS, PART_MODS, PART_COUNT };
static const char* const part_names[PART_COUNT] = { "frame counter", "rng",
                                                    "fighters", "items",
                                                    "mod state" };

static void mix(uint64_t* h, const void* data, size_t len)
{
    const uint8_t* p = data;
    for (size_t i = 0; i < len; i++) {
        *h = (*h ^ p[i]) * 0x100000001b3ull;
    }
}

/* A TGG_STATE region of mod id is named "id:variable". */
static int owned_by(const char* name, const char* id)
{
    const size_t n = id != NULL ? strlen(id) : 0;
    return n != 0 && strncmp(name, id, n) == 0 && name[n] == ':';
}

/* skip_id: a mod whose own state is left out, for the per-mod check */
static void checksum(uint64_t out[PART_COUNT], const char* skip_id)
{
    for (int i = 0; i < PART_COUNT; i++) {
        out[i] = 0xcbf29ce484222325ull;
    }
    const u32 frame = gm_GetFrameCount();
    mix(&out[PART_FRAME], &frame, sizeof(frame));
    mix(&out[PART_RNG], HSD_RandSeedPtr, sizeof(*HSD_RandSeedPtr));
    for (HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; g != NULL;
         g = g->next)
    {
        const Fighter* fp = g->user_data;
        if (fp == NULL) {
            continue;
        }
        mix(&out[PART_FIGHTERS], &fp->player_idx, sizeof(fp->player_idx));
        mix(&out[PART_FIGHTERS], &fp->motion_id, sizeof(fp->motion_id));
        mix(&out[PART_FIGHTERS], &fp->cur_pos, sizeof(fp->cur_pos));
        mix(&out[PART_FIGHTERS], &fp->self_vel, sizeof(fp->self_vel));
        mix(&out[PART_FIGHTERS], &fp->dmg.x1830_percent,
            sizeof(fp->dmg.x1830_percent));
        mix(&out[PART_FIGHTERS], &fp->cur_anim_frame,
            sizeof(fp->cur_anim_frame));
    }
    for (HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_ITEM]; g != NULL;
         g = g->next)
    {
        const Item* ip = g->user_data;
        if (ip == NULL) {
            continue;
        }
        mix(&out[PART_ITEMS], &ip->kind, sizeof(ip->kind));
        mix(&out[PART_ITEMS], &ip->msid, sizeof(ip->msid));
        mix(&out[PART_ITEMS], &ip->pos, sizeof(ip->pos));
        mix(&out[PART_ITEMS], &ip->x40_vel, sizeof(ip->x40_vel));
    }
    const tgg_state_region* state;
    int n = tgg_mods_state(&state);
    for (int i = 0; i < n; i++) {
        if (!owned_by(state[i].name, skip_id)) {
            mix(&out[PART_MODS], state[i].ptr, state[i].len);
        }
    }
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
        if (st.enabled) {
            fprintf(stderr,
                    "synctest: on; game data %zu bytes, bss %zu bytes, MEM1 "
                    "%u bytes\n",
                    (size_t) (tgg_game_data_end - tgg_game_data_begin),
                    (size_t) (tgg_game_bss_end - tgg_game_bss_begin),
                    MEM1_DEFAULT_SIZE);
        }
    }
    if (!st.enabled || !tgg_in_match()) {
        step();
        return;
    }
    uint64_t first[PART_COUNT], again[PART_COUNT];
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
    checksum(first, NULL);
    uint64_t first_skip[PART_COUNT], again_skip[PART_COUNT];
    if (skip >= 0) {
        checksum(first_skip, skip_id);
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
        checksum(again_skip, skip_id);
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
    checksum(again, NULL);
    if (skip >= 0) {
        int slot = 0;
        while (st.mods[slot] != skip) {
            slot++;
        }
        st.checked[slot]++;
        for (int i = 0; i < PART_COUNT; i++) {
            if (first_skip[i] != again_skip[i]) {
                if (st.changed_part[slot] == NULL) {
                    st.changed_part[slot] = part_names[i];
                    st.changed_frame[slot] = VIGetRetraceCount();
                    fprintf(stderr, "synctest: %s changes the game at frame %u: %s\n", skip_id,
                            st.changed_frame[slot], part_names[i]);
                }
                break;
            }
        }
    }
    st.frames++;
    for (int i = 0; i < PART_COUNT; i++) {
        if (first[i] != again[i]) {
            if (st.mismatches < 20) {
                fprintf(stderr, "synctest: frame %u: %s differ after the re-run\n",
                        VIGetRetraceCount(), part_names[i]);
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
