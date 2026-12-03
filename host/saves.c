/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Records for fighters mods add: content-saves.json in the data folder.
 *
 * The memory card keeps its layout and only ever holds the game's own
 * characters. What the game keeps
 * on the card for a character after a VS match, it keeps here for an added
 * one, by content id:
 *
 *   {
 *     "fighters": {
 *       "tgg.heavy-mario/heavy-mario": {
 *         "played": true,
 *         "stats": { "match_count": 3, "victories": 1, ... },
 *         "play_time": { "4": 361 }        (seconds, by name tag)
 *       }
 *     },
 *     "kos": {                              (killer, then victim, when either is added)
 *       "tgg.heavy-mario/heavy-mario": { "melee/fox": 2 },
 *       "melee/fox": { "tgg.heavy-mario/heavy-mario": 1 }
 *     }
 *   }
 *
 * The game writes the records as a match ends, so they're simulation state
 * (host_state_add_extra) and roll back with it. The file is written when the
 * game writes the card. Records of fighters this game doesn't have, from a mod
 * that was removed, are kept as they were and written back.
 *
 * TGG_CONTENT_SAVES=<file> keeps them in another file. TGG_CARD_REGIONS=1
 * logs a hash of each character's records on the card every time the card is
 * written (gmMainLib_LogCardRegions), for checking that playing added
 * fighters leaves them alone.
 */
#include <melee/gm/types.h>
#include <melee/kind_table.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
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

/* What the file had that this game can't place: whole fighter entries, and
 * KO counts naming a fighter it doesn't have */
typedef struct Kept {
    char* text; /* a fighter entry: `"id": {...}` */
    char killer[200], victim[200];
    unsigned count;
} Kept;
static Kept* kept;
static int n_kept;

static const struct {
    const char* name;
    size_t offset, size;
    bool is_signed;
} stat_fields[] = {
#define U(name) { #name, offsetof(struct GmStats, name), sizeof(((struct GmStats*) 0)->name), false }
#define S(name) { #name, offsetof(struct GmStats, name), sizeof(((struct GmStats*) 0)->name), true }
    U(sd_count),         U(attacks_hit),      U(attacks_total), S(damage_dealt),
    S(damage_taken),     S(damage_recovered), U(peak_damage),   U(match_count),
    U(victories),        U(losses),           U(play_time),     U(total_player_count),
    S(walk_distance),    S(run_distance),     S(fall_distance), S(peak_height),
    S(coins_collected),  S(coins_swiped),     S(coins_lost),
#undef U
#undef S
};
#define N_STAT_FIELDS ((int) (sizeof stat_fields / sizeof stat_fields[0]))

static const char* saves_path(void)
{
    static char path[1024];
    if (path[0] == '\0') {
        const char* env = getenv("TGG_CONTENT_SAVES");
        snprintf(path, sizeof path, "%s",
                 env != NULL && env[0] != '\0' ? env : "");
        if (path[0] == '\0') {
            snprintf(path, sizeof path, "%scontent-saves.json", host_data_dir());
        }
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

/* ---- Reading ---------------------------------------------------------------- */

typedef struct Reader {
    const char* s;
    const char* end;
    int bad;
} Reader;

static void ws(Reader* r)
{
    while (r->s < r->end && (*r->s == ' ' || *r->s == '\t' || *r->s == '\n' || *r->s == '\r')) {
        r->s++;
    }
}

static bool eat(Reader* r, char c)
{
    ws(r);
    if (r->s < r->end && *r->s == c) {
        r->s++;
        return true;
    }
    return false;
}

/* A string, without escapes beyond \" and \\ (ids have neither) */
static bool string(Reader* r, char* out, size_t cap)
{
    if (!eat(r, '"')) {
        r->bad = 1;
        return false;
    }
    size_t n = 0;
    while (r->s < r->end && *r->s != '"') {
        if (*r->s == '\\' && r->s + 1 < r->end) {
            r->s++;
        }
        if (n + 1 < cap) {
            out[n++] = *r->s;
        }
        r->s++;
    }
    if (cap > 0) {
        out[n] = '\0';
    }
    if (r->s >= r->end) {
        r->bad = 1;
        return false;
    }
    r->s++;
    return true;
}

#define MAX_SKIP_DEPTH 64

static void skip_depth(Reader* r, int depth)
{
    if (depth > MAX_SKIP_DEPTH) {
        r->bad = 1;
        return;
    }
    ws(r);
    if (r->s >= r->end) {
        r->bad = 1;
        return;
    }
    if (*r->s == '"') {
        char unused[1];
        string(r, unused, 0);
        return;
    }
    if (*r->s == '{' || *r->s == '[') {
        const char close = *r->s == '{' ? '}' : ']';
        r->s++;
        if (eat(r, close)) {
            return;
        }
        do {
            if (close == '}') {
                char unused[1];
                if (!string(r, unused, 0) || !eat(r, ':')) {
                    r->bad = 1;
                    return;
                }
            }
            skip_depth(r, depth + 1);
        } while (!r->bad && eat(r, ','));
        if (!r->bad && !eat(r, close)) {
            r->bad = 1;
        }
        return;
    }
    const char* start = r->s;
    while (r->s < r->end && *r->s != ',' && *r->s != '}' && *r->s != ']' && *r->s != ' ' &&
           *r->s != '\n' && *r->s != '\r' && *r->s != '\t')
    {
        r->s++;
    }
    if (r->s == start) {
        r->bad = 1;
    }
}

static void skip(Reader* r)
{
    skip_depth(r, 0);
}

static unsigned long long number(Reader* r)
{
    ws(r);
    char* after;
    const long long v = strtoll(r->s, &after, 10);
    if (after == r->s) {
        r->bad = 1;
        skip(r);
        return 0;
    }
    r->s = after;
    return (unsigned long long) v;
}

/* Calls fn for each key of an object */
static void object(Reader* r, void (*fn)(Reader* r, const char* key, void* user), void* user)
{
    if (!eat(r, '{')) {
        r->bad = 1;
        return;
    }
    if (eat(r, '}')) {
        return;
    }
    do {
        char key[200];
        if (!string(r, key, sizeof key) || !eat(r, ':')) {
            r->bad = 1;
            return;
        }
        fn(r, key, user);
    } while (!r->bad && eat(r, ','));
    if (!eat(r, '}')) {
        r->bad = 1;
    }
}

static void set_stat(struct GmStats* stats, int f, unsigned long long v)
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

static unsigned long long get_stat(const struct GmStats* stats, int f)
{
    const unsigned char* p = (const unsigned char*) stats + stat_fields[f].offset;
    if (stat_fields[f].size == 2) {
        u16 x;
        memcpy(&x, p, 2);
        return x;
    }
    u32 x;
    memcpy(&x, p, 4);
    /* The signed fields come back as they were */
    return stat_fields[f].is_signed ? (unsigned long long) (long long) (s32) x : x;
}

static void stat_field(Reader* r, const char* key, void* user)
{
    for (int f = 0; f < N_STAT_FIELDS; f++) {
        if (strcmp(key, stat_fields[f].name) == 0) {
            set_stat(user, f, number(r));
            return;
        }
    }
    skip(r);
}

static void time_field(Reader* r, const char* key, void* user)
{
    Record* rec = user;
    char* after;
    const long tag = strtol(key, &after, 10);
    const unsigned long long v = number(r);
    if (*after == '\0' && tag >= 0 && tag < GM_NAMETAG_COUNT) {
        rec->play_time[tag] = (u32) v;
    }
}

static void record_field(Reader* r, const char* key, void* user)
{
    Record* rec = user;
    if (strcmp(key, "played") == 0) {
        ws(r);
        rec->played = r->s < r->end && *r->s == 't';
        skip(r);
    } else if (strcmp(key, "stats") == 0) {
        object(r, stat_field, &rec->stats);
    } else if (strcmp(key, "play_time") == 0) {
        object(r, time_field, rec);
    } else {
        skip(r);
    }
}

static void keep(Kept k)
{
    Kept* grown = realloc(kept, (size_t) (n_kept + 1) * sizeof *kept);
    if (grown != NULL) {
        kept = grown;
        kept[n_kept++] = k;
    } else {
        free(k.text);
    }
}

static void fighter_entry(Reader* r, const char* key, void* user)
{
    (void) user;
    Record* rec = record_of(tgg_content_character_number(key));
    if (rec != NULL) {
        object(r, record_field, rec);
        return;
    }
    /* Not a fighter this game has: kept whole */
    ws(r);
    const char* from = r->s;
    skip(r);
    Kept k;
    memset(&k, 0, sizeof k);
    const size_t n = (size_t) (r->s - from);
    k.text = malloc(strlen(key) + n + 8);
    if (k.text != NULL) {
        sprintf(k.text, "\"%s\": %.*s", key, (int) n, from);
        keep(k);
    }
}

typedef struct KoRow {
    const char* killer;
} KoRow;

static void ko_entry(Reader* r, const char* victim, void* user)
{
    const KoRow* row = user;
    const unsigned long long v = number(r);
    u16* cell = ko_cell(tgg_content_character_number(row->killer), tgg_content_character_number(victim));
    if (cell != NULL) {
        *cell = (u16) (v > 0xFFFF ? 0xFFFF : v);
        return;
    }
    Kept k;
    memset(&k, 0, sizeof k);
    snprintf(k.killer, sizeof k.killer, "%s", row->killer);
    snprintf(k.victim, sizeof k.victim, "%s", victim);
    k.count = (unsigned) v;
    keep(k);
}

static void ko_row(Reader* r, const char* killer, void* user)
{
    (void) user;
    KoRow row = { killer };
    object(r, ko_entry, &row);
}

static void top_field(Reader* r, const char* key, void* user)
{
    (void) user;
    if (strcmp(key, "fighters") == 0) {
        object(r, fighter_entry, NULL);
    } else if (strcmp(key, "kos") == 0) {
        object(r, ko_row, NULL);
    } else {
        skip(r);
    }
}

static void load(void)
{
    FILE* f = fopen(saves_path(), "rb");
    if (f == NULL) {
        return;
    }
    fseek(f, 0, SEEK_END);
    const long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* text = len > 0 ? malloc((size_t) len + 1) : NULL;
    const bool read = text != NULL && fread(text, 1, (size_t) len, f) == (size_t) len;
    fclose(f);
    if (!read) {
        free(text);
        fprintf(stderr, "content saves: can't read %s\n", saves_path());
        return;
    }
    text[len] = '\0';
    Reader r = { text, text + len, 0 };
    object(&r, top_field, NULL);
    if (r.bad) {
        fprintf(stderr, "content saves: %s doesn't read as records past byte %ld\n", saves_path(),
                (long) (r.s - text));
    }
    free(text);
}

/* ---- Writing ---------------------------------------------------------------- */

static bool record_used(const Record* rec)
{
    static const Record zero;
    return memcmp(rec, &zero, sizeof zero) != 0;
}

static void write_fighters(FILE* out)
{
    fprintf(out, "  \"fighters\": {");
    int n = 0;
    for (int i = 0; i < sv.n_records; i++) {
        const Record* rec = &sv.records[i];
        const char* id = tgg_content_character_id(sv.first + i);
        if (id == NULL || !record_used(rec)) {
            continue;
        }
        fprintf(out, "%s\n    \"%s\": {\n      \"played\": %s,\n      \"stats\": {", n++ ? "," : "",
                id, rec->played ? "true" : "false");
        for (int f = 0; f < N_STAT_FIELDS; f++) {
            fprintf(out, "%s\"%s\": %lld", f ? ", " : " ", stat_fields[f].name,
                    (long long) get_stat(&rec->stats, f));
        }
        fprintf(out, " },\n      \"play_time\": {");
        int t = 0;
        for (int tag = 0; tag < GM_NAMETAG_COUNT; tag++) {
            if (rec->play_time[tag] != 0) {
                fprintf(out, "%s\"%d\": %u", t++ ? ", " : " ", tag, rec->play_time[tag]);
            }
        }
        fprintf(out, "%s}\n    }", t ? " " : "");
    }
    for (int k = 0; k < n_kept; k++) {
        if (kept[k].text != NULL) {
            fprintf(out, "%s\n    %s", n++ ? "," : "", kept[k].text);
        }
    }
    fprintf(out, "%s},\n", n ? "\n  " : "");
}

typedef struct Ko {
    const char* killer;
    const char* victim;
    unsigned count;
} Ko;

static void write_kos(FILE* out)
{
    /* Every count: this game's, then the kept ones */
    const size_t cap = (size_t) sv.n_kinds * (size_t) sv.n_kinds + (size_t) n_kept + 1;
    Ko* all = malloc(cap * sizeof *all);
    int n = 0;
    for (int k = 0; all != NULL && k < sv.n_kinds; k++) {
        for (int v = 0; v < sv.n_kinds; v++) {
            const u16 c = sv.kos[k * sv.n_kinds + v];
            if (c != 0 && tgg_content_character_id(k) != NULL && tgg_content_character_id(v) != NULL) {
                all[n++] = (Ko) { tgg_content_character_id(k), tgg_content_character_id(v), c };
            }
        }
    }
    for (int k = 0; all != NULL && k < n_kept; k++) {
        if (kept[k].text == NULL) {
            all[n++] = (Ko) { kept[k].killer, kept[k].victim, kept[k].count };
        }
    }
    /* Grouped by killer, in the order they first come */
    fprintf(out, "  \"kos\": {");
    int rows = 0;
    for (int i = 0; i < n; i++) {
        bool seen = false;
        for (int e = 0; e < i && !seen; e++) {
            seen = strcmp(all[e].killer, all[i].killer) == 0;
        }
        if (seen) {
            continue;
        }
        fprintf(out, "%s\n    \"%s\": {", rows++ ? "," : "", all[i].killer);
        int cells = 0;
        for (int j = i; j < n; j++) {
            if (strcmp(all[j].killer, all[i].killer) == 0) {
                fprintf(out, "%s\"%s\": %u", cells++ ? ", " : " ", all[j].victim, all[j].count);
            }
        }
        fprintf(out, " }");
    }
    fprintf(out, "%s}\n", rows ? "\n  " : "");
    free(all);
}

void host_saves_write(void)
{
    if (sv.block == NULL) {
        return;
    }
    const char* path = saves_path();
    if (!host_mkdirs_for(path)) {
        fprintf(stderr, "content saves: can't make folder for %s\n", path);
        return;
    }
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* out = fopen(tmp, "w");
    if (out == NULL) {
        fprintf(stderr, "content saves: can't write %s\n", tmp);
        return;
    }
    fprintf(out, "{\n");
    write_fighters(out);
    write_kos(out);
    fprintf(out, "}\n");
    const bool ok = fclose(out) == 0;
#ifdef _WIN32
    if (ok) {
        remove(path); /* rename doesn't replace a file there */
    }
#endif
    if (!ok || rename(tmp, path) != 0) {
        remove(tmp);
        fprintf(stderr, "content saves: can't write %s\n", path);
    }
}

/* ---- The game's side -------------------------------------------------------- */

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
    load();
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
