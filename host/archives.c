/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Converted archives. The game reads its archives from the disc as they
 * are and parses them in place; on this build HSD_ArchiveParse asks for the
 * native copy instead (HSD_ArchiveNative). Those live in packs (the format
 * is in game/tools/dat-cli/src/pack.rs), keyed by a hash of each archive's
 * disc bytes, so an archive is found wherever it was loaded from: a whole
 * file, a slice of a packed file, or a mod's file.
 *
 * The vanilla pack is built from the player's disc the first time, and
 * again when the converter or its types change. Mods' converted files are
 * packs of their own, looked in first.
 */
#include <sysdolphin/baselib/archive.h>

#include <dolphin/os.h>

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "host.h"
#include "platform.h"
#include "convert/tgg_convert.h"
#include "dvd/tgg_dvd.h"

typedef struct PackEntry {
    uint64_t hash;
    uint32_t size;
    uint32_t reserved;
    uint64_t offset;
    uint64_t native_size;
} PackEntry;

_Static_assert(sizeof(PackEntry) == 32, "PackEntry must be 32 bytes");

#define PACK_FORMAT 2
#define PACK_HEADER 32

typedef struct Pack {
    const uint8_t* base;
    size_t size;
    const PackEntry* entries;
    uint32_t count;
} Pack;

static Pack* packs;
static size_t pack_count;

static HostPackStatus open_pack(const TggConvert* ctx, const char* path,
                                const uint8_t** base, size_t* size)
{
    const uint8_t* bytes;
    size_t length;
    switch (host_map_file(path, &bytes, &length)) {
    case HOST_MAP_OK:
        break;
    case HOST_MAP_MISSING:
        return HOST_PACK_MISSING;
    default:
        return HOST_PACK_BAD;
    }
    if (length < PACK_HEADER) {
        host_unmap_file(bytes, length);
        return HOST_PACK_BAD;
    }
    uint32_t format, count, converter;
    uint64_t fingerprint;
    memcpy(&format, bytes + 4, 4);
    memcpy(&count, bytes + 8, 4);
    memcpy(&converter, bytes + 12, 4);
    memcpy(&fingerprint, bytes + 16, 8);
    HostPackStatus status = HOST_PACK_OK;
    if (memcmp(bytes, "TGGP", 4) != 0 ||
        PACK_HEADER + (uint64_t) count * sizeof(PackEntry) >
            (uint64_t) length)
    {
        status = HOST_PACK_BAD;
    } else if (format != PACK_FORMAT || converter != tgg_convert_version() ||
               fingerprint != tgg_convert_fingerprint(ctx))
    {
        status = HOST_PACK_STALE;
    }
    *base = bytes;
    *size = length;
    return status;
}

HostPackStatus host_archives_check(const TggConvert* ctx, const char* path)
{
    const uint8_t* base;
    size_t size;
    HostPackStatus status = open_pack(ctx, path, &base, &size);
    if (status != HOST_PACK_MISSING) {
        host_unmap_file(base, size);
    }
    return status;
}

int64_t host_archives_pack_count(const TggConvert* ctx, const char* path)
{
    const uint8_t* base;
    size_t size;
    HostPackStatus status = open_pack(ctx, path, &base, &size);
    if (status == HOST_PACK_MISSING) {
        return -1;
    }
    int64_t count = -1;
    if (status == HOST_PACK_OK) {
        uint32_t raw;
        memcpy(&raw, base + 8, 4);
        count = (int64_t) raw;
    }
    host_unmap_file(base, size);
    return count;
}

HostPackStatus host_archives_map(const TggConvert* ctx, const char* path)
{
    const uint8_t* base;
    size_t size;
    HostPackStatus status = open_pack(ctx, path, &base, &size);
    if (status == HOST_PACK_MISSING) {
        return status;
    }
    if (status != HOST_PACK_OK) {
        host_unmap_file(base, size);
        return status;
    }
    Pack* grown = realloc(packs, (pack_count + 1) * sizeof(*packs));
    if (grown == NULL) {
        host_unmap_file(base, size);
        return HOST_PACK_BAD;
    }
    packs = grown;
    uint32_t count;
    memcpy(&count, base + 8, 4);
    packs[pack_count++] = (Pack) {
        .base = base,
        .size = size,
        .entries = (const PackEntry*) (base + PACK_HEADER),
        .count = count,
    };
    return HOST_PACK_OK;
}

static bool entry_in_bounds(const Pack* pack, const PackEntry* entry)
{
    return entry->offset <= (uint64_t) pack->size &&
           entry->native_size <= (uint64_t) pack->size - entry->offset;
}

static const PackEntry* find_in(const Pack* pack, uint64_t key, uint32_t size)
{
    uint32_t lo = 0, hi = pack->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (pack->entries[mid].hash < key) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    for (; lo < pack->count && pack->entries[lo].hash == key; lo++) {
        if (pack->entries[lo].size == size) {
            return &pack->entries[lo];
        }
    }
    return NULL;
}

/* The copy made for each disc buffer, so the copy is freed when the game
 * parses something else from the same memory. The game frees and reuses
 * its own buffers; this keeps one copy per buffer in use. */
#define COPIES 4096
static struct {
    const uint8_t* src;
    uint8_t* copy;
    size_t size;
} copies[COPIES];

/* A copy the game has let go of is freed a while later, not at once: a
 * rollback may restore a state that still uses it (host_archives_tick). */
static struct Retired {
    uint8_t* copy;
    unsigned tick;
} * retired;
static unsigned n_retired, retired_cap;
static unsigned ticks;
static unsigned keep_ticks;

static void free_copy(uint8_t* copy)
{
    host_track_copy_removed(copy);
    host_aligned_free(copy);
}

/* Copies a snapshot holds (snapshot.c): a retired one isn't freed while one
 * of them may put it back in use */
static struct Pin {
    uint8_t* copy;
    unsigned n;
} * pins;
static unsigned n_pins, pins_cap;

static bool pinned(const uint8_t* copy)
{
    for (unsigned i = 0; i < n_pins; i++) {
        if (pins[i].copy == copy) {
            return true;
        }
    }
    return false;
}

static void retire(uint8_t* copy)
{
    if (copy == NULL) {
        return;
    }
    if (keep_ticks == 0 && !pinned(copy)) {
        free_copy(copy);
        return;
    }
    for (unsigned i = 0; i < n_retired; i++) {
        if (retired[i].copy == copy) {
            return;
        }
    }
    if (n_retired == retired_cap) {
        retired_cap = retired_cap != 0 ? retired_cap * 2 : 256;
        retired = realloc(retired, retired_cap * sizeof(*retired));
        if (retired == NULL) {
            OSPanic(__FILE__, __LINE__, "out of memory");
        }
    }
    retired[n_retired].copy = copy;
    retired[n_retired].tick = ticks;
    n_retired++;
}

void host_archives_tick(unsigned keep)
{
    ticks++;
    keep_ticks = keep;
    unsigned kept = 0;
    for (unsigned i = 0; i < n_retired; i++) {
        if (ticks - retired[i].tick > keep && !pinned(retired[i].copy)) {
            free_copy(retired[i].copy);
        } else {
            retired[kept++] = retired[i];
        }
    }
    n_retired = kept;
}

void host_archives_pin(uint8_t* copy)
{
    for (unsigned i = 0; i < n_pins; i++) {
        if (pins[i].copy == copy) {
            pins[i].n++;
            return;
        }
    }
    if (n_pins == pins_cap) {
        pins_cap = pins_cap != 0 ? pins_cap * 2 : 256;
        pins = realloc(pins, pins_cap * sizeof(*pins));
        if (pins == NULL) {
            OSPanic(__FILE__, __LINE__, "out of memory");
        }
    }
    pins[n_pins].copy = copy;
    pins[n_pins].n = 1;
    n_pins++;
}

void host_archives_unpin(uint8_t* copy)
{
    for (unsigned i = 0; i < n_pins; i++) {
        if (pins[i].copy != copy) {
            continue;
        }
        if (--pins[i].n > 0) {
            return;
        }
        pins[i] = pins[--n_pins];
        /* Retired while pinned, without rollback to free it later: now */
        for (unsigned k = 0; keep_ticks == 0 && k < n_retired; k++) {
            if (retired[k].copy == copy) {
                free_copy(copy);
                retired[k] = retired[--n_retired];
                break;
            }
        }
        return;
    }
}

static void remember(const uint8_t* src, uint8_t* copy, size_t size)
{
    size_t slot = ((uintptr_t) src >> 5) % COPIES;
    for (size_t i = 0; i < COPIES; i++) {
        size_t at = (slot + i) % COPIES;
        if (copies[at].src == src || copies[at].src == NULL) {
            retire(copies[at].copy);
            copies[at].src = src;
            copies[at].copy = copy;
            copies[at].size = size;
            return;
        }
    }
    OSPanic(__FILE__, __LINE__, "more than %d archives loaded at once", COPIES);
}

/* The copies in use, without the empty slots */
static size_t in_use(uint8_t** out)
{
    size_t n = 0;
    for (size_t i = 0; i < COPIES; i++) {
        if (copies[i].copy != NULL) {
            out[n++] = copies[i].copy;
        }
    }
    return n;
}

static bool listed(uint8_t* const* list, size_t n, const uint8_t* copy)
{
    for (size_t i = 0; i < n; i++) {
        if (list[i] == copy) {
            return true;
        }
    }
    return false;
}

static uint8_t* before_restore[COPIES];
static size_t n_before_restore;

void host_archives_restore_begin(void)
{
    n_before_restore = in_use(before_restore);
}

void host_archives_restore_end(void)
{
    static uint8_t* now[COPIES];
    const size_t n = in_use(now);
    /* A copy in use again isn't to be freed; one no longer in use is */
    unsigned kept = 0;
    for (unsigned i = 0; i < n_retired; i++) {
        if (!listed(now, n, retired[i].copy)) {
            retired[kept++] = retired[i];
        }
    }
    n_retired = kept;
    for (size_t i = 0; i < n_before_restore; i++) {
        if (!listed(now, n, before_restore[i])) {
            retire(before_restore[i]);
        }
    }
}

void host_archives_each_state(void (*fn)(uint8_t* state, size_t size, void* user),
                              void* user)
{
    fn((uint8_t*) copies, sizeof(copies), user);
}

void host_archives_each(void (*fn)(uint8_t* copy, size_t size, void* user),
                        void* user)
{
    for (size_t i = 0; i < COPIES; i++) {
        if (copies[i].copy != NULL) {
            fn(copies[i].copy, copies[i].size, user);
        }
    }
}

/* While host_archive_private parses its own copy, the copy is already native */
static const u8* private_native;

u8* HSD_ArchiveNative(const u8* src, size_t size, size_t* native_size)
{
    if (src != NULL && src == private_native) {
        *native_size = size;
        return (u8*) src;
    }
    if (src == NULL && size > 0) {
        return NULL;
    }
    uint64_t key = tgg_hash(src, size);
    const Pack* pack = NULL;
    const PackEntry* entry = NULL;
    /* Packs mapped last are looked in first: mods before the disc */
    for (size_t i = pack_count; i > 0 && entry == NULL; i--) {
        pack = &packs[i - 1];
        entry = find_in(pack, key, (uint32_t) size);
    }
    if (entry == NULL) {
        if (src != NULL && size >= 16) {
            uint32_t hdr[4];
            memcpy(hdr, src, sizeof(hdr));
            OSReport("archives: no native copy of a %zu-byte archive (hash "
                     "%016llx, header %08x %08x %08x %08x)\n",
                     size, (unsigned long long) key,
                     __builtin_bswap32(hdr[0]), __builtin_bswap32(hdr[1]),
                     __builtin_bswap32(hdr[2]), __builtin_bswap32(hdr[3]));
        } else {
            OSReport("archives: no native copy of a %zu-byte archive (hash "
                     "%016llx)\n",
                     size, (unsigned long long) key);
        }
        return NULL;
    }
    if (!entry_in_bounds(pack, entry) ||
        entry->native_size > SIZE_MAX - (HOST_PAGE_SIZE - 1))
    {
        OSReport("archives: pack entry out of bounds (offset %llu, size %llu, pack %zu)\n",
                 (unsigned long long) entry->offset,
                 (unsigned long long) entry->native_size,
                 pack->size);
        return NULL;
    }
    /* A copy, since the game writes to its archives (relocation, externs) */
    size_t bytes = (size_t) entry->native_size;
    /* Whole pages, so rollback can watch a copy's pages alone (track.c) */
    const size_t pages = (bytes + HOST_PAGE_SIZE - 1) & ~(size_t) (HOST_PAGE_SIZE - 1);
    uint8_t* copy = host_aligned_alloc(HOST_PAGE_SIZE, pages);
    if (copy == NULL) {
        return NULL;
    }
    host_track_copy_added(copy, pages);
    memcpy(copy, pack->base + entry->offset, bytes);
    remember(src, copy, bytes);
    *native_size = bytes;
    return copy;
}

HSD_Archive* host_archive_private(const char* disc_path)
{
    size_t size = 0;
    uint8_t* bytes = tgg_dvd_read_file(disc_path, &size);
    if (bytes == NULL) {
        return NULL;
    }
    const uint64_t key = tgg_hash(bytes, size);
    const Pack* pack = NULL;
    const PackEntry* entry = NULL;
    for (size_t i = pack_count; i > 0 && entry == NULL; i--) {
        pack = &packs[i - 1];
        entry = find_in(pack, key, (uint32_t) size);
    }
    free(bytes);
    if (entry == NULL || !entry_in_bounds(pack, entry)) {
        return NULL;
    }
    /* Memory of the port's own: the game never frees it, and rollback
     * neither watches nor restores it */
    uint8_t* copy = host_aligned_alloc(32, (size_t) entry->native_size);
    HSD_Archive* archive = calloc(1, sizeof *archive);
    if (copy == NULL || archive == NULL) {
        host_aligned_free(copy);
        free(archive);
        return NULL;
    }
    memcpy(copy, pack->base + entry->offset, (size_t) entry->native_size);
    private_native = copy;
    const s32 parsed = HSD_ArchiveParse(archive, copy, (size_t) entry->native_size);
    private_native = NULL;
    if (parsed != 0) {
        host_aligned_free(copy);
        free(archive);
        return NULL;
    }
    return archive;
}

/* Building the vanilla pack */

typedef struct Build {
    const TggConvert* ctx;
    TggDvdFile* files;
    size_t count;
    TggPack* pack;
    atomic_size_t done;
    atomic_size_t failed;
    size_t total;
    struct timespec start;
} Build;

static double elapsed(const struct timespec* start)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double) (now.tv_sec - start->tv_sec) +
           (double) (now.tv_nsec - start->tv_nsec) / 1e9;
}

static void add_archive(void* user, const char* name, uint64_t key,
                        uint32_t disc_size, const uint8_t* native,
                        size_t native_size, const TggQuality* quality)
{
    /* A typed object running into a command script means the type is longer
     * than its data: the script's first words were converted as that type's
     * fields, and the game will read nonsense commands from them */
    if (quality->overlaps != 0) {
        fprintf(stderr,
                "archives: %s: %llu objects run into a script. A type is longer than "
                "its data, and game/tools/dat-cli convert says which.\n",
                name, (unsigned long long) quality->overlaps);
    }
    tgg_pack_add(user, name, key, disc_size, native, native_size);
}

static void convert_disc_file(size_t index, void* user)
{
    Build* build = user;
    const char* path = build->files[index].path;
    size_t size = 0;
    uint8_t* bytes = tgg_dvd_read_file(path, &size);
    char err[512];
    if (bytes == NULL) {
        fprintf(stderr, "archives: can't read %s from the disc\n", path);
        atomic_fetch_add(&build->failed, 1);
    } else {
        int64_t n = tgg_convert_file(build->ctx, path, bytes, size, add_archive,
                                     build->pack, err, sizeof(err));
        if (n < 0) {
            fprintf(stderr, "archives: %s\n", err);
            atomic_fetch_add(&build->failed, 1);
        }
        free(bytes);
    }
    size_t done = atomic_fetch_add(&build->done, 1) + 1;
    if (done % 100 == 0 || done == build->total) {
        printf("archives: converted %zu of %zu files (%.0f s)\n", done,
               build->total, elapsed(&build->start));
        fflush(stdout);
    }
}

bool host_archives_build(const TggConvert* ctx, const char* path)
{
    Build build = { .ctx = ctx };
    TggDvdFile* files;
    size_t count;
    if (!tgg_dvd_list_files(&files, &count)) {
        fprintf(stderr, "archives: can't list the disc's files\n");
        return false;
    }
    /* Only the files that hold archives; audio and video are most of the
     * disc */
    build.files = files;
    size_t kept = 0;
    for (size_t i = 0; i < count; i++) {
        if (tgg_convert_is_archive_name(files[i].path)) {
            files[kept++] = files[i];
        } else {
            free(files[i].path);
        }
    }
    build.count = build.total = kept;
    build.pack = tgg_pack_new();
    atomic_init(&build.done, 0);
    atomic_init(&build.failed, 0);
    clock_gettime(CLOCK_MONOTONIC, &build.start);
    printf("archives: converting %zu files from the disc into %s\n", kept, path);
    fflush(stdout);

    host_parallel(kept, convert_disc_file, &build);

    bool ok = atomic_load(&build.failed) == 0;
    char err[512] = "";
    if (!ok) {
        fprintf(stderr, "archives: %zu files failed. Is this the NTSC 1.02 "
                        "disc?\n", (size_t) atomic_load(&build.failed));
    } else if (!host_mkdirs_for(path)) {
        fprintf(stderr, "archives: can't create directory for %s\n", path);
        ok = false;
    } else if (!tgg_pack_write(build.pack, ctx, path, err, sizeof(err))) {
        fprintf(stderr, "archives: can't write the pack: %s\n", err);
        ok = false;
    } else {
        printf("archives: wrote %zu archives to %s in %.1f s\n",
               tgg_pack_count(build.pack), path, elapsed(&build.start));
    }
    tgg_pack_free(build.pack);
    for (size_t i = 0; i < kept; i++) {
        free(files[i].path);
    }
    free(files);
    return ok;
}
