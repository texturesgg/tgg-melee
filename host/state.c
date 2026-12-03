/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The simulation's state, saved and restored as a whole: what synctest and
 * rollback (rollback.c) put back to run frames again.
 *
 * The state is what the simulation can write:
 *   - the game's .data and .bss, between the markers game_begin.c and
 *     game_end.c put around the game's objects;
 *   - MEM1, which holds the game's heaps;
 *   - the host's sound voices, which the game's sound code keeps in step
 *     with its own;
 *   - the converted archives the game has loaded, which it writes into, and
 *     the table of which disc buffer each was made for;
 *   - the variables mods declared with TGG_STATE, and the runtime's own;
 *   - host variables registered with host_state_add_extra.
 *
 * The checksum covers values the simulation decides and peers can compare:
 * the match's frame counter, the RNG seed, each fighter's position,
 * velocity, percent, action and animation frame, each item's kind, state,
 * position and velocity, and every TGG_STATE variable, with pointers into the
 * game's memory hashed by where they point in it (mix_state). Not raw memory:
 * that holds pointers, which differ between machines.
 */
#include <melee/ft/forward.h>
#include <melee/ft/types.h>
#include <melee/gm/gmvs.h>
#include <melee/it/forward.h>
#include <melee/it/types.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/random.h>

#include <dolphin/ar.h>
#include <dolphin/os.h>

#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "tgg_mods.h"

extern char tgg_game_data_begin[], tgg_game_data_end[];
extern char tgg_game_bss_begin[], tgg_game_bss_end[];
#ifdef __APPLE__
char* tgg_game_static_bss_begin(void);
char* tgg_game_static_bss_end(void);
#endif

int host_state_game_ranges(uint8_t* ptr[3], size_t len[3])
{
    int n = 0;
    ptr[n] = (uint8_t*) tgg_game_data_begin;
    len[n++] = (size_t) ((uintptr_t) tgg_game_data_end - (uintptr_t) tgg_game_data_begin);
    ptr[n] = (uint8_t*) tgg_game_bss_begin;
    len[n++] = (size_t) ((uintptr_t) tgg_game_bss_end - (uintptr_t) tgg_game_bss_begin);
#ifdef __APPLE__
    /* The statics, in __bss apart from the globals in __common (game_begin.c) */
    ptr[n] = (uint8_t*) tgg_game_static_bss_begin();
    len[n++] =
        (size_t) ((uintptr_t) tgg_game_static_bss_end() - (uintptr_t) tgg_game_static_bss_begin());
#endif
    return n;
}

/* An archive copy is checked before it's restored: one the game has let go
 * of since (it parsed something else into the same buffer) may be gone */
enum { REGION_FIXED, REGION_ARCHIVE };

typedef struct Region {
    int kind;
    uint8_t* ptr;
    size_t len;
    uint8_t* saved;
    size_t cap;
} Region;

struct HostState {
    Region* regions;
    size_t count;
    size_t capacity;
    size_t bytes;
};

typedef struct Extra {
    void* ptr;
    size_t len;
} Extra;
static Extra extras[16];
static int n_extras;

/* Both ways of saving read the regions here: host_state_save each time, and
 * page tracking when it starts, at each match's start (host_track_begin). A
 * region added while tracking is on would be saved one way and not the
 * other, so that's refused. */
void host_state_add_extra(void* ptr, size_t len)
{
    if (n_extras == (int) (sizeof extras / sizeof extras[0])) {
        abort();
    }
    if (host_track_active()) {
        fprintf(stderr, "state: a region was added during a match, where page tracking can't "
                        "save it. Add it before the match starts.\n");
        abort();
    }
    extras[n_extras].ptr = ptr;
    extras[n_extras].len = len;
    n_extras++;
}

HostState* host_state_new(void)
{
    HostState* s = calloc(1, sizeof *s);
    if (s == NULL) {
        abort();
    }
    return s;
}

static void add_region(uint8_t* ptr, size_t len, void* user)
{
    HostState* s = ((void**) user)[0];
    const int kind = ((void**) user)[1] != NULL ? REGION_ARCHIVE : REGION_FIXED;
    if (s->count == s->capacity) {
        s->capacity = s->capacity != 0 ? s->capacity * 2 : 64;
        s->regions = realloc(s->regions, s->capacity * sizeof(*s->regions));
        if (s->regions == NULL) {
            abort();
        }
        memset(s->regions + s->count, 0, (s->capacity - s->count) * sizeof(*s->regions));
    }
    Region* r = &s->regions[s->count++];
    r->kind = kind;
    r->ptr = ptr;
    r->len = len;
    if (r->cap < len) {
        free(r->saved);
        r->saved = malloc(len);
        if (r->saved == NULL) {
            abort();
        }
        r->cap = len;
    }
    memcpy(r->saved, ptr, len);
    s->bytes += len;
}

void host_state_each_fixed(void (*fn)(uint8_t* ptr, size_t len, void* user), void* user)
{
    uint8_t* game[3];
    size_t game_len[3];
    const int n_game = host_state_game_ranges(game, game_len);
    for (int i = 0; i < n_game; i++) {
        fn(game[i], game_len[i], user);
    }
    fn((uint8_t*) OSPhysicalToCached(0), HOST_MEM1_SIZE, user);
    host_audio_each_state(fn, user);
    host_archives_each_state(fn, user);
    const tgg_state_region* state;
    const int n = tgg_mods_state(&state);
    for (int i = 0; i < n; i++) {
        fn(state[i].ptr, state[i].len, user);
    }
    for (int i = 0; i < n_extras; i++) {
        fn(extras[i].ptr, extras[i].len, user);
    }
}

void host_state_save(HostState* s)
{
    tgg_scripts_flush();
    s->count = 0;
    s->bytes = 0;
    void* fixed[2] = { s, NULL };
    static int archive;
    void* archives[2] = { s, &archive };
    uint8_t* game[3];
    size_t game_len[3];
    const int n_game = host_state_game_ranges(game, game_len);
    for (int i = 0; i < n_game; i++) {
        add_region(game[i], game_len[i], fixed);
    }
    add_region((uint8_t*) OSPhysicalToCached(0), HOST_MEM1_SIZE, fixed);
    host_audio_each_state(add_region, fixed);
    host_archives_each_state(add_region, fixed);
    host_archives_each(add_region, archives);
    const tgg_state_region* state;
    int n = tgg_mods_state(&state);
    for (int i = 0; i < n; i++) {
        add_region(state[i].ptr, state[i].len, fixed);
    }
    for (int i = 0; i < n_extras; i++) {
        add_region(extras[i].ptr, extras[i].len, fixed);
    }
}

size_t host_state_bytes(const HostState* s)
{
    return s->bytes;
}

static int still_loaded_found;
static void find_copy(uint8_t* copy, size_t size, void* user)
{
    const Region* r = user;
    if (copy == r->ptr && size == r->len) {
        still_loaded_found = 1;
    }
}

void host_state_restore(const HostState* s)
{
    /* The fixed regions first: they include the archive table, which
     * decides what is loaded */
    host_archives_restore_begin();
    for (size_t i = 0; i < s->count; i++) {
        const Region* r = &s->regions[i];
        if (r->kind == REGION_FIXED) {
            memcpy(r->ptr, r->saved, r->len);
        }
    }
    host_archives_restore_end();
    for (size_t i = 0; i < s->count; i++) {
        const Region* r = &s->regions[i];
        if (r->kind == REGION_ARCHIVE) {
            still_loaded_found = 0;
            host_archives_each(find_copy, (void*) r);
            if (still_loaded_found) {
                memcpy(r->ptr, r->saved, r->len);
            }
        }
    }
    tgg_scripts_restored();
}

/* ---- Snapshots: the state kept for minutes (snapshot.c) -----------------------
 * What host_state_save saves, and ARAM too (rollback undoes ARAM copies
 * instead, which only works for its last few frames). Kept in 4 KB pages
 * shared between snapshots: a page the same as the newest live snapshot's
 * is the same page, counted, so each snapshot costs what changed since. */

#define SNAP_PAGE 4096

typedef struct SnapPage {
    uint32_t refs;
    uint8_t data[SNAP_PAGE];
} SnapPage;

typedef struct SnapRegion {
    int kind;
    uint8_t* ptr;
    size_t len;
    SnapPage** pages;
} SnapRegion;

struct HostSnapshot {
    SnapRegion* regions;
    size_t count, capacity;
    size_t bytes;     /* the state's size */
    size_t new_bytes; /* the pages this snapshot added */
};

static size_t snap_pages_alive;

static void page_drop(SnapPage* p)
{
    if (p != NULL && --p->refs == 0) {
        free(p);
        snap_pages_alive--;
    }
}

/* The region of `like` at the same place, or NULL */
static const SnapRegion* like_region(const HostSnapshot* like, const uint8_t* ptr, size_t len, int kind)
{
    for (size_t i = 0; like != NULL && i < like->count; i++) {
        const SnapRegion* r = &like->regions[i];
        if (r->ptr == ptr && r->len == len && r->kind == kind) {
            return r;
        }
    }
    return NULL;
}

typedef struct SnapTake {
    HostSnapshot* s;
    const HostSnapshot* like;
    int kind;
} SnapTake;

static void snap_region(uint8_t* ptr, size_t len, void* user)
{
    SnapTake* t = user;
    HostSnapshot* s = t->s;
    if (s->count == s->capacity) {
        s->capacity = s->capacity != 0 ? s->capacity * 2 : 64;
        s->regions = realloc(s->regions, s->capacity * sizeof *s->regions);
        if (s->regions == NULL) {
            abort();
        }
    }
    SnapRegion* r = &s->regions[s->count++];
    r->kind = t->kind;
    r->ptr = ptr;
    r->len = len;
    if (t->kind == REGION_ARCHIVE) {
        host_archives_pin(ptr); /* so it's there to load again */
    }
    const size_t n = (len + SNAP_PAGE - 1) / SNAP_PAGE;
    r->pages = calloc(n != 0 ? n : 1, sizeof *r->pages);
    if (r->pages == NULL) {
        abort();
    }
    const SnapRegion* old = like_region(t->like, ptr, len, t->kind);
    for (size_t i = 0; i < n; i++) {
        const size_t at = i * SNAP_PAGE;
        const size_t size = len - at < SNAP_PAGE ? len - at : SNAP_PAGE;
        SnapPage* same = old != NULL ? old->pages[i] : NULL;
        if (same != NULL && memcmp(same->data, ptr + at, size) == 0) {
            same->refs++;
            r->pages[i] = same;
            continue;
        }
        SnapPage* p = malloc(sizeof *p);
        if (p == NULL) {
            abort();
        }
        p->refs = 1;
        memcpy(p->data, ptr + at, size);
        r->pages[i] = p;
        snap_pages_alive++;
        s->new_bytes += SNAP_PAGE;
    }
    s->bytes += len;
}

HostSnapshot* host_snapshot_take(const HostSnapshot* like)
{
    tgg_scripts_flush();
    HostSnapshot* s = calloc(1, sizeof *s);
    if (s == NULL) {
        abort();
    }
    SnapTake fixed = { s, like, REGION_FIXED };
    SnapTake archives = { s, like, REGION_ARCHIVE };
    uint8_t* game[3];
    size_t game_len[3];
    const int n_game = host_state_game_ranges(game, game_len);
    for (int i = 0; i < n_game; i++) {
        snap_region(game[i], game_len[i], &fixed);
    }
    snap_region((uint8_t*) OSPhysicalToCached(0), HOST_MEM1_SIZE, &fixed);
    uint8_t* aram = ARGetStorageAddress();
    if (aram != NULL) {
        snap_region(aram, ARGetSize(), &fixed);
    }
    host_audio_each_state(snap_region, &fixed);
    host_archives_each_state(snap_region, &fixed);
    host_archives_each(snap_region, &archives);
    const tgg_state_region* state;
    const int n = tgg_mods_state(&state);
    for (int i = 0; i < n; i++) {
        snap_region(state[i].ptr, state[i].len, &fixed);
    }
    for (int i = 0; i < n_extras; i++) {
        snap_region(extras[i].ptr, extras[i].len, &fixed);
    }
    return s;
}

static void snap_put_region(const SnapRegion* r)
{
    for (size_t at = 0, i = 0; at < r->len; at += SNAP_PAGE, i++) {
        const size_t size = r->len - at < SNAP_PAGE ? r->len - at : SNAP_PAGE;
        memcpy(r->ptr + at, r->pages[i]->data, size);
    }
}

void host_snapshot_put(const HostSnapshot* s)
{
    /* Bypass CoW page tracking while overwriting the entire state, even if
     * called outside snapshot.c. */
    host_track_bypass(true);
    /* As host_state_restore: the fixed regions first, the archive table
     * among them, then each archive copy that is loaded again */
    host_archives_restore_begin();
    for (size_t i = 0; i < s->count; i++) {
        if (s->regions[i].kind == REGION_FIXED) {
            snap_put_region(&s->regions[i]);
        }
    }
    host_archives_restore_end();
    for (size_t i = 0; i < s->count; i++) {
        const SnapRegion* r = &s->regions[i];
        if (r->kind == REGION_ARCHIVE) {
            const Region probe = { REGION_ARCHIVE, r->ptr, r->len, NULL, 0 };
            still_loaded_found = 0;
            host_archives_each(find_copy, (void*) &probe);
            if (still_loaded_found) {
                snap_put_region(r);
            }
        }
    }
    tgg_scripts_restored();
    host_track_bypass(false);
}

void host_snapshot_drop(HostSnapshot* s)
{
    if (s == NULL) {
        return;
    }
    for (size_t i = 0; i < s->count; i++) {
        const SnapRegion* r = &s->regions[i];
        const size_t n = (r->len + SNAP_PAGE - 1) / SNAP_PAGE;
        for (size_t k = 0; k < n; k++) {
            page_drop(r->pages[k]);
        }
        free(r->pages);
        if (r->kind == REGION_ARCHIVE) {
            host_archives_unpin(r->ptr);
        }
    }
    free(s->regions);
    free(s);
}

size_t host_snapshot_new_bytes(const HostSnapshot* s)
{
    return s->new_bytes;
}

size_t host_snapshot_alive_bytes(void)
{
    return snap_pages_alive * SNAP_PAGE;
}

const char* const host_sum_names[HOST_SUM_PARTS] = { "frame counter", "rng", "fighters",
                                                     "items", "mod state" };

/* FNV-1a over the checksum's values; each part is hashed apart so a
 * mismatch can say which part differs. */
static void mix(uint64_t* h, const void* data, size_t len)
{
    const uint8_t* p = data;
    for (size_t i = 0; i < len; i++) {
        *h = (*h ^ p[i]) * 0x100000001b3ull;
    }
}

/* A mod's TGG_STATE variable, with each aligned word that points into the
 * game's memory (MEM1, its heaps, or its own data and bss) hashed as the
 * region and the offset from its start: the game allocates and lays out the
 * same way on every machine, but where its memory sits differs, so the
 * address would read as a desync between two machines that agree. */
static void mix_state(uint64_t* h, const void* data, size_t len)
{
    uint8_t* game[4];
    size_t game_len[4];
    int n = host_state_game_ranges(game, game_len);
    game[n] = (uint8_t*) OSPhysicalToCached(0);
    game_len[n++] = HOST_MEM1_SIZE;
    const uint8_t* p = data;
    size_t i = 0;
    for (; ((uintptr_t) (p + i) & 7) != 0 && i < len; i++) {
        mix(h, p + i, 1);
    }
    for (; i + 8 <= len; i += 8) {
        uint64_t word;
        memcpy(&word, p + i, 8);
        int region = -1;
        for (int r = 0; r < n && region < 0; r++) {
            if (word >= (uintptr_t) game[r] && word < (uintptr_t) game[r] + game_len[r]) {
                region = r;
            }
        }
        if (region < 0) {
            mix(h, &word, 8);
            continue;
        }
        const uint64_t at[2] = { 0x7067677400000000ull | (uint64_t) region, /* "tggp", region */
                                 word - (uintptr_t) game[region] };
        mix(h, at, sizeof at);
    }
    for (; i < len; i++) {
        mix(h, p + i, 1);
    }
}

/* A TGG_STATE region of mod id is named "id:variable". */
static int owned_by(const char* name, const char* id)
{
    const size_t n = id != NULL ? strlen(id) : 0;
    return n != 0 && strncmp(name, id, n) == 0 && name[n] == ':';
}

void host_state_checksum(uint64_t out[HOST_SUM_PARTS], const char* skip_id)
{
    tgg_scripts_flush();
    for (int i = 0; i < HOST_SUM_PARTS; i++) {
        out[i] = 0xcbf29ce484222325ull;
    }
    const u32 frame = gm_GetFrameCount();
    mix(&out[HOST_SUM_FRAME], &frame, sizeof(frame));
    mix(&out[HOST_SUM_RNG], HSD_RandSeedPtr, sizeof(*HSD_RandSeedPtr));
    for (HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; g != NULL; g = g->next) {
        const Fighter* fp = g->user_data;
        if (fp == NULL) {
            continue;
        }
        mix(&out[HOST_SUM_FIGHTERS], &fp->player_idx, sizeof(fp->player_idx));
        mix(&out[HOST_SUM_FIGHTERS], &fp->motion_id, sizeof(fp->motion_id));
        mix(&out[HOST_SUM_FIGHTERS], &fp->cur_pos, sizeof(fp->cur_pos));
        mix(&out[HOST_SUM_FIGHTERS], &fp->self_vel, sizeof(fp->self_vel));
        mix(&out[HOST_SUM_FIGHTERS], &fp->dmg.x1830_percent, sizeof(fp->dmg.x1830_percent));
        mix(&out[HOST_SUM_FIGHTERS], &fp->cur_anim_frame, sizeof(fp->cur_anim_frame));
    }
    for (HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_ITEM]; g != NULL; g = g->next) {
        const Item* ip = g->user_data;
        if (ip == NULL) {
            continue;
        }
        mix(&out[HOST_SUM_ITEMS], &ip->kind, sizeof(ip->kind));
        mix(&out[HOST_SUM_ITEMS], &ip->msid, sizeof(ip->msid));
        mix(&out[HOST_SUM_ITEMS], &ip->pos, sizeof(ip->pos));
        mix(&out[HOST_SUM_ITEMS], &ip->x40_vel, sizeof(ip->x40_vel));
    }
    const tgg_state_region* state;
    int n = tgg_mods_state(&state);
    for (int i = 0; i < n; i++) {
        /* A display or offline mod's state is this game's alone: another game
         * may not have the mod, so it can't be compared (rollback still saves
         * it) */
        if (owned_by(state[i].name, skip_id) || state[i].local) {
            continue;
        }
        if (state[i].plain) {
            mix(&out[HOST_SUM_MODS], state[i].ptr, tgg_mods_state_used(&state[i]));
        } else {
            mix_state(&out[HOST_SUM_MODS], state[i].ptr, state[i].len);
        }
    }
}

int host_state_checksum_by_mod(const char* id[], size_t id_len[], uint64_t sum[], int max)
{
    tgg_scripts_flush();
    const tgg_state_region* state;
    const int n = tgg_mods_state(&state);
    int mods = 0;
    for (int i = 0; i < n; i++) {
        if (state[i].local) {
            continue;
        }
        const char* colon = strchr(state[i].name, ':');
        const size_t len = colon != NULL ? (size_t) (colon - state[i].name) : strlen(state[i].name);
        int m = 0;
        while (m < mods && !(id_len[m] == len && strncmp(id[m], state[i].name, len) == 0)) {
            m++;
        }
        if (m == mods) {
            if (mods == max) {
                continue;
            }
            id[m] = state[i].name;
            id_len[m] = len;
            sum[m] = 0xcbf29ce484222325ull;
            mods++;
        }
        if (state[i].plain) {
            mix(&sum[m], state[i].ptr, tgg_mods_state_used(&state[i]));
        } else {
            mix_state(&sum[m], state[i].ptr, state[i].len);
        }
    }
    return mods;
}
