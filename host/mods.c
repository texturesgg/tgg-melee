/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Mods. Each folder of the mods directory holding a manifest.json is a mod,
 * named by its id (mods/src/tgg_mods.h has the loader):
 *
 *   <mods>/<id>/manifest.json
 *   <mods>/<id>/mod.so              its code, hooking game functions (optional)
 *   <mods>/<id>/files/<disc path>   replaces that disc file
 *   <mods>/<id>/assets/<path>       a new file, at /mods/<id>/<path> on the disc
 *
 * Mods load in the bytewise order of their ids, after the mods they depend
 * on; for a file more than one replaces, the later mod wins. The files are
 * registered with aurora's disc overlay, so every way the game reads a file
 * sees them. The archives in them are converted to the native layout here,
 * through the converter library, and kept in the cache by the SHA-256 of
 * the file. A mod whose own archive, or any file but a menu or trophy one,
 * doesn't convert is refused whole; a menu or trophy file that doesn't keeps
 * the disc's. A refused mod's library is never loaded and its files
 * are never served.
 */
#define _GNU_SOURCE
#include <dolphin/dvd.h>

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "host.h"
#include "convert/tgg_convert.h"
#include <gc_iso.h>
#include <melee_pack.h>
#include "tgg_mods.h"
#include "tgg/internal/emit.h"
#include "tgg/content.h"
#include "tgg/files.h"
#include "tgg/session.h"
#include <dolphin/dvd.h>

typedef struct Entry {
    char* disc_path;    /* where the game sees it */
    char* host_path;
    char* convert_name; /* the name the converter is given */
    char* label;        /* <mod>/files/<rel>, for messages */
    int mod;      /* index in the loader */
    int rank;     /* position in the load order */
    size_t order; /* position in the scan, to break ties */
    size_t size;
    bool asset;
    /* Conversion */
    bool convertible;
    bool ok;
    char* cache_path;
    uint8_t sha256[32];
    char error[512];
    char warning[512];
    /* Looks check (a costume, or a stage, effect or HUD file, that stands in
     * for the disc's): what the converter library made of its difference
     * from the disc's file */
    bool looks_free;
    char looks_why[160];
    /* For a file added with tgg_files_add or tgg_files_replace: the disc
     * file its looks check compares with, or NULL */
    char* like_path;
    /* A stage, effect or HUD file from tgg_files_replace, which the game
     * loads in place of like_path (host_file_name) */
    bool skin;
    /* What host_file_name last logged for it: 0 nothing, 1 the skin, 2 the
     * disc's file */
    int shown;
    /* MEP-1 asset pack entry loaded and verified via melee-pack */
    bool mep1;
    int mep1_pack; /* standalone MEP-1 pack index, or -1 if belonging to a mod */
} Entry;

typedef struct Scan {
    Entry* entries;
    size_t count;
    size_t capacity;
} Scan;

/* Disc files netplay peers may differ on: the menus and the trophy gallery.
 * Only menu code and the trophy gallery load them, outside a match, and what
 * the menus choose reaches a match as fighter, stage and costume numbers.
 * Every other file can affect play, so a mod overriding one counts toward the
 * mod-set id, and so does the file, with one exception that takes a look at
 * the file (looks_free). Costumes (PlMrNr.dat) are in that class: a costume
 * archive holds the fighter's joint tree, whose rest transforms place the
 * bones that hit and hurt capsules are measured from (ftColl_8007AD18 and
 * lbColl_80008428 call lb_8000B1CC with the bone). Stage, effect and HUD
 * files are too (is_skin_candidate): stages hold collision and spawn points,
 * and particles draw from the game's random numbers. Sound banks stay out of
 * the list because nothing shows they can't reach the simulation. */
/* Whether name matches pattern, ignoring case; '*' is any run of characters and
 * '?' any one. */
static bool glob_nocase(const char* pattern, const char* name)
{
    if (*pattern == '\0') {
        return *name == '\0';
    }
    if (*pattern == '*') {
        for (const char* rest = name;; rest++) {
            if (glob_nocase(pattern + 1, rest)) {
                return true;
            }
            if (*rest == '\0') {
                return false;
            }
        }
    }
    if (*name == '\0') {
        return false;
    }
    if (*pattern != '?' && tolower((unsigned char) *pattern) != tolower((unsigned char) *name)) {
        return false;
    }
    return glob_nocase(pattern + 1, name + 1);
}

bool host_free_path(const char* disc_path)
{
    static const char* const patterns[] = {
        "Mn*.dat", "Mn*.usd", "Ty*.dat", "Ty*.usd",
    };
    if (disc_path == NULL || disc_path[0] == '\0') {
        return false;
    }
    const char* name = disc_path[0] == '/' ? disc_path + 1 : disc_path;
    if (name[0] == '\0' || strchr(name, '/') != NULL) {
        return false; /* only the disc's root holds the menu and trophy archives */
    }
    for (size_t i = 0; i < sizeof(patterns) / sizeof(patterns[0]); i++) {
        if (glob_nocase(patterns[i], name)) {
            return true;
        }
    }
    return false;
}

/* The disc's costumes and other fighter files: the ones looks_free can clear */
static bool is_costume_candidate(const char* disc_path)
{
    if (disc_path == NULL || disc_path[0] == '\0') {
        return false;
    }
    const char* name = disc_path[0] == '/' ? disc_path + 1 : disc_path;
    if (name[0] == '\0' || strchr(name, '/') != NULL) {
        return false;
    }
    return glob_nocase("Pl*.dat", name) || glob_nocase("Pl*.usd", name);
}

/* The disc's stage, effect and HUD files: the ones tgg_files_replace takes
 * as skins, which load only where they can't change play */
static bool is_skin_candidate(const char* disc_path)
{
    static const char* const patterns[] = {
        "Gr*.dat", "Gr*.usd", "Ef*.dat", "Ef*.usd", "IfAll.dat", "IfAll.usd",
    };
    if (disc_path == NULL || disc_path[0] == '\0') {
        return false;
    }
    const char* name = disc_path[0] == '/' ? disc_path + 1 : disc_path;
    if (name[0] == '\0' || strchr(name, '/') != NULL) {
        return false;
    }
    for (size_t i = 0; i < sizeof(patterns) / sizeof(patterns[0]); i++) {
        if (glob_nocase(patterns[i], name)) {
            return true;
        }
    }
    return false;
}

static char* join(const char* a, const char* b, const char* c)
{
    size_t size = strlen(a) + strlen(b) + (c != NULL ? strlen(c) : 0) + 3;
    char* out = malloc(size);
    if (out == NULL) {
        abort();
    }
    snprintf(out, size, "%s%s%s%s%s", a, b[0] != '\0' ? "/" : "", b,
             c != NULL ? "/" : "", c != NULL ? c : "");
    return out;
}

static int by_bytes(const void* a, const void* b)
{
    return strcmp(*(char* const*) a, *(char* const*) b);
}

/* The names in a folder that don't start with a dot, in byte order, each
 * malloc'd, in a malloc'd array; -1 when the folder can't be read. */
static int list_visible(const char* dir, char*** names)
{
    DIR* d = opendir(dir);
    if (d == NULL) {
        return -1;
    }
    char** list = NULL;
    int n = 0;
    for (struct dirent* e; (e = readdir(d)) != NULL;) {
        if (e->d_name[0] == '.') {
            continue;
        }
        char** grown = realloc(list, (size_t) (n + 1) * sizeof(*list));
        char* name = strdup(e->d_name);
        if (grown == NULL || name == NULL) {
            abort();
        }
        list = grown;
        list[n++] = name;
    }
    closedir(d);
    if (n > 1) {
        qsort(list, (size_t) n, sizeof(*list), by_bytes);
    }
    *names = list;
    return n;
}

static bool is_dir(const char* path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool is_reg_file(const char* path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static Entry* add_entry(Scan* scan)
{
    if (scan->count == scan->capacity) {
        scan->capacity = scan->capacity != 0 ? scan->capacity * 2 : 256;
        scan->entries =
            realloc(scan->entries, scan->capacity * sizeof(*scan->entries));
        if (scan->entries == NULL) {
            abort();
        }
    }
    Entry* e = &scan->entries[scan->count];
    memset(e, 0, sizeof(*e));
    e->mod = -1;
    e->mep1_pack = -1;
    e->order = scan->count++;
    return e;
}

static void entry_free_fields(Entry* e)
{
    free(e->disc_path);
    free(e->host_path);
    free(e->convert_name);
    free(e->label);
    free(e->cache_path);
    free(e->like_path);
    e->disc_path = NULL;
    e->host_path = NULL;
    e->convert_name = NULL;
    e->label = NULL;
    e->cache_path = NULL;
    e->like_path = NULL;
}

enum { SCAN_MAX_DEPTH = 32 };

/* Every regular file under `dir`; `rel` is the path so far, from the
 * mod's files/ or assets/ folder */
static void scan_tree(Scan* scan, int mod, bool asset, const char* dir,
                      const char* rel, int depth)
{
    if (depth > SCAN_MAX_DEPTH) {
        return;
    }
    char** names = NULL;
    int n = list_visible(dir, &names);
    for (int i = 0; i < n; i++) {
        char* path = join(dir, names[i], NULL);
        char* sub = rel[0] != '\0' ? join(rel, names[i], NULL) : strdup(names[i]);
        struct stat st;
#ifdef _WIN32
        const int st_ok = stat(path, &st) == 0;
#else
        /* lstat avoids following symlink cycles out of the mod folder */
        const int st_ok = lstat(path, &st) == 0 && !S_ISLNK(st.st_mode);
#endif
        if (st_ok && S_ISDIR(st.st_mode)) {
            scan_tree(scan, mod, asset, path, sub, depth + 1);
        } else if (st_ok && S_ISREG(st.st_mode)) {
            Entry* e = add_entry(scan);
            e->mod = mod;
            e->asset = asset;
            e->host_path = path;
            e->size = (size_t) st.st_size;
            e->label = join(tgg_mods_id(mod), asset ? "assets" : "files", sub);
            e->convert_name = sub;
            path = NULL;
            sub = NULL;
        }
        free(path);
        free(sub);
        free(names[i]);
    }
    free(names);
}

static int by_disc_name(const void* a, const void* b)
{
    return strcasecmp(((const GcDvdFile*) a)->path,
                      ((const GcDvdFile*) b)->path);
}

static int by_winner(const void* a, const void* b)
{
    const Entry* x = a;
    const Entry* y = b;
    int c = strcmp(x->disc_path, y->disc_path);
    if (c != 0) {
        return c;
    }
    if (x->rank != y->rank) {
        return x->rank < y->rank ? -1 : 1;
    }
    return x->order < y->order ? -1 : x->order > y->order;
}

/* Conversion */

typedef struct Job {
    const TggConvert* ctx;
    Entry* entries;
    size_t* index;
    const char* cache_dir;
    const char* suffix;
} Job;

typedef struct Collect {
    TggPack* pack;
    TggQuality quality;
} Collect;

static void collect(void* user, const char* name, uint64_t hash,
                    uint32_t disc_size, const uint8_t* native,
                    size_t native_size, const TggQuality* q)
{
    Collect* c = user;
    tgg_pack_add(c->pack, name, hash, disc_size, native, native_size);
    c->quality.raw_relocs += q->raw_relocs;
    c->quality.interior += q->interior;
    c->quality.unrelocated += q->unrelocated;
    c->quality.ambiguous_unions += q->ambiguous_unions;
    c->quality.overlaps += q->overlaps;
    c->quality.untyped_bytes += q->untyped_bytes;
}

static uint64_t problems(const TggQuality* q)
{
    return q->raw_relocs + q->interior + q->unrelocated +
           q->ambiguous_unions + q->overlaps;
}

static uint8_t* read_host_file(const char* path, size_t size)
{
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    uint8_t* bytes = malloc(size != 0 ? size : 1);
    if (bytes != NULL && fread(bytes, 1, size, f) != size) {
        free(bytes);
        bytes = NULL;
    }
    fclose(f);
    return bytes;
}

static void convert_entry(size_t k, void* user)
{
    Job* job = user;
    Entry* e = &job->entries[job->index[k]];
    uint8_t* bytes = read_host_file(e->host_path, e->size);
    if (bytes == NULL) {
        snprintf(e->error, sizeof(e->error), "can't read the file");
        return;
    }
    char sha[65];
    tgg_sha256_hex(bytes, e->size, sha);
    for (int i = 0; i < 32; i++) {
        unsigned byte;
        sscanf(sha + 2 * i, "%2x", &byte);
        e->sha256[i] = (uint8_t) byte;
    }
    /* The same bytes convert differently under another name (a stage file
     * converted as the stage it stands in for, and as an asset) */
    uint32_t name_hash = 2166136261u;
    for (const char* c = e->convert_name; *c != '\0'; c++) {
        name_hash = (name_hash ^ (uint8_t) tolower((unsigned char) *c)) * 16777619u;
    }
    size_t size = strlen(job->cache_dir) + strlen(job->suffix) + 90;
    e->cache_path = malloc(size);
    snprintf(e->cache_path, size, "%s/%s-%08x%s", job->cache_dir, sha, name_hash,
             job->suffix);

    if (host_archives_check(job->ctx, e->cache_path) == HOST_PACK_OK) {
        e->ok = true;
        free(bytes);
        return;
    }
    Collect mine = { .pack = tgg_pack_new() };
    char err[sizeof(e->error)];
    int64_t n = tgg_convert_file(job->ctx, e->convert_name, bytes, e->size,
                                 collect, &mine, err, sizeof(err));
    free(bytes);
    if (n < 0) {
        snprintf(e->error, sizeof(e->error), "%s", err);
    } else if (!host_mkdirs(job->cache_dir) ||
               !tgg_pack_write(mine.pack, job->ctx, e->cache_path, err,
                               sizeof(err)))
    {
        snprintf(e->error, sizeof(e->error), "can't cache the conversion: %s",
                 err);
    } else {
        e->ok = true;
        if (n == 0) {
            snprintf(e->warning, sizeof(e->warning),
                     "no archives in it that the converter knows how to read");
        } else if (!e->asset) {
            /* A file that converts worse than the one it replaces */
            size_t vanilla_size;
            uint8_t* vanilla = gc_dvd_read_file(e->disc_path, &vanilla_size);
            if (vanilla != NULL) {
                Collect theirs = { .pack = tgg_pack_new() };
                if (tgg_convert_file(job->ctx, e->convert_name, vanilla,
                                     vanilla_size, collect, &theirs, err,
                                     sizeof(err)) >= 0 &&
                    problems(&mine.quality) > problems(&theirs.quality))
                {
                    snprintf(e->warning, sizeof(e->warning),
                             "converts worse than the disc's file: %llu "
                             "unconverted places (rawrel %llu, inter %llu, "
                             "unrel %llu, ambig %llu, ovrlp %llu) against "
                             "%llu",
                             (unsigned long long) problems(&mine.quality),
                             (unsigned long long) mine.quality.raw_relocs,
                             (unsigned long long) mine.quality.interior,
                             (unsigned long long) mine.quality.unrelocated,
                             (unsigned long long) mine.quality.ambiguous_unions,
                             (unsigned long long) mine.quality.overlaps,
                             (unsigned long long) problems(&theirs.quality));
                }
                tgg_pack_free(theirs.pack);
                free(vanilla);
            }
        }
    }
    tgg_pack_free(mine.pack);
}

/* Whether a costume the mod replaces differs from the disc's only in what
 * can't affect play, by the converter library's comparison. A file that
 * can't be read counts. */
static void check_costume(size_t k, void* user)
{
    Job* job = user;
    Entry* e = &job->entries[job->index[k]];
    size_t vanilla_size;
    uint8_t* vanilla = gc_dvd_read_file(e->like_path != NULL ? e->like_path : e->disc_path, &vanilla_size);
    uint8_t* modded = read_host_file(e->host_path, e->size);
    if (vanilla != NULL && modded != NULL) {
        char why[sizeof(e->looks_why)] = "layout";
        int verdict = tgg_costume_check(vanilla, vanilla_size, modded, e->size,
                                        why, sizeof(why));
        if (verdict > 0) {
            e->looks_free = true;
        } else if (verdict == 0) {
            snprintf(e->looks_why, sizeof(e->looks_why),
                     "costume changes %s's %s", e->convert_name, why);
        }
    }
    free(vanilla);
    free(modded);
}

/* Whether a stage, effect or HUD file stands in for the disc's only in
 * looks, by the converter library's comparison. A file that can't be read
 * counts. */
static void check_looks(size_t k, void* user)
{
    Job* job = user;
    Entry* e = &job->entries[job->index[k]];
    size_t vanilla_size;
    uint8_t* vanilla = gc_dvd_read_file(e->like_path, &vanilla_size);
    uint8_t* modded = read_host_file(e->host_path, e->size);
    if (vanilla != NULL && modded != NULL) {
        char why[sizeof(e->looks_why)] = "layout";
        if (tgg_looks_check(job->ctx, e->like_path, vanilla, vanilla_size, modded, e->size, why,
                            sizeof(why)) > 0)
        {
            e->looks_free = true;
        } else {
            snprintf(e->looks_why, sizeof(e->looks_why), "%s", why);
        }
    } else {
        snprintf(e->looks_why, sizeof(e->looks_why), "can't be read");
    }
    free(vanilla);
    free(modded);
}

/* Whether the file counts toward the mod-set id */
static bool file_counts(const Entry* e)
{
    return !e->asset && !host_free_path(e->disc_path) && !e->looks_free;
}

static double elapsed(const struct timespec* start)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double) (now.tv_sec - start->tv_sec) +
           (double) (now.tv_nsec - start->tv_nsec) / 1e9;
}

/* Cache files made by another converter or other types */
static void prune_cache(const char* dir, const char* suffix)
{
    DIR* d = opendir(dir);
    if (d == NULL) {
        return;
    }
    size_t keep = strlen(suffix);
    for (struct dirent* e; (e = readdir(d)) != NULL;) {
        size_t n = strlen(e->d_name);
        if (n > 5 && strcmp(e->d_name + n - 5, ".pack") == 0 &&
            (n < keep || strcmp(e->d_name + n - keep, suffix) != 0))
        {
            char* path = join(dir, e->d_name, NULL);
            unlink(path);
            free(path);
        }
    }
    closedir(d);
}

/* ---- Files mods add while they start (tgg/files.h) ---------------------------
 * tgg_files_add puts a file from anywhere on this machine on the disc, named by
 * its contents; tgg_files_replace serves one in place of a menu or trophy file,
 * or adds a stage, effect or HUD file that the game loads in place of the
 * disc's (host_file_name). Both convert and check the file as a mod's own, and
 * the whole overlay is registered again with it. Neither enters the mod-set id:
 * an added costume only reaches a match through the costume_file event, and a
 * stage, effect or HUD file through host_file_name, which keep them out of
 * netplay unless they change nothing but looks. */

typedef struct Hotload {
    char like_path[128];
    Entry* entry;
} Hotload;

typedef struct Added {
    const TggConvert* ctx;
    char* cache_dir;
    char suffix[64];
    GcOverlayFile* files; /* the whole overlay */
    size_t count;
    size_t cap;
    Entry** entries; /* each file added, for tgg_file_looks_only */
    size_t n_entries;
    size_t cap_entries;
    const Entry* scan_entries; /* winning entries from host_mods_load, for tgg_file_looks_only */
    size_t n_scan_entries;
    Hotload* hotloads; /* offline-only runtime overrides (tgg.files.hotload) */
    size_t n_hotloads;
    size_t cap_hotloads;
    bool open; /* while the mods' TGG_INIT runs */
} Added;

static Added added;

static Entry* added_entry(const char* disc_path)
{
    for (size_t i = added.n_entries; i > 0; i--) {
        if (strcasecmp(added.entries[i - 1]->disc_path, disc_path) == 0) {
            return added.entries[i - 1];
        }
    }
    return NULL;
}

/* Convert, and for a costume check, the file at host_path as disc_path;
 * NULL with the log saying why */
static Entry* add_file_err(const char* host_path, const char* disc_path,
                           const char* convert_name, const char* like_path,
                           bool asset, char* err, size_t err_cap)
{
    struct stat st;
    if (stat(host_path, &st) != 0 || !S_ISREG(st.st_mode)) {
        printf("mods: %s: can't read the file\n", host_path);
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "can't read the file");
        }
        return NULL;
    }
    Entry* e = calloc(1, sizeof *e);
    e->disc_path = strdup(disc_path);
    e->host_path = strdup(host_path);
    e->convert_name = strdup(convert_name);
    e->label = strdup(host_path);
    e->like_path = like_path != NULL ? strdup(like_path) : NULL;
    e->size = (size_t) st.st_size;
    e->asset = asset;
    e->convertible = tgg_convert_is_archive_name(e->convert_name);
    size_t zero = 0;
    Job job = { added.ctx, e, &zero, added.cache_dir, added.suffix };
    if (e->convertible) {
        convert_entry(0, &job);
        if (e->ok && host_archives_map(added.ctx, e->cache_path) != HOST_PACK_OK) {
            snprintf(e->error, sizeof(e->error), "can't read the converted archives");
            e->ok = false;
        }
    } else {
        e->ok = true;
    }
    if (!e->ok) {
        printf("mods: %s: didn't convert: %s\n", host_path, e->error);
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "%s", e->error[0] != '\0' ? e->error : "conversion failed");
        }
        entry_free_fields(e);
        free(e);
        return NULL;
    }
    if (e->warning[0] != '\0') {
        printf("mods: %s: %s (see %s/guides/skins-and-files#dat-files)\n", e->label, e->warning,
               tgg_game_docs_url);
    }
    if (like_path != NULL && is_costume_candidate(like_path)) {
        check_costume(0, &job);
    } else if (like_path != NULL && is_skin_candidate(like_path)) {
        check_looks(0, &job);
    }
    if (added.n_entries == added.cap_entries) {
        added.cap_entries = added.cap_entries != 0 ? added.cap_entries * 2 : 16;
        added.entries = realloc(added.entries, added.cap_entries * sizeof(*added.entries));
    }
    added.entries[added.n_entries++] = e;
    return e;
}

static Entry* add_file(const char* host_path, const char* disc_path,
                       const char* convert_name, const char* like_path,
                       bool asset)
{
    return add_file_err(host_path, disc_path, convert_name, like_path, asset, NULL, 0);
}

/* Serve e at its disc path, in place of whatever had it, and register the
 * overlay again */
static void overlay_put(const Entry* e)
{
    size_t at = added.count;
    for (size_t i = 0; i < added.count; i++) {
        if (strcasecmp(added.files[i].disc_path, e->disc_path) == 0) {
            at = i;
            break;
        }
    }
    if (at == added.count) {
        if (added.count == added.cap) {
            added.cap = added.cap != 0 ? added.cap * 2 : 16;
            added.files = realloc(added.files, added.cap * sizeof(*added.files));
        }
        added.count++;
    }
    added.files[at] = (GcOverlayFile) {
        .disc_path = e->disc_path,
        .host_path = e->host_path,
        .size = e->size,
    };
    host_disc_overlay(added.files, added.count);
}

static bool adding(const char* what)
{
    if (!added.open) {
        printf("mods: %s only works in TGG_INIT\n", what);
    }
    return added.open;
}

int tgg_files_add(const char* host_path, const char* like, char* out, int cap)
{
    if (!adding("tgg_files_add") || host_path == NULL || out == NULL || cap <= 0) {
        return -1;
    }
    struct stat st;
    uint8_t* bytes = NULL;
    if (stat(host_path, &st) == 0 && S_ISREG(st.st_mode)) {
        bytes = read_host_file(host_path, (size_t) st.st_size);
    }
    if (bytes == NULL) {
        printf("mods: %s: can't read the file\n", host_path);
        return -1;
    }
    char sha[65];
    tgg_sha256_hex(bytes, (size_t) st.st_size, sha);
    free(bytes);
    /* The extension is the file's own, lowercase, which is how the port knows
     * an archive */
    const char* base = strrchr(host_path, '/');
    base = base != NULL ? base + 1 : host_path;
    const char* dot = strrchr(base, '.');
    char ext[16] = "";
    for (size_t i = 0; dot != NULL && dot[i] != '\0' && i + 1 < sizeof ext; i++) {
        ext[i] = (char) tolower((unsigned char) dot[i]);
    }
    /* The game keeps file names in 32 bytes (lbFileGetFullName) */
    char disc_path[32];
    if (snprintf(disc_path, sizeof disc_path, "/added/%.16s%s", sha, ext) >= (int) sizeof disc_path) {
        printf("mods: %s: the extension is too long for the game's file names\n", host_path);
        return -1;
    }
    if (snprintf(out, (size_t) cap, "%s", disc_path) >= cap) {
        return -1;
    }
    if (added_entry(disc_path) != NULL) {
        return 0;
    }
    char like_path[128] = "";
    if (like != NULL) {
        snprintf(like_path, sizeof like_path, "%s%s", like[0] == '/' ? "" : "/", like);
    }
    /* A costume converts under the name of the one it stands in for, whose
     * roots it holds */
    Entry* e = add_file(host_path, disc_path, like != NULL ? like_path + 1 : base,
                        like != NULL ? like_path : NULL, true);
    if (e == NULL) {
        return -1;
    }
    overlay_put(e);
    if (e->like_path != NULL && is_skin_candidate(e->like_path)) {
        /* tgg_files_replace says what became of it */
    } else if (e->like_path != NULL && is_costume_candidate(e->like_path)) {
        printf("mods: added %s as %s, for %s (%s)\n", host_path, disc_path, like_path + 1,
               e->looks_free ? "looks only" : e->looks_why[0] != '\0' ? e->looks_why
                                                                         : "not checked");
    } else {
        printf("mods: added %s as %s\n", host_path, disc_path);
    }
    return 0;
}

int host_files_add_gameplay(const char* host_path, const char* like, char* out, int cap)
{
    if (tgg_files_add(host_path, like, out, cap) != 0) {
        return -1;
    }
    struct stat st;
    uint8_t* bytes = stat(host_path, &st) == 0 ? read_host_file(host_path, (size_t) st.st_size) : NULL;
    if (bytes == NULL) {
        return -1;
    }
    char hex[65];
    uint8_t sha[32];
    tgg_sha256_hex(bytes, (size_t) st.st_size, hex);
    free(bytes);
    for (int i = 0; i < 32; i++) {
        unsigned byte;
        sscanf(hex + i * 2, "%2x", &byte);
        sha[i] = (uint8_t) byte;
    }
    tgg_mods_add_counted_file(out, sha);
    return 0;
}

int tgg_costume_add_(const void* self, const tgg_costume* costume)
{
    const int mod = tgg_mods_of(self);
    if (!adding("tgg_costume_add") || costume == NULL || costume->id == NULL ||
        costume->fighter == NULL || costume->file == NULL || mod < 0)
    {
        printf("mods: tgg_costume_add needs an id, a fighter and a file\n");
        return -1;
    }
    return host_costume_add(mod, costume->id, costume->fighter, costume->file, costume->like,
                            costume->portrait, costume->stock_icon);
}

/* A stage, effect or HUD file in place of the disc's: added like a costume,
 * under a name of its own, and loaded where the game asks for the disc's
 * (host_file_name) */
static int replace_skin(const char* path, const char* host_path)
{
    char out[32];
    if (tgg_files_add(host_path, path, out, sizeof out) != 0) {
        return -1;
    }
    Entry* e = added_entry(out);
    if (e == NULL) {
        return -1;
    }
    if (e->like_path == NULL || strcasecmp(e->like_path, path) != 0) {
        printf("mods: tgg_files_replace: %s is already on the disc as another file, so it can't "
               "stand in for %s too\n",
               host_path, path + 1);
        return -1;
    }
    for (size_t i = 0; i < added.n_entries; i++) {
        Entry* other = added.entries[i];
        if (other != e && other->skin && strcasecmp(other->like_path, path) == 0) {
            other->skin = false; /* the last one wins */
        }
    }
    e->skin = true;
    e->shown = 0;
    if (e->looks_free) {
        printf("mods: %s now comes from %s\n", path + 1, host_path);
    } else {
        printf("mods: %s now comes from %s, except in netplay matches: it changes more than "
               "looks (%s)\n",
               path + 1, host_path, e->looks_why);
    }
    return 0;
}

int tgg_files_replace(const char* disc_path, const char* host_path)
{
    if (!adding("tgg_files_replace") || disc_path == NULL || host_path == NULL) {
        return -1;
    }
    char path[128];
    snprintf(path, sizeof path, "%s%s", disc_path[0] == '/' ? "" : "/", disc_path);
    if (DVDConvertPathToEntrynum(path) >= 0 && is_skin_candidate(path)) {
        return replace_skin(path, host_path);
    }
    if (!host_free_path(path) || DVDConvertPathToEntrynum(path) < 0) {
        printf("mods: tgg_files_replace: %s isn't a menu, trophy, stage, effect or HUD file on "
               "the disc\n",
               path);
        return -1;
    }
    Entry* e = add_file(host_path, path, path + 1, NULL, false);
    if (e == NULL) {
        return -1;
    }
    overlay_put(e);
    printf("mods: %s now comes from %s\n", path + 1, host_path);
    return 0;
}

int tgg_file_looks_only(const char* disc_path)
{
    if (disc_path == NULL) {
        return -1;
    }
    char path[128];
    snprintf(path, sizeof path, "%s%s", disc_path[0] == '/' ? "" : "/", disc_path);
    const Entry* e = added_entry(path);
    if (e != NULL) {
        return host_free_path(e->disc_path) || e->looks_free ? 1 : 0;
    }
    for (size_t i = added.n_entries; i > 0; i--) {
        e = added.entries[i - 1];
        if (e->skin && strcasecmp(e->like_path, path) == 0) {
            return e->looks_free ? 1 : 0; /* a stage, effect or HUD skin */
        }
    }
    for (size_t i = 0; i < added.count; i++) {
        if (strcasecmp(added.files[i].disc_path, path) == 0) {
            if (host_free_path(path)) {
                return 1;
            }
            for (size_t j = 0; j < added.n_scan_entries; j++) {
                if (added.scan_entries[j].disc_path != NULL &&
                    strcasecmp(added.scan_entries[j].disc_path, path) == 0)
                {
                    return added.scan_entries[j].looks_free ? 1 : 0;
                }
            }
            return 0; /* a mod's files/ */
        }
    }
    return DVDConvertPathToEntrynum(path) >= 0 ? 1 : -1;
}

static bool is_netplay(void)
{
    return host_rollback_enabled() || tgg_session_players() > 1;
}

static const Entry* find_hotload(const char* base)
{
    if (added.n_hotloads == 0 || is_netplay()) {
        return NULL;
    }
    for (size_t i = added.n_hotloads; i > 0; i--) {
        const Hotload* h = &added.hotloads[i - 1];
        if (h->entry != NULL && strcasecmp(h->like_path + 1, base) == 0) {
            return h->entry;
        }
    }
    return NULL;
}

static bool write_cached_copy(const char* dst, const uint8_t* bytes, size_t size)
{
    struct stat st;
    if (stat(dst, &st) == 0 && S_ISREG(st.st_mode) && (size_t) st.st_size == size) {
        return true;
    }
    if (!host_mkdirs_for(dst)) {
        return false;
    }
    char tmp[1088];
    if (snprintf(tmp, sizeof tmp, "%s.~new", dst) >= (int) sizeof tmp) {
        return false;
    }
    FILE* f = fopen(tmp, "wb");
    bool ok = f != NULL && (size == 0 || fwrite(bytes, 1, size, f) == size);
    ok = f != NULL && fclose(f) == 0 && ok;
    if (ok) {
        ok = rename(tmp, dst) == 0;
    }
    if (!ok) {
        unlink(tmp);
    }
    return ok;
}

typedef struct LoadedCostume {
    int kind;
    int costume;
    char disc_file[64];
} LoadedCostume;

static LoadedCostume loaded_costumes[64];
static size_t n_loaded_costumes;

static void record_costume_disc_file(int kind, int costume, const char* disc_file)
{
    if (disc_file == NULL || disc_file[0] == '\0') {
        return;
    }
    const char* base = disc_file[0] == '/' ? disc_file + 1 : disc_file;
    for (size_t i = 0; i < n_loaded_costumes; i++) {
        if (loaded_costumes[i].kind == kind && loaded_costumes[i].costume == costume) {
            snprintf(loaded_costumes[i].disc_file, sizeof loaded_costumes[i].disc_file, "%s", base);
            return;
        }
    }
    if (n_loaded_costumes < sizeof(loaded_costumes) / sizeof(loaded_costumes[0])) {
        LoadedCostume* c = &loaded_costumes[n_loaded_costumes++];
        c->kind = kind;
        c->costume = costume;
        snprintf(c->disc_file, sizeof c->disc_file, "%s", base);
    }
}

const char* host_costume_disc_file(int kind, int costume)
{
    for (size_t i = 0; i < n_loaded_costumes; i++) {
        if (loaded_costumes[i].kind == kind && loaded_costumes[i].costume == costume) {
            return loaded_costumes[i].disc_file;
        }
    }
    return NULL;
}

int host_files_hotload(const char* disc_path, const char* host_path,
                       int* looks_only, int* live_swapped,
                       char* why, size_t why_cap,
                       char* err, size_t err_cap)
{
    if (looks_only != NULL) {
        *looks_only = 0;
    }
    if (live_swapped != NULL) {
        *live_swapped = 0;
    }
    if (why != NULL && why_cap > 0) {
        why[0] = '\0';
    }
    if (err != NULL && err_cap > 0) {
        err[0] = '\0';
    }
    if (is_netplay()) {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "hotload is offline only");
        }
        return -1;
    }
    if (added.ctx == NULL || added.cache_dir == NULL) {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "mod file loader not ready");
        }
        return -1;
    }
    if (disc_path == NULL || disc_path[0] == '\0' || host_path == NULL || host_path[0] == '\0') {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "missing disc_path or file");
        }
        return -1;
    }
    if (strstr(disc_path, "..") != NULL || strchr(disc_path, '\\') != NULL) {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "invalid disc path");
        }
        return -1;
    }
    char path[128];
    if (snprintf(path, sizeof path, "%s%s", disc_path[0] == '/' ? "" : "/", disc_path) >=
        (int) sizeof path)
    {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "disc path is too long");
        }
        return -1;
    }
    if (DVDConvertPathToEntrynum(path) < 0) {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "%s is not on the disc", path + 1);
        }
        return -1;
    }
    if (!is_costume_candidate(path) && !is_skin_candidate(path) && !host_free_path(path)) {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "%s is not a reloadable asset", path + 1);
        }
        return -1;
    }
    struct stat st;
    if (stat(host_path, &st) != 0 || !S_ISREG(st.st_mode)) {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "file not found");
        }
        return -1;
    }
    if (st.st_size <= 0 || (uint64_t) st.st_size > (32u << 20)) {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "file size must be between 1 B and 32 MB");
        }
        return -1;
    }
    const size_t size = (size_t) st.st_size;
    uint8_t* bytes = read_host_file(host_path, size);
    if (bytes == NULL) {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "can't read file");
        }
        return -1;
    }
    char sha[65];
    tgg_sha256_hex(bytes, size, sha);

    const char* dot = strrchr(path, '.');
    char ext[16] = "";
    for (size_t i = 0; dot != NULL && dot[i] != '\0' && i + 1 < sizeof ext; i++) {
        ext[i] = (char) tolower((unsigned char) dot[i]);
    }
    char disc_alias[32];
    if (snprintf(disc_alias, sizeof disc_alias, "/added/%.16s%s", sha, ext) >=
        (int) sizeof disc_alias)
    {
        free(bytes);
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "extension is too long");
        }
        return -1;
    }
    char cached_copy[1024];
    if (snprintf(cached_copy, sizeof cached_copy, "%s/hotload-%s%s", added.cache_dir, sha, ext) >=
        (int) sizeof cached_copy)
    {
        free(bytes);
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "cache path is too long");
        }
        return -1;
    }
    if (!write_cached_copy(cached_copy, bytes, size)) {
        free(bytes);
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "can't stage hotload copy");
        }
        return -1;
    }
    free(bytes);

    Entry* e = NULL;
    for (size_t i = added.n_entries; i > 0; i--) {
        Entry* cand = added.entries[i - 1];
        if (strcasecmp(cand->disc_path, disc_alias) == 0 && cand->like_path != NULL &&
            strcasecmp(cand->like_path, path) == 0)
        {
            e = cand;
            break;
        }
    }
    bool newly_added = false;
    if (e == NULL) {
        e = add_file_err(cached_copy, disc_alias, path + 1, path, true, err, err_cap);
        if (e == NULL) {
            return -1;
        }
        newly_added = true;
    }
    /* Fail closed before installing an overlay or swapping live fighters if the
     * converter produced 0 native archives (e.g. m-ex custom roots or wrong-slot
     * DAT), which would otherwise panic inside HSD_ArchiveParse. */
    if (e->convertible &&
        (e->cache_path == NULL || host_archives_pack_count(added.ctx, e->cache_path) <= 0))
    {
        if (err != NULL && err_cap > 0) {
            snprintf(err, err_cap, "%s",
                     e->warning[0] != '\0' ? e->warning : "no convertible archives in file");
        }
        if (newly_added && added.n_entries > 0 && added.entries[added.n_entries - 1] == e) {
            added.n_entries--;
            entry_free_fields(e);
            free(e);
        }
        return -1;
    }
    if (newly_added) {
        overlay_put(e);
    }

    Hotload* slot = NULL;
    for (size_t i = 0; i < added.n_hotloads; i++) {
        if (strcasecmp(added.hotloads[i].like_path, path) == 0) {
            slot = &added.hotloads[i];
            break;
        }
    }
    if (slot == NULL) {
        if (added.n_hotloads == added.cap_hotloads) {
            added.cap_hotloads = added.cap_hotloads != 0 ? added.cap_hotloads * 2 : 8;
            added.hotloads =
                realloc(added.hotloads, added.cap_hotloads * sizeof(*added.hotloads));
        }
        slot = &added.hotloads[added.n_hotloads++];
        snprintf(slot->like_path, sizeof slot->like_path, "%s", path);
    }
    slot->entry = e;

    const bool free_looks = host_free_path(path) || e->looks_free;
    if (looks_only != NULL) {
        *looks_only = free_looks ? 1 : 0;
    }
    if (!free_looks && why != NULL && why_cap > 0 && e->looks_why[0] != '\0') {
        snprintf(why, why_cap, "%s", e->looks_why);
    }
    int swapped = 0;
    if (is_costume_candidate(path)) {
        swapped = host_hotload_apply_live_fighters(path + 1);
    }
    if (live_swapped != NULL) {
        *live_swapped = swapped;
    }
    printf("mods: hotload %s -> %s (%s%s)\n", path + 1, e->disc_path,
           free_looks ? "looks only" : (e->looks_why[0] != '\0' ? e->looks_why : "gameplay"),
           swapped > 0 ? ", swapped live" : "");
    return 0;
}

int host_files_hotload_clear(const char* disc_path)
{
    if (disc_path == NULL || disc_path[0] == '\0') {
        added.n_hotloads = 0;
        printf("mods: hotload cleared all overrides\n");
        return host_hotload_apply_live_fighters(NULL);
    }
    char path[128];
    snprintf(path, sizeof path, "%s%s", disc_path[0] == '/' ? "" : "/", disc_path);
    for (size_t i = 0; i < added.n_hotloads; i++) {
        if (strcasecmp(added.hotloads[i].like_path, path) == 0) {
            added.hotloads[i] = added.hotloads[--added.n_hotloads];
            printf("mods: hotload cleared %s\n", path + 1);
            return is_costume_candidate(path) ? host_hotload_apply_live_fighters(path + 1) : 0;
        }
    }
    return 0;
}

void host_file_name(char* name, size_t cap)
{
    const char* base = name[0] == '/' ? name + 1 : name;
    const Entry* hot = find_hotload(base);
    if (hot != NULL) {
        snprintf(name, cap, "%s", hot->disc_path);
        return;
    }
    if (added.n_entries == 0) {
        return;
    }
    for (size_t i = added.n_entries; i > 0; i--) {
        Entry* e = added.entries[i - 1];
        if (!e->skin || strcasecmp(e->like_path + 1, base) != 0) {
            continue;
        }
        if (is_netplay() && !e->looks_free) {
            if (e->shown != 2) {
                printf("mods: %s is the disc's while rollback is on: %s changes more than looks "
                       "(%s)\n",
                       base, e->host_path, e->looks_why);
                e->shown = 2;
            }
            return;
        }
        e->shown = 1;
        snprintf(name, cap, "%s", e->disc_path);
        return;
    }
}

const char* host_costume_file(int kind, int costume, const char* disc_file)
{
    if (disc_file != NULL) {
        record_costume_disc_file(kind, costume, disc_file);
        const char* base = disc_file[0] == '/' ? disc_file + 1 : disc_file;
        const Entry* hot = find_hotload(base);
        if (hot != NULL) {
            return hot->disc_path;
        }
    }
    /* An added costume's slot: its own file, checked as an answer would be */
    const char* added_file = host_costume_added_file(kind, costume);
    if (added_file != NULL) {
        if (is_netplay() && tgg_file_looks_only(added_file) != 1) {
            printf("mods: %s loads as %s while rollback is on, since it changes more than looks\n",
                   added_file, disc_file);
            return disc_file;
        }
        return added_file;
    }
    tgg_costume_file c = { tgg_content_character_id(host_registry_character_of(kind)), costume, disc_file,
                           disc_file };
    tgg_emit_costume_file(&c);
    if (c.file == NULL || strcmp(c.file, disc_file) == 0) {
        return disc_file;
    }
    if (is_netplay() && tgg_file_looks_only(c.file) != 1) {
        printf("mods: %s stays the disc's while rollback is on: %s changes more than "
               "looks\n", disc_file, c.file);
        return disc_file;
    }
    return c.file;
}

typedef struct DiscTable {
    const GcDvdFile* files;
    size_t count;
} DiscTable;

static const GcDvdFile* find_disc_file(const DiscTable* table, const char* disc_path)
{
    if (table == NULL || disc_path == NULL || disc_path[0] == '\0') {
        return NULL;
    }
    char slashed[256];
    if (snprintf(slashed, sizeof slashed, "%s%s", disc_path[0] == '/' ? "" : "/", disc_path) >=
        (int) sizeof slashed)
    {
        return NULL;
    }
    GcDvdFile key = { .path = slashed };
    return bsearch(&key, table->files, table->count, sizeof(*table->files), by_disc_name);
}

static int32_t mep1_read_vanilla(void* user, const char* disc_path, uint8_t** out_data,
                                 size_t* out_len)
{
    const DiscTable* table = user;
    const GcDvdFile* hit = find_disc_file(table, disc_path);
    if (hit == NULL) {
        *out_data = NULL;
        *out_len = 0;
        return MELEE_PACK_READ_NOT_FOUND;
    }
    size_t size = 0;
    uint8_t* bytes = gc_dvd_read_file(hit->path, &size);
    if (bytes == NULL) {
        *out_data = NULL;
        *out_len = 0;
        return MELEE_PACK_READ_ERR;
    }
    *out_data = bytes;
    *out_len = size;
    return MELEE_PACK_READ_OK;
}

static void mep1_free_vanilla(void* user, uint8_t* data, size_t len)
{
    (void) user;
    (void) len;
    free(data);
}

static bool has_manifest_file(const char* dir)
{
    char* mf = join(dir, "manifest.json", NULL);
    const bool ok = is_reg_file(mf);
    free(mf);
    return ok;
}

static bool load_mep1_pack_into_scan(Scan* scan, const DiscTable* disc, const char* cache_dir,
                                     int mod, int mep1_pack, const char* pack_path,
                                     const char* display_name)
{
    char err[512] = "";
    MeleePack* pack = melee_pack_load(pack_path, mep1_read_vanilla, mep1_free_vanilla,
                                      (void*) disc, err, sizeof err);
    if (pack == NULL) {
        if (mod >= 0) {
            char why[700];
            snprintf(why, sizeof why, "MEP-1 pack %s failed: %s", display_name,
                     err[0] != '\0' ? err : "invalid pack");
            tgg_mods_refuse(mod, why);
        } else {
            printf("mods: mep1 pack %s: refused, %s\n", display_name,
                   err[0] != '\0' ? err : "invalid pack");
        }
        return false;
    }

    const char* pack_id = melee_pack_id(pack);
    const char* pack_ver = melee_pack_version(pack);
    const size_t n = melee_pack_entry_count(pack);
    const bool cosmetic = melee_pack_is_cosmetic(pack) != 0;
    const size_t first = scan->count;
    bool staged_ok = true;

    for (size_t i = 0; i < n; i++) {
        MeleePackEntry me;
        if (!melee_pack_entry(pack, i, &me)) {
            staged_ok = false;
            break;
        }
        char sha_hex[65];
        for (int b = 0; b < 32; b++) {
            snprintf(sha_hex + b * 2, 3, "%02x", me.sha256[b]);
        }
        const char* dot = strrchr(me.disc_path, '.');
        char ext[16] = "";
        for (size_t c = 0; dot != NULL && dot[c] != '\0' && c + 1 < sizeof ext; c++) {
            ext[c] = (char) tolower((unsigned char) dot[c]);
        }
        char staged_path[1024];
        if (snprintf(staged_path, sizeof staged_path, "%s/mep1/%s%s", cache_dir, sha_hex, ext) >=
                (int) sizeof staged_path ||
            !write_cached_copy(staged_path, me.data, me.data_len))
        {
            staged_ok = false;
            break;
        }

        const GcDvdFile* hit = find_disc_file(disc, me.disc_path);
        Entry* e = add_entry(scan);
        e->mod = mod;
        e->mep1 = true;
        e->mep1_pack = mep1_pack;
        e->asset = false;
        e->host_path = strdup(staged_path);
        e->size = me.data_len;
        memcpy(e->sha256, me.sha256, 32);
        e->looks_free = me.is_cosmetic != 0;
        if (!e->looks_free && me.reason != NULL && me.reason[0] != '\0') {
            snprintf(e->looks_why, sizeof e->looks_why, "%s", me.reason);
        }
        size_t label_cap = strlen(display_name) + strlen(pack_id) + strlen(me.file) + 4;
        e->label = malloc(label_cap);
        if (e->label == NULL) {
            abort();
        }
        snprintf(e->label, label_cap, "%s/%s:%s", display_name, pack_id, me.file);
        if (hit != NULL) {
            e->disc_path = strdup(hit->path);
            e->convert_name = strdup(hit->path + 1);
        } else {
            e->convert_name =
                strdup(me.disc_path[0] == '/' ? me.disc_path + 1 : me.disc_path);
        }
    }

    if (!staged_ok) {
        for (size_t k = first; k < scan->count; k++) {
            entry_free_fields(&scan->entries[k]);
        }
        scan->count = first;
        if (mod >= 0) {
            char why[700];
            snprintf(why, sizeof why, "MEP-1 pack %s: can't stage materialized files",
                     display_name);
            tgg_mods_refuse(mod, why);
        } else {
            printf("mods: mep1 pack %s: refused, can't stage materialized files\n", display_name);
        }
        melee_pack_free(pack);
        return false;
    }

    printf("mods: mep1 pack %s (%s %s): %zu %s (%s)\n", display_name, pack_id, pack_ver, n,
           n == 1 ? "file" : "files", cosmetic ? "cosmetic" : "gameplay");
    melee_pack_free(pack);
    return true;
}

typedef struct StandalonePack {
    char* path;
    char* name;
    bool refused;
} StandalonePack;

void host_mods_load(const TggConvert* ctx)
{
    /* Without a mods folder the game still runs the built-in modules */
    const char* root = host_mods_dir();
    const bool have_dir = is_dir(root);
    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);

    /* The built-in modules, then the manifests and the records of each
     * mod's library, read from the file */
    if (have_dir) {
        printf("mods: loading from %s\n", root);
    }
    int mod_count = tgg_mods_scan(have_dir ? root : NULL);

    /* Discover standalone MEP-1 packs directly in mods/ (`.zip` archives and
     * unpacked `pack.json` folders without a `manifest.json`). */
    StandalonePack* standalone = NULL;
    int standalone_count = 0;
    if (have_dir) {
        char** names = NULL;
        int n_root = list_visible(root, &names);
        for (int i = 0; i < n_root; i++) {
            char* path = join(root, names[i], NULL);
            const bool is_standalone_dir =
                is_dir(path) && !has_manifest_file(path) && melee_pack_is_pack(path) != 0;
            const bool is_standalone_zip = is_reg_file(path) && melee_pack_is_pack(path) != 0;
            if (is_standalone_dir || is_standalone_zip) {
                standalone = realloc(standalone, (size_t) (standalone_count + 1) *
                                                     sizeof(*standalone));
                if (standalone == NULL) {
                    abort();
                }
                standalone[standalone_count++] = (StandalonePack) {
                    .path = path,
                    .name = strdup(names[i]),
                    .refused = false,
                };
                path = NULL;
            }
            free(path);
            free(names[i]);
        }
        free(names);
    }

    if (mod_count == 0 && standalone_count == 0) {
        free(standalone);
        return;
    }

    GcDvdFile* disc;
    size_t disc_count;
    if (!gc_dvd_list_files(&disc, &disc_count)) {
        fprintf(stderr, "mods: can't list the disc's files\n");
        for (int i = 0; i < standalone_count; i++) {
            free(standalone[i].path);
            free(standalone[i].name);
        }
        free(standalone);
        return;
    }
    qsort(disc, disc_count, sizeof(*disc), by_disc_name);
    const DiscTable disc_table = { .files = disc, .count = disc_count };
    char* cache_dir = join(host_cache_dir(), "mods", NULL);

    Scan scan = { 0 };
    for (int mod = 0; mod < mod_count; mod++) {
        if (tgg_mods_refused(mod)) {
            continue; /* a built-in module has no folder */
        }
        const char* mod_path = tgg_mods_path(mod);
        if (mod_path == NULL || mod_path[0] == '\0') {
            continue;
        }
        const bool mod_has_mep1 = melee_pack_is_pack(mod_path) != 0;
        char* files = join(mod_path, "files", NULL);
        char* assets = join(mod_path, "assets", NULL);
        size_t first = scan.count;
        if (!mod_has_mep1) {
            scan_tree(&scan, mod, false, files, "", 0);
        }
        size_t overrides_end = scan.count;
        scan_tree(&scan, mod, true, assets, "", 0);
        free(files);
        free(assets);
        for (size_t k = first; k < scan.count; k++) {
            Entry* e = &scan.entries[k];
            if (k < overrides_end) {
                /* The disc's own spelling of the path, compared without
                 * case */
                const GcDvdFile* hit = find_disc_file(&disc_table, e->convert_name);
                if (hit != NULL) {
                    e->disc_path = strdup(hit->path);
                    /* named as the disc spells it, which the symbols are
                     * matched against */
                    free(e->convert_name);
                    e->convert_name = strdup(hit->path + 1);
                }
            } else {
                e->disc_path =
                    join("/mods", tgg_mods_id(mod), e->convert_name);
            }
        }
        /* Native MEP-1 packs inside the mod folder: `<mod>/pack.json` and/or
         * `<mod>/*.zip`. */
        if (mod_has_mep1) {
            load_mep1_pack_into_scan(&scan, &disc_table, cache_dir, mod, -1, mod_path,
                                     tgg_mods_id(mod));
        }
        if (!tgg_mods_refused(mod)) {
            char** names = NULL;
            int n_mod = list_visible(mod_path, &names);
            for (int i = 0; i < n_mod; i++) {
                char* sub = join(mod_path, names[i], NULL);
                if (!tgg_mods_refused(mod) && is_reg_file(sub) && melee_pack_is_pack(sub) != 0) {
                    char* label = join(tgg_mods_id(mod), names[i], NULL);
                    load_mep1_pack_into_scan(&scan, &disc_table, cache_dir, mod, -1, sub, label);
                    free(label);
                }
                free(sub);
                free(names[i]);
            }
            free(names);
        }
    }

    for (int p = 0; p < standalone_count; p++) {
        if (!load_mep1_pack_into_scan(&scan, &disc_table, cache_dir, -1, p, standalone[p].path,
                                      standalone[p].name))
        {
            standalone[p].refused = true;
        }
    }

    /* Refuse files the disc doesn't have */
    size_t kept = 0;
    for (size_t i = 0; i < scan.count; i++) {
        Entry* e = &scan.entries[i];
        if (e->disc_path == NULL) {
            printf("mods: %s: refused, it isn't a file on the disc. New files go in "
                   "assets/ (see %s/guides/skins-and-files#new-files-assets)\n",
                   e->label, tgg_game_docs_url);
            entry_free_fields(e);
            continue;
        }
        scan.entries[kept++] = *e;
    }
    scan.count = kept;

    /* Convert what holds archives, in parallel, before choosing which mod
     * wins a path: a mod refused for a broken file mustn't knock out
     * another mod's working one */
    char suffix[64];
    snprintf(suffix, sizeof(suffix), "-%016llx-v%u.pack",
             (unsigned long long) tgg_convert_fingerprint(ctx),
             tgg_convert_version());
    size_t* index = malloc((scan.count + 1) * sizeof(size_t));
    size_t jobs = 0;
    for (size_t i = 0; i < scan.count; i++) {
        Entry* e = &scan.entries[i];
        e->convertible = tgg_convert_is_archive_name(e->convert_name);
        if (e->convertible) {
            index[jobs++] = i;
        } else {
            e->ok = true;
        }
    }
    Job job = { ctx, scan.entries, index, cache_dir, suffix };
    host_parallel(jobs, convert_entry, &job);

    /* A costume that converted: does it differ from the disc's only in
     * textures and the like? MEP-1 entries already received their authoritative
     * verdict from melee_pack::verify_pack_with. */
    size_t costumes = 0;
    for (size_t i = 0; i < scan.count; i++) {
        Entry* e = &scan.entries[i];
        if (!e->mep1 && !e->asset && e->ok && e->convertible &&
            is_costume_candidate(e->disc_path))
        {
            index[costumes++] = i;
        }
    }
    host_parallel(costumes, check_costume, &job);

    /* A mod whose own archive or a file that can affect play didn't convert
     * can't run as made, so it's refused whole; a menu or trophy override that
     * didn't convert leaves the disc's file in its place. A mod overriding a
     * file that can affect play counts toward the mod-set id. */
    for (size_t i = 0; i < scan.count; i++) {
        Entry* e = &scan.entries[i];
        if (!e->ok && (e->asset || !host_free_path(e->disc_path))) {
            char why[700];
            snprintf(why, sizeof(why), "%s didn't convert: %s", e->label,
                     e->error);
            if (e->mod >= 0) {
                tgg_mods_refuse(e->mod, why);
            } else if (e->mep1_pack >= 0 && e->mep1_pack < standalone_count) {
                if (!standalone[e->mep1_pack].refused) {
                    printf("mods: mep1 pack %s: refused, %s\n",
                           standalone[e->mep1_pack].name, why);
                }
                standalone[e->mep1_pack].refused = true;
            }
        }
        if (e->mod >= 0) {
            if (file_counts(e)) {
                tgg_mods_mark_counted(e->mod, e->looks_why[0] != '\0'
                                                  ? e->looks_why
                                                  : "files that can affect play");
            } else if (e->looks_free) {
                tgg_mods_note_free(e->mod, e->mep1 ? "cosmetic pack (MEP-1)"
                                                   : "costume looks only");
            }
        }
    }

    /* The load order, and what can't load together; then the libraries
     * load and the hooks go in */
    tgg_mods_resolve();
    tgg_mods_allow_skip(host_synctest_enabled());
    host_registry_resolve();
    tgg_mods_load();
    host_registry_build();

    /* Only accepted mods' files are served, and the later mod in load
     * order wins a path */
    const int* order;
    int accepted = tgg_mods_order(&order);
    int* rank = malloc((size_t) (mod_count > 0 ? mod_count : 1) * sizeof(int));
    for (int i = 0; i < mod_count; i++) {
        rank[i] = -1;
    }
    for (int i = 0; i < accepted; i++) {
        rank[order[i]] = i;
    }
    kept = 0;
    for (size_t i = 0; i < scan.count; i++) {
        Entry* e = &scan.entries[i];
        if (e->mod >= 0) {
            e->rank = rank[e->mod];
        } else if (e->mep1_pack >= 0 && e->mep1_pack < standalone_count &&
                   !standalone[e->mep1_pack].refused)
        {
            e->rank = accepted + e->mep1_pack;
        } else {
            e->rank = -1;
        }
        if (e->rank >= 0) {
            scan.entries[kept++] = *e;
        } else {
            entry_free_fields(e);
        }
    }
    scan.count = kept;
    free(rank);
    for (int i = 0; i < standalone_count; i++) {
        free(standalone[i].path);
        free(standalone[i].name);
    }
    free(standalone);
    if (scan.count > 1) {
        qsort(scan.entries, scan.count, sizeof(Entry), by_winner);
    }
    kept = 0;
    for (size_t i = 0; i < scan.count; i++) {
        Entry* e = &scan.entries[i];
        if (i + 1 < scan.count &&
            strcmp(e->disc_path, scan.entries[i + 1].disc_path) == 0)
        {
            printf("mods: %s: %s lost to %s (see %s/guides/skins-and-files#when-two-mods-replace-the-same-file)\n",
                   e->disc_path, e->label, scan.entries[i + 1].label, tgg_game_docs_url);
            entry_free_fields(e);
            continue;
        }
        scan.entries[kept++] = *e;
    }
    scan.count = kept;

    size_t converted = 0, failed = 0;
    GcOverlayFile* files = calloc(scan.count + 1, sizeof(*files));
    size_t registered = 0;
    for (size_t i = 0; i < scan.count; i++) {
        Entry* e = &scan.entries[i];
        if (e->ok && e->cache_path != NULL &&
            host_archives_map(ctx, e->cache_path) != HOST_PACK_OK)
        {
            snprintf(e->error, sizeof(e->error),
                     "can't read the converted archives");
            e->ok = false;
        }
        if (e->warning[0] != '\0') {
            printf("mods: %s: %s (see %s/guides/skins-and-files#dat-files)\n", e->label,
                   e->warning, tgg_game_docs_url);
        }
        if (!e->ok) {
            /* The disc's file stays in its place */
            printf("mods: %s: left out, %s (see %s/guides/skins-and-files#what-gets-refused)\n",
                   e->label, e->error, tgg_game_docs_url);
            entry_free_fields(e);
            failed++;
            continue;
        }
        files[registered++] = (GcOverlayFile) {
            .disc_path = e->disc_path,
            .host_path = e->host_path,
            .size = e->size,
        };
        if (e->convertible) {
            converted++;
        }
        /* Every file of a counted mod enters the id: its code may read any of
         * them */
        if ((e->mod >= 0 && tgg_mods_counted(e->mod)) || file_counts(e)) {
            tgg_mods_add_counted_file(e->disc_path, e->sha256);
        }
    }
    host_disc_overlay(files, registered);
    prune_cache(cache_dir, suffix);
    printf("mods: %d of %d loaded, %zu files in use (%zu with archives), "
           "%zu left out, %.2f s\n",
           accepted, mod_count, registered, converted, failed,
           elapsed(&start));
    free(index);
    for (size_t i = 0; i < disc_count; i++) {
        free(disc[i].path);
    }
    free(disc);
    /* The entries stay allocated: the overlay's open callback reads
     * their host paths for as long as the game runs */

    /* What tgg_files_add and tgg_files_replace add to while mods start */
    added.ctx = ctx;
    added.cache_dir = cache_dir;
    snprintf(added.suffix, sizeof added.suffix, "%s", suffix);
    added.files = files;
    added.count = registered;
    added.cap = scan.count + 1;
    added.scan_entries = scan.entries;
    added.n_scan_entries = scan.count;

    tgg_mods_settings_load(host_settings_path());
    host_disc_add_counted();
    added.open = true;
    host_costumes_add_manifests();
    host_stages_add_files();
    tgg_mods_init();
    added.open = false;
    host_costumes_build();
    host_stages_build();
    host_saves_build();
}

int host_stage_offered(int stkind)
{
    tgg_stage_offered s = { tgg_content_stage_id(stkind), TGG_OFFER_ON };
    tgg_emit_stage_offered(&s);
    return s.state;
}
