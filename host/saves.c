/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Records for fighters mods add: content-saves.json in the data folder.
 *
 * The rollback-tracked simulation block (sv.block) stays in C for direct
 * compile-time layout parity with Melee's struct GmStats; JSON parsing,
 * unknown-mod preservation, and atomic persistence live in host/support.
 */
#include <melee/gm/types.h>
#include <melee/kind_table.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "support/tgg_support.h"
#include "tgg/content.h"

typedef struct Record {
    struct GmStats stats;
    u32 played;
    u32 play_time[GM_NAMETAG_COUNT];
} Record;

/* The simulation's part: a record per added fighter, then KO counts by
 * killer and victim character kind */
static struct {
    unsigned char* block;
    size_t size;
    Record* records; /* by added fighter, from the first added kind */
    u16* kos;        /* [n_kinds][n_kinds] */
    int first;       /* the first added character kind */
    int n_records, n_kinds;
} sv;

static const struct {
    size_t offset, size;
    bool is_signed;
} stat_fields[] = {
#define U(name) { offsetof(struct GmStats, name), sizeof(((struct GmStats*) 0)->name), false }
#define S(name) { offsetof(struct GmStats, name), sizeof(((struct GmStats*) 0)->name), true }
    U(sd_count),        U(attacks_hit),      U(attacks_total), S(damage_dealt),
    S(damage_taken),    S(damage_recovered), U(peak_damage),   U(match_count),
    U(victories),       U(losses),           U(play_time),     U(total_player_count),
    S(walk_distance),   S(run_distance),     S(fall_distance), S(peak_height),
    S(coins_collected), S(coins_swiped),     S(coins_lost),
#undef U
#undef S
};
_Static_assert(sizeof(stat_fields) / sizeof(stat_fields[0]) == TGG_SAVES_STAT_COUNT,
               "stat_fields must match TGG_SAVES_STAT_COUNT in host/support/src/saves.rs");

static const char* saves_path(void)
{
    static char path[1024];
    const char* env = getenv("TGG_CONTENT_SAVES");
    if (env != NULL && env[0] != '\0') {
        snprintf(path, sizeof path, "%s", env);
    } else {
        snprintf(path, sizeof path, "%scontent-saves.json", host_data_dir());
    }
    return path;
}

static Record* record_of(int ckind)
{
    const int i = ckind - sv.first;
    return sv.block != NULL && i >= 0 && i < sv.n_records ? &sv.records[i] : NULL;
}

static u16* ko_cell(int killer, int victim)
{
    if (sv.block == NULL || killer < 0 || victim < 0 || killer >= sv.n_kinds ||
        victim >= sv.n_kinds)
    {
        return NULL;
    }
    return &sv.kos[killer * sv.n_kinds + victim];
}

static void set_stat(struct GmStats* stats, int f, int64_t v)
{
    unsigned char* p = (unsigned char*) stats + stat_fields[f].offset;
    if (stat_fields[f].size == 2) {
        const u16 x = (u16) v;
        memcpy(p, &x, 2);
    } else {
        const u32 x = (u32) v;
        memcpy(p, &x, 4);
    }
}

static int64_t get_stat(const struct GmStats* stats, int f)
{
    const unsigned char* p = (const unsigned char*) stats + stat_fields[f].offset;
    if (stat_fields[f].size == 2) {
        u16 x;
        memcpy(&x, p, 2);
        return (int64_t) x;
    }
    u32 x;
    memcpy(&x, p, 4);
    return stat_fields[f].is_signed ? (int64_t) (s32) x : (int64_t) x;
}

static int32_t on_loaded_fighter(void* user, const char* id, int32_t played,
                                 const int64_t stats[TGG_SAVES_STAT_COUNT],
                                 const uint32_t* play_time, size_t play_time_count)
{
    (void) user;
    Record* rec = record_of(tgg_content_character_number(id));
    if (rec == NULL) {
        return 0; /* preserve unknown fighter in Rust */
    }
    rec->played = played != 0 ? 1u : 0u;
    for (int f = 0; f < TGG_SAVES_STAT_COUNT; f++) {
        set_stat(&rec->stats, f, stats[f]);
    }
    const size_t n = play_time_count < GM_NAMETAG_COUNT ? play_time_count : GM_NAMETAG_COUNT;
    for (size_t tag = 0; tag < n; tag++) {
        rec->play_time[tag] = play_time[tag];
    }
    return 1;
}

static int32_t on_loaded_ko(void* user, const char* killer, const char* victim, uint32_t count)
{
    (void) user;
    u16* cell = ko_cell(tgg_content_character_number(killer), tgg_content_character_number(victim));
    if (cell == NULL) {
        return 0; /* preserve unknown KO in Rust */
    }
    *cell = (u16) (count > 0xFFFFu ? 0xFFFFu : count);
    return 1;
}

static bool record_used(const Record* rec)
{
    static const Record zero;
    return memcmp(rec, &zero, sizeof zero) != 0;
}

void host_saves_write(void)
{
    if (sv.block == NULL) {
        return;
    }
    TggSavesFighter* fighters =
        sv.n_records > 0 ? calloc((size_t) sv.n_records, sizeof *fighters) : NULL;
    size_t n_fighters = 0;
    for (int i = 0; fighters != NULL && i < sv.n_records; i++) {
        const Record* rec = &sv.records[i];
        const char* id = tgg_content_character_id(sv.first + i);
        if (id == NULL || !record_used(rec)) {
            continue;
        }
        TggSavesFighter* dst = &fighters[n_fighters++];
        dst->id = id;
        dst->played = rec->played != 0 ? 1 : 0;
        for (int f = 0; f < TGG_SAVES_STAT_COUNT; f++) {
            dst->stats[f] = get_stat(&rec->stats, f);
        }
        dst->play_time = rec->play_time;
        dst->play_time_count = GM_NAMETAG_COUNT;
    }

    size_t n_kos = 0;
    for (int k = 0; k < sv.n_kinds; k++) {
        for (int v = 0; v < sv.n_kinds; v++) {
            if (sv.kos[k * sv.n_kinds + v] != 0 && tgg_content_character_id(k) != NULL &&
                tgg_content_character_id(v) != NULL)
            {
                n_kos++;
            }
        }
    }
    TggSavesKo* kos = n_kos > 0 ? calloc(n_kos, sizeof *kos) : NULL;
    size_t ko_i = 0;
    for (int k = 0; kos != NULL && k < sv.n_kinds; k++) {
        const char* kid = tgg_content_character_id(k);
        if (kid == NULL) {
            continue;
        }
        for (int v = 0; v < sv.n_kinds; v++) {
            const u16 c = sv.kos[k * sv.n_kinds + v];
            const char* vid = c != 0 ? tgg_content_character_id(v) : NULL;
            if (vid != NULL) {
                kos[ko_i++] = (TggSavesKo) { kid, vid, c };
            }
        }
    }

    tgg_support_saves_write(saves_path(), fighters, n_fighters, kos, ko_i);
    free(fighters);
    free(kos);
}

void host_saves_build(void)
{
    const int count = tgg_content_character_count();
    sv.first = ChKind_Max + 1;
    if (sv.block != NULL || count <= sv.first) {
        return; /* no added fighters: the file isn't read or written */
    }
    sv.n_records = count - sv.first;
    sv.n_kinds = count;
    const size_t records = (size_t) sv.n_records * sizeof(Record);
    const size_t kos = (size_t) count * (size_t) count * sizeof(u16);
    sv.size = (records + kos + 15) & ~(size_t) 15;
    sv.block = calloc(1, sv.size);
    if (sv.block == NULL) {
        return;
    }
    sv.records = (Record*) sv.block;
    sv.kos = (u16*) (sv.block + records);
    tgg_support_saves_load(saves_path(), on_loaded_fighter, on_loaded_ko, NULL);
    host_state_add_extra(sv.block, sv.size);
}

struct GmStats* host_saves_stats(int ckind)
{
    Record* rec = record_of(ckind);
    return rec != NULL ? &rec->stats : NULL;
}

void host_saves_played(int ckind)
{
    Record* rec = record_of(ckind);
    if (rec != NULL) {
        rec->played = 1;
    }
}

void host_saves_kos(int killer, int victim, int count)
{
    u16* cell = ko_cell(killer, victim);
    if (cell != NULL && count > 0) {
        const int v = *cell + count;
        *cell = (u16) (v > 0xFFFF ? 0xFFFF : v);
    }
}

void host_saves_play_time(int tag, int ckind, unsigned seconds)
{
    Record* rec = record_of(ckind);
    if (rec != NULL && tag >= 0 && tag < GM_NAMETAG_COUNT) {
        const unsigned long long v = (unsigned long long) rec->play_time[tag] + seconds;
        rec->play_time[tag] = v > 0xFFFFFFFFull ? 0xFFFFFFFFu : (u32) v;
    }
}
