/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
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

#include <stdlib.h>
#include <string.h>

#include "host.h"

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
