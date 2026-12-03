/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Dolphin OS memory: MEM1 (24 MB page-aligned for rollback page tracking),
 * arena bounds, OSPhysicalToCached address translation, and the 32-byte
 * aligned GameCube heap allocator (OSInitAlloc / OSCreateHeap / OSAllocFromHeap).
 */
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dolphin/os.h>

#include "host.h"
#include "platform.h"

#define MEM1_SIZE (24u * 1024u * 1024u)
#define ARENA_START_OFFSET 0x4000u

#define HEAP_ALIGN 32u
#define HEAP_HEADER_SIZE 32u
#define HEAP_MIN_OBJECT_SIZE 64u

uintptr_t OSBaseAddress;
volatile OSHeapHandle __OSCurrHeap = -1;

static u8* mem1_start;
static u8* mem1_end;
static void* arena_lo;
static void* arena_hi;
static bool os_initialized;

/* ---- OSInit & address translation ---------------------------------------- */

#if NDEBUG
#undef OSPhysicalToCached
#undef OSPhysicalToUncached
#undef OSCachedToPhysical
#undef OSUncachedToPhysical
#undef OSCachedToUncached
#undef OSUncachedToCached
#endif

void OSInit(void)
{
    if (os_initialized) {
        return;
    }
    os_initialized = true;

    mem1_start = (u8*) host_aligned_alloc(HOST_PAGE_SIZE, MEM1_SIZE);
    if (mem1_start == NULL) {
        fprintf(stderr, "tgg-sdk: failed to allocate %u bytes for MEM1\n", MEM1_SIZE);
        abort();
    }
    memset(mem1_start, 0, MEM1_SIZE);
    mem1_end = mem1_start + MEM1_SIZE;
    OSBaseAddress = (uintptr_t) mem1_start;

    OSBootInfo* info = (OSBootInfo*) mem1_start;
    info->memorySize = MEM1_SIZE;
    __OSBusClock = OS_TIMER_CLOCK * OS_TIMER_CLOCK_DIVIDER;
    __OSCoreClock = OS_CORE_CLOCK;

    arena_lo = mem1_start + ARENA_START_OFFSET;
    arena_hi = mem1_end;
}

u32 OSGetPhysicalMemSize(void)
{
    if (mem1_start == NULL) {
        return MEM1_SIZE;
    }
    return ((const OSBootInfo*) mem1_start)->memorySize;
}

void* OSPhysicalToCached(u32 paddr)
{
    assert(mem1_start != NULL && paddr <= MEM1_SIZE);
    return mem1_start + paddr;
}

void* OSPhysicalToUncached(u32 paddr)
{
    return OSPhysicalToCached(paddr);
}

u32 OSCachedToPhysical(void* caddr)
{
    assert(mem1_start != NULL && (u8*) caddr >= mem1_start && (u8*) caddr <= mem1_end);
    return (u32) ((uintptr_t) caddr - (uintptr_t) mem1_start);
}

u32 OSUncachedToPhysical(void* ucaddr)
{
    return OSCachedToPhysical(ucaddr);
}

void* OSCachedToUncached(void* caddr)
{
    return caddr;
}

void* OSUncachedToCached(void* ucaddr)
{
    return ucaddr;
}

/* ---- Arena --------------------------------------------------------------- */

static uintptr_t round_up(uintptr_t v, uintptr_t align)
{
    return (v + (align - 1u)) & ~(align - 1u);
}

static uintptr_t round_down(uintptr_t v, uintptr_t align)
{
    return v & ~(align - 1u);
}

void* OSGetArenaHi(void)
{
    return arena_hi;
}

void* OSGetArenaLo(void)
{
    return arena_lo;
}

void OSSetArenaHi(void* new_hi)
{
    assert((u8*) new_hi <= mem1_end && (u8*) new_hi >= mem1_start);
    arena_hi = new_hi;
}

void OSSetArenaLo(void* new_lo)
{
    assert((u8*) new_lo <= mem1_end && (u8*) new_lo >= mem1_start);
    arena_lo = new_lo;
}

void* OSAllocFromArenaLo(u32 size, u32 align)
{
    uintptr_t p = round_up((uintptr_t) arena_lo, align);
    void* out = (void*) p;
    arena_lo = (void*) round_up(p + size, align);
    assert((u8*) arena_lo <= mem1_end);
    return out;
}

void* OSAllocFromArenaHi(u32 size, u32 align)
{
    uintptr_t p = round_down((uintptr_t) arena_hi, align);
    p = round_down(p - size, align);
    arena_hi = (void*) p;
    assert((u8*) arena_hi >= mem1_start);
    return (void*) p;
}

/* ---- Heap allocator (OSAlloc) -------------------------------------------- */

typedef struct HeapDesc HeapDesc;

typedef struct Cell {
    struct Cell* prev;
    struct Cell* next;
    s32 size;
    HeapDesc* owner;
} Cell;

_Static_assert(sizeof(Cell) == HEAP_HEADER_SIZE, "Cell header must stay 32 bytes");

struct HeapDesc {
    s32 size;
    Cell* free_list;
    Cell* allocated;
};

static HeapDesc* heap_array;
static int num_heaps;
static u8* alloc_start;
static u8* alloc_end;

static bool in_arena(const void* ptr)
{
    if (alloc_start == NULL || alloc_end == NULL) {
        return false;
    }
    const uintptr_t p = (uintptr_t) ptr;
    return p >= (uintptr_t) alloc_start && p < (uintptr_t) alloc_end;
}

static bool valid_heap(OSHeapHandle heap)
{
    return heap_array != NULL && heap >= 0 && heap < num_heaps && heap_array[heap].size >= 0;
}

static Cell* add_front(Cell* list, Cell* cell)
{
    cell->prev = NULL;
    cell->next = list;
    if (list != NULL) {
        list->prev = cell;
    }
    return cell;
}

static Cell* extract_cell(Cell* list, Cell* cell)
{
    if (cell->next != NULL) {
        cell->next->prev = cell->prev;
    }
    if (cell->prev != NULL) {
        cell->prev->next = cell->next;
        return list;
    }
    return cell->next;
}

static bool contains_cell(Cell* list, const Cell* target)
{
    for (Cell* it = list; it != NULL; it = it->next) {
        if (it == target) {
            return true;
        }
    }
    return false;
}

static Cell* insert_and_coalesce(Cell* list, Cell* cell)
{
    Cell* prev = NULL;
    Cell* next = list;
    while (next != NULL && next < cell) {
        prev = next;
        next = next->next;
    }

    cell->prev = prev;
    cell->next = next;
    if (prev != NULL) {
        prev->next = cell;
    } else {
        list = cell;
    }
    if (next != NULL) {
        next->prev = cell;
    }

    if (cell->next != NULL && (u8*) cell + cell->size == (u8*) cell->next) {
        Cell* right = cell->next;
        cell->size += right->size;
        cell->next = right->next;
        if (right->next != NULL) {
            right->next->prev = cell;
        }
    }

    if (cell->prev != NULL && (u8*) cell->prev + cell->prev->size == (u8*) cell) {
        Cell* left = cell->prev;
        left->size += cell->size;
        left->next = cell->next;
        if (cell->next != NULL) {
            cell->next->prev = left;
        }
    }

    return list;
}

static bool valid_block_range(uintptr_t start, uintptr_t end)
{
    if (start >= end || alloc_start == NULL || alloc_end == NULL) {
        return false;
    }
    return start >= (uintptr_t) alloc_start && end <= (uintptr_t) alloc_end &&
           (end - start) >= HEAP_MIN_OBJECT_SIZE;
}

static void drop_tiny_cell(HeapDesc* hd, Cell* cell)
{
    hd->free_list = extract_cell(hd->free_list, cell);
    hd->size -= cell->size;
}

static void carve_range(HeapDesc* hd, uintptr_t carve_start, uintptr_t carve_end)
{
    Cell* cell = hd->free_list;
    while (cell != NULL) {
        Cell* next = cell->next;
        const uintptr_t cell_start = (uintptr_t) cell;
        const uintptr_t cell_end = cell_start + (uintptr_t) cell->size;
        const uintptr_t ov_start = carve_start > cell_start ? carve_start : cell_start;
        const uintptr_t ov_end = carve_end < cell_end ? carve_end : cell_end;
        if (ov_start >= ov_end) {
            cell = next;
            continue;
        }

        hd->size -= (s32) (ov_end - ov_start);
        const bool cut_head = ov_start == cell_start;
        const bool cut_tail = ov_end == cell_end;

        if (cut_head && cut_tail) {
            hd->free_list = extract_cell(hd->free_list, cell);
        } else if (cut_head) {
            Cell* nc = (Cell*) ov_end;
            nc->size = (s32) (cell_end - ov_end);
            nc->owner = NULL;
            nc->prev = cell->prev;
            nc->next = cell->next;
            if (nc->prev != NULL) {
                nc->prev->next = nc;
            } else {
                hd->free_list = nc;
            }
            if (nc->next != NULL) {
                nc->next->prev = nc;
            }
            if (nc->size < (s32) HEAP_MIN_OBJECT_SIZE) {
                drop_tiny_cell(hd, nc);
            }
        } else if (cut_tail) {
            cell->size = (s32) (ov_start - cell_start);
            if (cell->size < (s32) HEAP_MIN_OBJECT_SIZE) {
                drop_tiny_cell(hd, cell);
            }
        } else {
            const s32 left_sz = (s32) (ov_start - cell_start);
            const s32 right_sz = (s32) (cell_end - ov_end);
            if (left_sz >= (s32) HEAP_MIN_OBJECT_SIZE && right_sz >= (s32) HEAP_MIN_OBJECT_SIZE) {
                Cell* right = (Cell*) ov_end;
                right->size = right_sz;
                right->owner = NULL;
                right->prev = cell;
                right->next = cell->next;
                if (right->next != NULL) {
                    right->next->prev = right;
                }
                cell->next = right;
                cell->size = left_sz;
            } else if (left_sz >= (s32) HEAP_MIN_OBJECT_SIZE) {
                cell->size = left_sz;
                hd->size -= right_sz;
            } else if (right_sz >= (s32) HEAP_MIN_OBJECT_SIZE) {
                Cell* right = (Cell*) ov_end;
                right->size = right_sz;
                right->owner = NULL;
                right->prev = cell->prev;
                right->next = cell->next;
                if (right->prev != NULL) {
                    right->prev->next = right;
                } else {
                    hd->free_list = right;
                }
                if (right->next != NULL) {
                    right->next->prev = right;
                }
                hd->size -= left_sz;
            } else {
                hd->free_list = extract_cell(hd->free_list, cell);
                hd->size -= left_sz + right_sz;
            }
        }

        cell = next;
    }
}

void* OSInitAlloc(void* arenaStart, void* arenaEnd, int maxHeaps)
{
    if (arenaStart == NULL || arenaEnd == NULL || maxHeaps <= 0) {
        return NULL;
    }
    const uintptr_t start = (uintptr_t) arenaStart;
    const uintptr_t end = (uintptr_t) arenaEnd;
    if (start >= end) {
        return NULL;
    }
    const uintptr_t array_bytes = (uintptr_t) maxHeaps * sizeof(HeapDesc);
    if ((end - start) < array_bytes + HEAP_MIN_OBJECT_SIZE) {
        return NULL;
    }

    heap_array = (HeapDesc*) arenaStart;
    num_heaps = maxHeaps;
    for (int i = 0; i < num_heaps; i++) {
        heap_array[i].size = -1;
        heap_array[i].free_list = NULL;
        heap_array[i].allocated = NULL;
    }

    __OSCurrHeap = -1;
    alloc_start = (u8*) round_up(start + array_bytes, HEAP_ALIGN);
    alloc_end = (u8*) round_down(end, HEAP_ALIGN);
    if (alloc_end <= alloc_start || (uintptr_t) (alloc_end - alloc_start) < HEAP_MIN_OBJECT_SIZE) {
        heap_array = NULL;
        num_heaps = 0;
        alloc_start = NULL;
        alloc_end = NULL;
        return NULL;
    }
    return alloc_start;
}

OSHeapHandle OSCreateHeap(void* start, void* end)
{
    if (heap_array == NULL) {
        return -1;
    }
    const uintptr_t bstart = round_up((uintptr_t) start, HEAP_ALIGN);
    const uintptr_t bend = round_down((uintptr_t) end, HEAP_ALIGN);
    if (!valid_block_range(bstart, bend)) {
        return -1;
    }
    for (OSHeapHandle h = 0; h < num_heaps; h++) {
        HeapDesc* hd = &heap_array[h];
        if (hd->size >= 0) {
            continue;
        }
        hd->size = (s32) (bend - bstart);
        hd->allocated = NULL;
        hd->free_list = (Cell*) bstart;
        hd->free_list->prev = NULL;
        hd->free_list->next = NULL;
        hd->free_list->size = hd->size;
        hd->free_list->owner = NULL;
        return h;
    }
    return -1;
}

void OSDestroyHeap(OSHeapHandle heap)
{
    if (!valid_heap(heap)) {
        return;
    }
    HeapDesc* hd = &heap_array[heap];
    hd->size = -1;
    hd->free_list = NULL;
    hd->allocated = NULL;
    if (__OSCurrHeap == heap) {
        __OSCurrHeap = -1;
    }
}

void OSAddToHeap(OSHeapHandle heap, void* start, void* end)
{
    if (!valid_heap(heap)) {
        return;
    }
    const uintptr_t bstart = round_up((uintptr_t) start, HEAP_ALIGN);
    const uintptr_t bend = round_down((uintptr_t) end, HEAP_ALIGN);
    if (!valid_block_range(bstart, bend)) {
        return;
    }
    HeapDesc* hd = &heap_array[heap];
    Cell* cell = (Cell*) bstart;
    cell->prev = NULL;
    cell->next = NULL;
    cell->size = (s32) (bend - bstart);
    cell->owner = NULL;
    hd->free_list = insert_and_coalesce(hd->free_list, cell);
    hd->size += cell->size;
}

void* OSAllocFromHeap(OSHeapHandle heap, u32 size)
{
    if (!valid_heap(heap) || size == 0) {
        return NULL;
    }
    HeapDesc* hd = &heap_array[heap];
    const uint64_t raw_req = (uint64_t) size + HEAP_HEADER_SIZE;
    const uint64_t aligned_req =
        (raw_req + (HEAP_ALIGN - 1u)) & ~(uint64_t) (HEAP_ALIGN - 1u);
    if (aligned_req > (uint64_t) hd->size || aligned_req > (uint64_t) INT32_MAX) {
        return NULL;
    }
    const s32 req = (s32) aligned_req;

    Cell* cell = hd->free_list;
    while (cell != NULL && cell->size < req) {
        cell = cell->next;
    }
    if (cell == NULL) {
        return NULL;
    }

    const s32 leftover = cell->size - req;
    if (leftover < (s32) HEAP_MIN_OBJECT_SIZE) {
        hd->free_list = extract_cell(hd->free_list, cell);
    } else {
        Cell* split = (Cell*) ((u8*) cell + req);
        split->size = leftover;
        split->owner = NULL;
        split->prev = cell->prev;
        split->next = cell->next;
        if (split->prev != NULL) {
            split->prev->next = split;
        } else {
            hd->free_list = split;
        }
        if (split->next != NULL) {
            split->next->prev = split;
        }
        cell->size = req;
    }

    cell->owner = hd;
    hd->allocated = add_front(hd->allocated, cell);
    return (u8*) cell + HEAP_HEADER_SIZE;
}

void OSFreeToHeap(OSHeapHandle heap, void* ptr)
{
    if (!valid_heap(heap) || ptr == NULL) {
        return;
    }
    if (!in_arena(ptr) || ((uintptr_t) ptr & (HEAP_ALIGN - 1u)) != 0) {
        return;
    }
    HeapDesc* hd = &heap_array[heap];
    Cell* cell = (Cell*) ((u8*) ptr - HEAP_HEADER_SIZE);
    if (cell->owner != hd || !contains_cell(hd->allocated, cell)) {
        return;
    }
    hd->allocated = extract_cell(hd->allocated, cell);
    cell->owner = NULL;
    hd->free_list = insert_and_coalesce(hd->free_list, cell);
}

OSHeapHandle OSSetCurrentHeap(OSHeapHandle heap)
{
    const OSHeapHandle prev = __OSCurrHeap;
    if (heap == -1 || valid_heap(heap)) {
        __OSCurrHeap = heap;
    }
    return prev;
}

void* OSAllocFixed(void* rstart, void* rend)
{
    if (heap_array == NULL || rstart == NULL || rend == NULL) {
        return NULL;
    }
    for (int i = 0; i < num_heaps; i++) {
        if (heap_array[i].size >= 0 && heap_array[i].allocated != NULL) {
            return NULL;
        }
    }
    const uintptr_t fstart = round_down((uintptr_t) rstart, HEAP_ALIGN);
    const uintptr_t fend = round_up((uintptr_t) rend, HEAP_ALIGN);
    if (fstart >= fend || fstart < (uintptr_t) alloc_start || fend > (uintptr_t) alloc_end) {
        return NULL;
    }
    for (int i = 0; i < num_heaps; i++) {
        if (heap_array[i].size >= 0) {
            carve_range(&heap_array[i], fstart, fend);
        }
    }
    return (void*) fstart;
}

s32 OSCheckHeap(OSHeapHandle heap)
{
    if (!valid_heap(heap)) {
        return -1;
    }
    HeapDesc* hd = &heap_array[heap];
    s32 total = 0;
    s32 free_bytes = 0;

    if (hd->allocated != NULL && hd->allocated->prev != NULL) {
        return -1;
    }
    for (Cell* c = hd->allocated; c != NULL; c = c->next) {
        if (!in_arena(c) || ((uintptr_t) c & (HEAP_ALIGN - 1u)) != 0 ||
            c->size < (s32) HEAP_MIN_OBJECT_SIZE || (c->size & (HEAP_ALIGN - 1u)) != 0 ||
            c->owner != hd || (c->next != NULL && c->next->prev != c))
        {
            return -1;
        }
        total += c->size;
        if (total <= 0 || total > hd->size) {
            return -1;
        }
    }

    if (hd->free_list != NULL && hd->free_list->prev != NULL) {
        return -1;
    }
    for (Cell* c = hd->free_list; c != NULL; c = c->next) {
        if (!in_arena(c) || ((uintptr_t) c & (HEAP_ALIGN - 1u)) != 0 ||
            c->size < (s32) HEAP_MIN_OBJECT_SIZE || (c->size & (HEAP_ALIGN - 1u)) != 0 ||
            c->owner != NULL || (c->next != NULL && c->next->prev != c))
        {
            return -1;
        }
        if (c->next != NULL && (uintptr_t) c + (uintptr_t) c->size > (uintptr_t) c->next) {
            return -1;
        }
        total += c->size;
        free_bytes += c->size - (s32) HEAP_HEADER_SIZE;
        if (total <= 0 || total > hd->size) {
            return -1;
        }
    }

    return total == hd->size ? free_bytes : -1;
}

u32 OSReferentSize(void* ptr)
{
    if (ptr == NULL || !in_arena(ptr) || ((uintptr_t) ptr & (HEAP_ALIGN - 1u)) != 0) {
        return 0;
    }
    const Cell* cell = (const Cell*) ((const u8*) ptr - HEAP_HEADER_SIZE);
    return cell->owner != NULL ? (u32) (cell->size - (s32) HEAP_HEADER_SIZE) : 0;
}

void OSDumpHeap(OSHeapHandle heap)
{
    if (!valid_heap(heap) || OSCheckHeap(heap) < 0) {
        fprintf(stderr, "OSDumpHeap(%d): invalid/broken\n", heap);
        return;
    }
    HeapDesc* hd = &heap_array[heap];
    fprintf(stderr, "OSDumpHeap(%d): size=%d\n", heap, hd->size);
}

void OSVisitAllocated(void (*visitor)(void*, u32))
{
    if (visitor == NULL || heap_array == NULL) {
        return;
    }
    for (int h = 0; h < num_heaps; h++) {
        if (heap_array[h].size < 0) {
            continue;
        }
        for (Cell* c = heap_array[h].allocated; c != NULL; c = c->next) {
            visitor((u8*) c + HEAP_HEADER_SIZE, (u32) (c->size - (s32) HEAP_HEADER_SIZE));
        }
    }
}
