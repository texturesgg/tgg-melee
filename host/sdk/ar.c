/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Dolphin AR / ARQ: 16 MB Auxiliary RAM buffer, bump-stack allocator, and
 * deferred DMA transfer queue delivered on the game thread at interrupt points.
 */
#include <assert.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dolphin/ar.h>
#include <dolphin/arq.h>

#include "host.h"
#include "sdk/sdk.h"

#define ARAM_SIZE (16u * 1024u * 1024u)
#define ARAM_STACK_START 0x4000u

static u8* aram_buf;
static u32 ar_stack_ptr;
static u32* ar_block_base;
static u32* ar_block_len;
static u32 ar_free_blocks;
static BOOL ar_initialized;

static u8* aram_ptr(u32 offset)
{
    if (aram_buf == NULL || offset >= ARAM_SIZE) {
        return NULL;
    }
    return aram_buf + offset;
}

u32 ARInit(u32* stack_index_addr, u32 num_entries)
{
    if (ar_initialized) {
        return ARAM_STACK_START;
    }
    aram_buf = (u8*) calloc(1, ARAM_SIZE);
    if (aram_buf == NULL) {
        fprintf(stderr, "tgg-sdk: failed to allocate %u bytes for ARAM\n", ARAM_SIZE);
        abort();
    }
    ar_stack_ptr = ARAM_STACK_START;
    ar_free_blocks = num_entries;
    ar_block_base = stack_index_addr;
    ar_block_len = stack_index_addr;
    ar_initialized = TRUE;
    return ARAM_STACK_START;
}

BOOL ARCheckInit(void)
{
    return ar_initialized;
}

u32 ARAlloc(u32 length)
{
    assert(ar_initialized && ar_block_len != NULL);
    assert((length & 0x1Fu) == 0);
    assert(length <= ARAM_SIZE - ar_stack_ptr);
    assert(ar_free_blocks > 0);
    if (!ar_initialized || ar_block_len == NULL || ar_free_blocks == 0 ||
        length > ARAM_SIZE - ar_stack_ptr)
    {
        return 0;
    }

    const u32 tmp = ar_stack_ptr;
    ar_stack_ptr += length;
    *ar_block_len = length;
    ar_block_len += 1;
    ar_free_blocks -= 1;
    return tmp;
}

u32 ARFree(u32* length)
{
    assert(ar_initialized && ar_block_len != NULL && ar_block_len > ar_block_base);
    if (!ar_initialized || ar_block_len == NULL || ar_block_len <= ar_block_base) {
        if (length != NULL) {
            *length = 0;
        }
        return ar_stack_ptr;
    }
    ar_block_len -= 1;
    const u32 block_len = *ar_block_len;
    if (length != NULL) {
        *length = block_len;
    }
    assert(block_len <= ar_stack_ptr - ARAM_STACK_START);
    if (block_len <= ar_stack_ptr - ARAM_STACK_START) {
        ar_stack_ptr -= block_len;
    } else {
        ar_stack_ptr = ARAM_STACK_START;
    }
    ar_free_blocks += 1;
    return ar_stack_ptr;
}

u32 ARGetSize(void)
{
    return ARAM_SIZE;
}

void* ARGetStorageAddress(void)
{
    return aram_buf;
}

/* ---- ARQ deferred DMA queue ---------------------------------------------- */

typedef struct ArqJob {
    ARQRequest* request;
    u32 type;
    uintptr_t source;
    uintptr_t dest;
    u32 length;
    ARQCallback callback;
} ArqJob;

static pthread_mutex_t arq_mutex = PTHREAD_MUTEX_INITIALIZER;
static ArqJob* arq_ring;
static size_t arq_head;
static size_t arq_count;
static size_t arq_cap;

void ARQInit(void) {}

static void arq_push(ArqJob job)
{
    pthread_mutex_lock(&arq_mutex);
    if (arq_count == arq_cap) {
        const size_t new_cap = arq_cap != 0 ? arq_cap * 2 : 64;
        ArqJob* next = (ArqJob*) malloc(new_cap * sizeof(*next));
        if (next == NULL) {
            abort();
        }
        for (size_t i = 0; i < arq_count; i++) {
            next[i] = arq_ring[(arq_head + i) % arq_cap];
        }
        free(arq_ring);
        arq_ring = next;
        arq_head = 0;
        arq_cap = new_cap;
    }
    arq_ring[(arq_head + arq_count) % arq_cap] = job;
    arq_count++;
    pthread_mutex_unlock(&arq_mutex);
}

static bool arq_pop(ArqJob* out)
{
    pthread_mutex_lock(&arq_mutex);
    if (arq_count == 0) {
        pthread_mutex_unlock(&arq_mutex);
        return false;
    }
    *out = arq_ring[arq_head];
    arq_head = (arq_head + 1) % arq_cap;
    arq_count--;
    pthread_mutex_unlock(&arq_mutex);
    return true;
}

void ARQPostRequest(ARQRequest* request, u32 owner, u32 type, u32 priority,
                    uintptr_t source, uintptr_t dest, u32 length,
                    ARQCallback callback)
{
    request->next = NULL;
    request->owner = owner;
    request->type = type;
    request->priority = priority;
    request->source = (u32) source;
    request->dest = (u32) dest;
    request->length = length;
    request->callback = callback;

    const ArqJob job = {
        .request = request,
        .type = type,
        .source = source,
        .dest = dest,
        .length = length,
        .callback = callback,
    };
    arq_push(job);
    host_async_post();
}

int tgg_arq_deliver(void)
{
    int delivered = 0;
    ArqJob job;
    while (arq_pop(&job)) {
        if (job.type == ARAM_DIR_MRAM_TO_ARAM) {
            const u32 dest = (u32) job.dest;
            u8* dst = aram_ptr(dest);
            const u8* src = (const u8*) job.source;
            if (dst != NULL && src != NULL && job.length <= ARAM_SIZE - dest) {
                host_aram_record_write(dest, job.length);
                memcpy(dst, src, job.length);
            }
        } else {
            const u32 source = (u32) job.source;
            const u8* src = aram_ptr(source);
            u8* dst = (u8*) job.dest;
            if (src != NULL && dst != NULL && job.length <= ARAM_SIZE - source) {
                memcpy(dst, src, job.length);
            }
        }
        delivered++;
        if (job.callback != NULL) {
            job.callback((uintptr_t) job.request);
        }
    }
    return delivered;
}
