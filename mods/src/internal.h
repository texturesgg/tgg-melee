/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The mod runtime's internals, shared by the loader, the hook table and the
 * x86-64 dispatcher. */
#ifndef TGG_INTERNAL_H
#define TGG_INTERNAL_H

#define TGG_RUNTIME 1
#include "tgg/mod.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TGG_HIDDEN __attribute__((visibility("hidden")))

/* The game's identity, written by the build (game_info.c). */
extern const char tgg_game_abi[];
extern const char tgg_game_target[];

/* Argument and return registers of one hooked call (x86-64 System V). The
 * offsets are fixed: x86_64.S addresses every field by number. */
typedef struct tgg_regs {
    uint64_t gpr[6];        /*   0: rdi rsi rdx rcx r8 r9 */
    uint64_t rax;           /*  48: vector-register count for variadics */
    uint64_t pad0;          /*  56 */
    uint8_t xmm[8][16];     /*  64: xmm0-xmm7 */
    uint64_t ret_rax;       /* 192 */
    uint64_t ret_rdx;       /* 200 */
    uint8_t ret_xmm0[16];   /* 208 */
    uint8_t ret_xmm1[16];   /* 224 */
    const uint8_t* stack;   /* 240: the caller's stack arguments */
    uint64_t pad1;          /* 248 */
} __attribute__((aligned(16))) tgg_regs;

_Static_assert(sizeof(tgg_regs) == 256, "tgg_regs layout is fixed by the dispatcher");
_Static_assert(offsetof(tgg_regs, ret_rax) == 192, "tgg_regs layout");
_Static_assert(offsetof(tgg_regs, stack) == 240, "tgg_regs layout");

/* A hooked function. */
typedef struct tgg_hook {
    const char* symbol;
    uint8_t* pad;          /* the patchable NOP pad at its entry */
    const void* body;      /* first instruction after the pad */
    const void* replace;   /* a mod's replacement, or NULL */
    const char* replaced_by;
    int replace_mod;       /* the loader's index of the replacing mod */
    const void** before;
    int* before_mod;       /* per entry: the loader's index of its mod */
    int n_before;
    const void** after;
    int* after_mod;
    int n_after;
} tgg_hook;

/* Entered from a hook stub with the hook in r11 (x86_64.S). */
TGG_HIDDEN void tgg_dispatch(void);
/* Calls fn with the argument registers and stack arguments in r, and stores
 * its return registers back into r. */
TGG_HIDDEN void tgg_call(const void* fn, tgg_regs* r);
TGG_HIDDEN void tgg_dispatch_c(tgg_hook* hook, tgg_regs* r);

/* The hook table (hooks.c). */
/* The entry pad of a hookable game function: a function of the game,
 * exported or static, built with an entry pad and with no copies the
 * compiler made for some callers. NULL with *why set otherwise. */
TGG_HIDDEN uint8_t* tgg_hook_pad(const char* symbol, const char** why);
TGG_HIDDEN void tgg_hook_add(int kind, uint8_t* pad, const char* symbol, const void* fn,
    int mod, const char* mod_id);
/* Writes every added hook into the game. With skippable set, a hook that only
 * replaces goes through the dispatcher too, so tgg_skipped_mod can skip it. */
TGG_HIDDEN void tgg_hooks_apply(bool skippable);

/* The one mod whose hooks and event handlers are not called, by the loader's
 * index, or -1 for none (loader.c). A skipped replacement calls the original. */
TGG_HIDDEN extern int tgg_skipped_mod;

/* The executable the runtime is linked into: the game. */
TGG_HIDDEN const void* tgg_game_base(void);
/* The address of a game symbol: exported, static by "file.c:name", or a
 * plain name only one static has (symtab.c). NULL with *why set when there
 * is none. */
TGG_HIDDEN const void* tgg_game_symbol(const char* symbol, const char** why);
/* A copy of a static game function the compiler made for some of its callers
 * (name.constprop.0, name.isra.0, name.part.0 in the same file), or NULL when
 * it has none. A .cold part is not a copy: callers still enter by the name. */
TGG_HIDDEN const char* tgg_game_symbol_clone(const char* symbol);
/* What the build found in the game's DWARF about a function: whether it
 * returns a struct through a hidden pointer, and how many call sites the
 * compiler inlined (symtab.c). */
TGG_HIDDEN void tgg_game_hookinfo(const char* symbol, bool* sret, unsigned* sites);

/* Events (events.c). */
/* The id of the event named name, or -1. */
TGG_HIDDEN int tgg_event_id(const char* name);
TGG_HIDDEN void tgg_event_subscribe(int id, const void* fn, int mod);
/* The runtime's own simulation state, which rolls back with the game. */
TGG_HIDDEN const tgg_state_decl* tgg_events_state(void);

/* Log lines (loader.c): "mods: ..." on stdout. */
TGG_HIDDEN void tgg_mods_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

/* SHA-256 (sha256.c). */
typedef struct tgg_sha256 {
    uint32_t state[8];
    uint64_t length;
    uint8_t block[64];
    size_t used;
} tgg_sha256;
TGG_HIDDEN void tgg_sha256_init(tgg_sha256* s);
TGG_HIDDEN void tgg_sha256_update(tgg_sha256* s, const void* data, size_t n);
TGG_HIDDEN void tgg_sha256_final(tgg_sha256* s, uint8_t out[32]);

#endif
