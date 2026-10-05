/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The hook table, entry patching and dispatch.
 *
 * The game is compiled with -fpatchable-function-entry=5,0, so every game
 * function starts with five one-byte NOPs. Hooking a function writes a
 * rel32 jump into that pad, to a stub allocated within jump range of the
 * game. The stub jumps straight to a lone replacement, or into the
 * dispatcher, which runs the before hooks, the function (or its
 * replacement) and the after hooks. Every call reaches the hook, direct or
 * through a function pointer, and the function's body after the pad is
 * never touched, so it stays callable as the original.
 */
#define _GNU_SOURCE
#include "internal.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define TGG_PAD_SIZE 5
#define TGG_STUB_SIZE 32

static tgg_hook* g_hooks;
static int g_n_hooks;

/* The game is the executable the runtime is linked into. */
const void* tgg_game_base(void)
{
    static const void* base;
    if (base == NULL) {
        Dl_info info;
        if (dladdr((const void*) &tgg_hooks_apply, &info) != 0) {
            base = info.dli_fbase;
        }
    }
    return base;
}

static tgg_hook* hook_for_pad(const uint8_t* pad)
{
    for (int i = 0; i < g_n_hooks; i++) {
        if (g_hooks[i].pad == pad) {
            return &g_hooks[i];
        }
    }
    return NULL;
}

/* The entry pad of a game function, after an optional endbr64: five
 * one-byte NOPs, one five-byte NOP, or a pad already hooked. */
static uint8_t* find_pad(uint8_t* fn)
{
    static const uint8_t endbr64[4] = {0xf3, 0x0f, 0x1e, 0xfa};
    static const uint8_t nops[2][TGG_PAD_SIZE] = {
        {0x90, 0x90, 0x90, 0x90, 0x90},
        {0x0f, 0x1f, 0x44, 0x00, 0x00},
    };
    uint8_t* p = fn;
    if (memcmp(p, endbr64, sizeof endbr64) == 0) {
        p += sizeof endbr64;
    }
    if (memcmp(p, nops[0], TGG_PAD_SIZE) == 0 || memcmp(p, nops[1], TGG_PAD_SIZE) == 0 ||
        hook_for_pad(p) != NULL) {
        return p;
    }
    return NULL;
}

uint8_t* tgg_hook_pad(const char* symbol, const char** why)
{
    for (int i = 0; i < g_n_hooks; i++) {
        if (strcmp(g_hooks[i].symbol, symbol) == 0) {
            return g_hooks[i].pad;
        }
    }
    uint8_t* fn = (uint8_t*) tgg_game_symbol(symbol, why);
    if (fn == NULL) {
        return NULL;
    }
    uint8_t* pad = find_pad(fn);
    if (pad == NULL) {
        *why = "has no entry pad (it isn't game code, or isn't a function)";
        return NULL;
    }
    const char* clone = tgg_game_symbol_clone(symbol);
    if (clone != NULL) {
        static char msg[256];
        snprintf(msg, sizeof msg,
            "has a copy the compiler made (%s) that some callers use instead", clone);
        *why = msg;
        return NULL;
    }
    return pad;
}

const void* tgg_original_(const char* symbol)
{
    const char* why;
    uint8_t* pad = tgg_hook_pad(symbol, &why);
    return pad != NULL ? pad + TGG_PAD_SIZE : NULL;
}

static void append(const void*** list, int** mods, int* n, const void* fn, int mod)
{
    const void** grown = realloc(*list, (size_t) (*n + 1) * sizeof **list);
    int* grown_mods = realloc(*mods, (size_t) (*n + 1) * sizeof **mods);
    if (grown == NULL || grown_mods == NULL) {
        abort();
    }
    grown[*n] = fn;
    grown_mods[*n] = mod;
    (*n)++;
    *list = grown;
    *mods = grown_mods;
}

void tgg_hook_add(int kind, uint8_t* pad, const char* symbol, const void* fn, int mod,
    const char* mod_id)
{
    tgg_hook* h = hook_for_pad(pad);
    if (h == NULL) {
        tgg_hook* grown = realloc(g_hooks, (size_t) (g_n_hooks + 1) * sizeof *g_hooks);
        if (grown == NULL) {
            abort();
        }
        g_hooks = grown;
        h = &g_hooks[g_n_hooks++];
        memset(h, 0, sizeof *h);
        h->symbol = symbol;
        h->pad = pad;
        h->body = pad + TGG_PAD_SIZE;
    }
    if (kind == TGG_KIND_BEFORE) {
        append(&h->before, &h->before_mod, &h->n_before, fn, mod);
    } else if (kind == TGG_KIND_AFTER) {
        append(&h->after, &h->after_mod, &h->n_after, fn, mod);
    } else {
        h->replace = fn;
        h->replace_mod = mod;
        h->replaced_by = mod_id;
    }
}

void tgg_dispatch_c(tgg_hook* h, tgg_regs* r)
{
    for (int i = 0; i < h->n_before; i++) {
        if (h->before_mod[i] != tgg_skipped_mod) {
            tgg_call(h->before[i], r);
        }
    }
    const bool replaced = h->replace != NULL && h->replace_mod != tgg_skipped_mod;
    tgg_call(replaced ? h->replace : h->body, r);
    uint8_t ret[48]; /* ret_rax through ret_xmm1 */
    memcpy(ret, &r->ret_rax, sizeof ret);
    for (int i = 0; i < h->n_after; i++) {
        if (h->after_mod[i] != tgg_skipped_mod) {
            tgg_call(h->after[i], r);
        }
    }
    memcpy(&r->ret_rax, ret, sizeof ret);
}

static int in_rel32(const uint8_t* from_next, const uint8_t* to)
{
    const intptr_t delta = (intptr_t) to - (intptr_t) from_next;
    return delta >= INT32_MIN && delta <= INT32_MAX;
}

/* Stubs must sit within rel32 range of the game's code. */
static uint8_t* alloc_near(const uint8_t* near, size_t size)
{
    const uintptr_t step = (uintptr_t) 16 << 20;
    const uintptr_t page = (uintptr_t) sysconf(_SC_PAGESIZE);
    for (uintptr_t i = 1; i <= 120; i++) {
        for (int sign = -1; sign <= 1; sign += 2) {
            uintptr_t hint = (uintptr_t) near + (uintptr_t) sign * i * step;
            hint &= ~(page - 1);
            void* p = mmap((void*) hint, size, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (p == MAP_FAILED) {
                continue;
            }
            if (in_rel32(near, p) && in_rel32(near, (uint8_t*) p + size)) {
                return p;
            }
            munmap(p, size);
        }
    }
    return NULL;
}

static void put_abs_jump(uint8_t* at, const void* target)
{
    /* jmp *0(%rip); .quad target */
    static const uint8_t jmp[6] = {0xff, 0x25, 0, 0, 0, 0};
    memcpy(at, jmp, sizeof jmp);
    memcpy(at + sizeof jmp, &target, sizeof target);
}

static int patch_pad(uint8_t* pad, const uint8_t* stub)
{
    const uintptr_t page = (uintptr_t) sysconf(_SC_PAGESIZE);
    uint8_t* first = (uint8_t*) ((uintptr_t) pad & ~(page - 1));
    const size_t span = (size_t) (pad + TGG_PAD_SIZE - first);
    /* RWX, not RW: the runtime's own code may share the page. */
    if (mprotect(first, span, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        return -1;
    }
    const int32_t rel = (int32_t) ((intptr_t) stub - (intptr_t) (pad + TGG_PAD_SIZE));
    pad[0] = 0xe9;
    memcpy(pad + 1, &rel, sizeof rel);
    if (mprotect(first, span, PROT_READ | PROT_EXEC) != 0) {
        tgg_mods_log("could not make %p read-only again", (void*) first);
    }
    return 0;
}

void tgg_hooks_apply(bool skippable)
{
    static int applied;
    if (applied || g_n_hooks == 0) {
        return;
    }
    applied = 1;
    const size_t page = (size_t) sysconf(_SC_PAGESIZE);
    const size_t size = ((size_t) g_n_hooks * TGG_STUB_SIZE + page - 1) / page * page;
    uint8_t* stubs = alloc_near(tgg_game_base(), size);
    if (stubs == NULL) {
        tgg_mods_log("no memory within jump range of the game; no hooks applied");
        return;
    }
    for (int i = 0; i < g_n_hooks; i++) {
        tgg_hook* h = &g_hooks[i];
        uint8_t* stub = stubs + (size_t) i * TGG_STUB_SIZE;
        if (h->n_before == 0 && h->n_after == 0 && !skippable) {
            put_abs_jump(stub, h->replace);
        } else {
            /* movabs $hook, %r11; then into the dispatcher */
            stub[0] = 0x49;
            stub[1] = 0xbb;
            memcpy(stub + 2, &h, sizeof h);
            put_abs_jump(stub + 10, (const void*) &tgg_dispatch);
        }
    }
    if (mprotect(stubs, size, PROT_READ | PROT_EXEC) != 0) {
        tgg_mods_log("could not make the hook stubs executable; no hooks applied");
        return;
    }

    for (int i = 0; i < g_n_hooks; i++) {
        tgg_hook* h = &g_hooks[i];
        const uint8_t* stub = stubs + (size_t) i * TGG_STUB_SIZE;
        if (!in_rel32(h->pad + TGG_PAD_SIZE, stub) || patch_pad(h->pad, stub) != 0) {
            tgg_mods_log("%s: could not patch its entry; not hooked", h->symbol);
            continue;
        }
        if (h->replace != NULL) {
            tgg_mods_log("%s: %d before, %d after, replaced by %s",
                h->symbol, h->n_before, h->n_after, h->replaced_by);
        } else {
            tgg_mods_log("%s: %d before, %d after", h->symbol, h->n_before, h->n_after);
        }
    }
}
