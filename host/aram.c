/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Copies the game starts into its memory that rollback has to know about
 * before they happen, each wrapped at link time (-Wl,--wrap).
 *
 * Disc and memory card reads: under rollback the state's pages are
 * read-only until written (track.c), and a read the disc thread does with a
 * system call can't fault, so the destination is logged and made writable
 * when the read is posted.
 *
 * ARAM under rollback. The game streams files into ARAM (HSD_DevCom) and
 * copies them back as it needs them, so ARAM holds simulation state too, and
 * a frame run on a guessed input may load something else over what the real
 * timeline still needs. ARAM is 16 MB and changes rarely, so rather than
 * saving it with every state, each copy into it keeps the bytes it overwrites
 * (ARQPostRequest is wrapped at link time), and a restore puts back what was
 * overwritten since the state was saved.
 */
#include <dolphin/ar.h>
#include <dolphin/arq.h>
#include <dolphin/card.h>
#include <dolphin/dvd.h>

#include <stdlib.h>
#include <string.h>

#include "host.h"

#ifdef TGG_NO_LINK_WRAP
/* A linker without --wrap (macOS): the definitions are named __real_<name>
 * instead (CMakeLists.txt), and the wrappers take the functions' own names */
#define __wrap_ARQPostRequest ARQPostRequest
#define __wrap_DVDReadAsyncPrio DVDReadAsyncPrio
#define __wrap_DVDReadPrio DVDReadPrio
#define __wrap_CARDReadAsync CARDReadAsync
#define __wrap_CARDRead CARDRead
#endif

void __real_ARQPostRequest(ARQRequest* task, u32 owner, u32 type, u32 priority, uintptr_t source,
                           uintptr_t dest, u32 length, ARQCallback callback);

typedef struct Undo {
    uint64_t seq;
    u32 addr;
    u32 len;
    uint8_t* old;
} Undo;

static struct {
    int on;
    uint64_t seq;
    Undo* log;
    int count, cap;
} aram;

void host_aram_track(bool on)
{
    aram.on = on;
    if (!on) {
        for (int i = 0; i < aram.count; i++) {
            free(aram.log[i].old);
        }
        aram.count = 0;
    }
}

uint64_t host_aram_mark(void)
{
    return ++aram.seq;
}

void host_aram_undo(uint64_t mark)
{
    uint8_t* base = ARGetStorageAddress();
    while (aram.count > 0 && aram.log[aram.count - 1].seq >= mark) {
        Undo* u = &aram.log[--aram.count];
        memcpy(base + u->addr, u->old, u->len);
        free(u->old);
    }
}

void host_aram_forget(uint64_t mark)
{
    int drop = 0;
    while (drop < aram.count && aram.log[drop].seq < mark) {
        free(aram.log[drop].old);
        drop++;
    }
    if (drop != 0) {
        memmove(aram.log, aram.log + drop, (size_t) (aram.count - drop) * sizeof(*aram.log));
        aram.count -= drop;
    }
}

void __wrap_ARQPostRequest(ARQRequest* task, u32 owner, u32 type, u32 priority, uintptr_t source,
                           uintptr_t dest, u32 length, ARQCallback callback)
{
    uint8_t* base = ARGetStorageAddress();
    if (aram.on && type == ARQ_TYPE_MRAM_TO_ARAM && base != NULL &&
        dest + length <= ARGetSize())
    {
        if (aram.count == aram.cap) {
            aram.cap = aram.cap != 0 ? aram.cap * 2 : 64;
            aram.log = realloc(aram.log, (size_t) aram.cap * sizeof(*aram.log));
            if (aram.log == NULL) {
                abort();
            }
        }
        Undo* u = &aram.log[aram.count++];
        u->seq = aram.seq;
        u->addr = (u32) dest;
        u->len = length;
        u->old = malloc(length);
        if (u->old == NULL) {
            abort();
        }
        memcpy(u->old, base + dest, length);
    }
    __real_ARQPostRequest(task, owner, type, priority, source, dest, length, callback);
}

BOOL __real_DVDReadAsyncPrio(DVDFileInfo* fileInfo, void* addr, s32 length, s32 offset,
                             DVDCallback callback, s32 prio);
s32 __real_DVDReadPrio(DVDFileInfo* fileInfo, void* addr, s32 length, s32 offset, s32 prio);
s32 __real_CARDReadAsync(const CARDFileInfo* fileInfo, void* addr, s32 length, s32 offset,
                         CARDCallback callback);
s32 __real_CARDRead(const CARDFileInfo* fileInfo, void* addr, s32 length, s32 offset);

BOOL __wrap_DVDReadAsyncPrio(DVDFileInfo* fileInfo, void* addr, s32 length, s32 offset,
                             DVDCallback callback, s32 prio)
{
    host_track_touch(addr, length > 0 ? (size_t) length : 0);
    return __real_DVDReadAsyncPrio(fileInfo, addr, length, offset, callback, prio);
}

s32 __wrap_DVDReadPrio(DVDFileInfo* fileInfo, void* addr, s32 length, s32 offset, s32 prio)
{
    host_track_touch(addr, length > 0 ? (size_t) length : 0);
    return __real_DVDReadPrio(fileInfo, addr, length, offset, prio);
}

s32 __wrap_CARDReadAsync(const CARDFileInfo* fileInfo, void* addr, s32 length, s32 offset,
                         CARDCallback callback)
{
    host_track_touch(addr, length > 0 ? (size_t) length : 0);
    return __real_CARDReadAsync(fileInfo, addr, length, offset, callback);
}

s32 __wrap_CARDRead(const CARDFileInfo* fileInfo, void* addr, s32 length, s32 offset)
{
    host_track_touch(addr, length > 0 ? (size_t) length : 0);
    return __real_CARDRead(fileInfo, addr, length, offset);
}
