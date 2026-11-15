/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The hook table and dispatch.
 *
 * Hooking a function turns the entry pad the game is compiled with into a jump
 * to a stub (arch/). The stub jumps straight to a lone replacement, or into the
 * dispatcher (the backend's assembly), which runs the before hooks, the
 * function (or its replacement) and the after hooks. Every call reaches the
 * hook, direct or through a function pointer, and the function's body after
 * the pad is never touched, so it stays callable as the original.
 */
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static tgg_hook* g_hooks;
static int g_n_hooks;

static tgg_hook* hook_for_pad(const uint8_t* pad)
{
    for (int i = 0; i < g_n_hooks; i++) {
        if (g_hooks[i].pad == pad) {
            return &g_hooks[i];
        }
    }
    return NULL;
}

/* The entry pad of a game function: one that still has its no-ops, or one a
 * hook already took. */
static uint8_t* find_pad(uint8_t* fn)
{
    uint8_t* p = tgg_arch_entry(fn);
    return tgg_arch_has_pad(p) || hook_for_pad(p) != NULL ? p : NULL;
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
        if (!tgg_mod_skipped(h->before_mod[i])) {
            tgg_call(h->before[i], r);
        }
    }
    const bool replaced = h->replace != NULL && !tgg_mod_skipped(h->replace_mod);
    tgg_call(replaced ? h->replace : h->body, r);
    uint8_t ret[TGG_REGS_RET_SIZE];
    memcpy(ret, TGG_REGS_RET(r), sizeof ret);
    for (int i = 0; i < h->n_after; i++) {
        if (!tgg_mod_skipped(h->after_mod[i])) {
            tgg_call(h->after[i], r);
        }
    }
    memcpy(TGG_REGS_RET(r), ret, sizeof ret);
}

void tgg_hooks_apply(bool skippable)
{
    static int applied;
    if (applied || g_n_hooks == 0) {
        return;
    }
    applied = 1;
    const size_t page = tgg_plat_page_size();
    const size_t size = ((size_t) g_n_hooks * TGG_STUB_SIZE + page - 1) / page * page;
    uint8_t* stubs = tgg_plat_alloc_near(tgg_plat_exe_base(), size);
    if (stubs == NULL) {
        tgg_mods_log("no memory within jump range of the game, so no hooks were applied");
        return;
    }
    for (int i = 0; i < g_n_hooks; i++) {
        tgg_hook* h = &g_hooks[i];
        uint8_t* stub = stubs + (size_t) i * TGG_STUB_SIZE;
        /* An offline mod's replacement goes through the dispatcher too, so it
         * can fall back to the original during a netplay session */
        if (h->n_before == 0 && h->n_after == 0 && !skippable &&
            !(h->replace != NULL && tgg_mod_offline(h->replace_mod))) {
            tgg_arch_write_stub(stub, NULL, h->replace);
        } else {
            tgg_arch_write_stub(stub, h, (const void*) &tgg_dispatch);
        }
    }
    if (!tgg_plat_protect(stubs, size, TGG_PROT_RX)) {
        tgg_mods_log("couldn't make the hook stubs executable, so no hooks were applied");
        return;
    }

    for (int i = 0; i < g_n_hooks; i++) {
        tgg_hook* h = &g_hooks[i];
        const uint8_t* stub = stubs + (size_t) i * TGG_STUB_SIZE;
        if (!tgg_arch_in_reach(h->pad, stub) || !tgg_arch_patch_pad(h->pad, stub)) {
            tgg_mods_log("%s: couldn't patch its entry, so it isn't hooked", h->symbol);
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
