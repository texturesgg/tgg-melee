/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Converted archives. The game reads its archives from the disc as they
 * are and parses them in place; on this build HSD_ArchiveParse asks for the
 * native copy instead (HSD_ArchiveNative). Those come from a pack that
 * `melee-dat convert --pack` writes from the disc's files, keyed by a hash
 * of each archive's disc bytes, so an archive is found wherever it was
 * loaded from: a whole file, a slice of a packed file, or a mod's file.
 */
#include <sysdolphin/baselib/archive.h>

#include <dolphin/os.h>

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"

typedef struct PackEntry {
    uint64_t hash;
    uint32_t size;
    uint32_t reserved;
    uint64_t offset;
    uint64_t native_size;
} PackEntry;

static const uint8_t* pack;
static const PackEntry* entries;
static uint32_t entry_count;

bool host_archives_open(const char* path)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) {
        if (fd >= 0) {
            close(fd);
        }
        return false;
    }
    void* map = mmap(NULL, (size_t) st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED || st.st_size < 16 || memcmp(map, "TGGP", 4) != 0) {
        return false;
    }
    pack = map;
    uint32_t version, count;
    memcpy(&version, pack + 4, 4);
    memcpy(&count, pack + 8, 4);
    if (version != 1 || 16 + (uint64_t) count * sizeof(PackEntry) >
                            (uint64_t) st.st_size)
    {
        return false;
    }
    entries = (const PackEntry*) (pack + 16);
    entry_count = count;
    return true;
}

/* 64-bit FNV-1a, as the pack is keyed */
static uint64_t hash(const uint8_t* bytes, size_t size)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < size; i++) {
        h ^= bytes[i];
        h *= 0x00000100000001b3ull;
    }
    return h;
}

static const PackEntry* find(uint64_t key, uint32_t size)
{
    uint32_t lo = 0, hi = entry_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (entries[mid].hash < key) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    for (; lo < entry_count && entries[lo].hash == key; lo++) {
        if (entries[lo].size == size) {
            return &entries[lo];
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
} copies[COPIES];

static void remember(const uint8_t* src, uint8_t* copy)
{
    size_t slot = ((uintptr_t) src >> 5) % COPIES;
    for (size_t i = 0; i < COPIES; i++) {
        size_t at = (slot + i) % COPIES;
        if (copies[at].src == src || copies[at].src == NULL) {
            free(copies[at].copy);
            copies[at].src = src;
            copies[at].copy = copy;
            return;
        }
    }
    OSPanic(__FILE__, __LINE__, "more than %d archives loaded at once", COPIES);
}

u8* HSD_ArchiveNative(const u8* src, size_t size, size_t* native_size)
{
    const PackEntry* entry = find(hash(src, size), (uint32_t) size);
    if (entry == NULL) {
        OSReport("archives: no native copy of a %zu-byte archive (hash "
                 "%016llx, header %08x %08x %08x %08x)\n",
                 size, (unsigned long long) hash(src, size),
                 __builtin_bswap32(((const u32*) src)[0]),
                 __builtin_bswap32(((const u32*) src)[1]),
                 __builtin_bswap32(((const u32*) src)[2]),
                 __builtin_bswap32(((const u32*) src)[3]));
        return NULL;
    }
    /* A copy, since the game writes to its archives (relocation, externs) */
    size_t bytes = (size_t) entry->native_size;
    uint8_t* copy = aligned_alloc(32, (bytes + 31) & ~(size_t) 31);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, pack + entry->offset, bytes);
    remember(src, copy);
    *native_size = bytes;
    return copy;
}
