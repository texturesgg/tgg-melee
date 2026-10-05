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
 * The checksum covers values the simulation decides and peers can compare:
 * each fighter's position, velocity, percent, action and animation frame,
 * each item's kind, state, position and velocity, the RNG seed, and every
 * TGG_STATE variable. Not raw memory: that holds pointers, which differ
 * between machines.
 */
#include <melee/ft/forward.h>
#include <melee/ft/types.h>
#include <melee/it/forward.h>
#include <melee/it/types.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/random.h>

#include <aurora/aurora.h>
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
    unsigned skipped;
    unsigned mismatches;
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
enum { PART_RNG, PART_FIGHTERS, PART_ITEMS, PART_MODS, PART_COUNT };
static const char* const part_names[PART_COUNT] = { "rng", "fighters", "items",
                                                    "mod state" };

static void mix(uint64_t* h, const void* data, size_t len)
{
    const uint8_t* p = data;
    for (size_t i = 0; i < len; i++) {
        *h = (*h ^ p[i]) * 0x100000001b3ull;
    }
}

static void checksum(uint64_t out[PART_COUNT])
{
    for (int i = 0; i < PART_COUNT; i++) {
        out[i] = 0xcbf29ce484222325ull;
    }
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
        mix(&out[PART_MODS], state[i].ptr, state[i].len);
    }
}

void host_sim_step(void (*step)(void))
{
    static int initialized;
    if (!initialized) {
        initialized = 1;
        const char* env = getenv("TGG_SYNCTEST");
        st.enabled = env != NULL && env[0] == '1';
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
    /* Alarms (disc and memory card completions) wait for the frame
     * boundary, and the GX draw-done interrupt for the end of the hold,
     * so nothing changes game state inside a frame that is rolled back */
    host_hold_interrupts(true);
    save();
    u32 retrace = VIGetRetraceCount();
    step();
    if (VIGetRetraceCount() != retrace) {
        /* The frame waited for the display (a load at a match's start):
         * the retrace callbacks moved the pad, display and disc state the
         * host keeps too, so the frame can't be run again */
        host_hold_interrupts(false);
        st.skipped++;
        return;
    }
    checksum(first);
    restore();
    tgg_mods_set_resim(true);
    step();
    tgg_mods_set_resim(false);
    host_hold_interrupts(false);
    checksum(again);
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
                "synctest: %u frames re-run, %u mismatched, %u skipped (they "
                "waited for the display)\n",
                st.frames, st.mismatches, st.skipped);
    }
}
