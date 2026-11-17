/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * How a mod reaches the game's functions and variables.
 *
 * A mod doesn't link against the game: the loader hands it every address.
 * Every mod source is compiled with game_imports.h (written by the game's
 * build, in the SDK) first, which does two things:
 *
 *   - A function keeps its name in the source and gets tgg_fn_<name> in the
 *     object file (#pragma redefine_extname). The mod's import object defines
 *     that as a jump through a slot, so calls and function pointers, static
 *     initializers included, work as written.
 *   - A variable the game's headers declare becomes a pointer in a slot,
 *     tgg_gd_<name>, used where the variable was (a macro). Anything that
 *     works on the variable works on the dereference, taking its address
 *     included, except a static initializer, which can't hold an address
 *     that is only known at load.
 *
 * A game function's address in the mod is the jump, so == against a pointer
 * the game stored is false: write TGG_GAME_FN(f) (tgg/mod.h) for the game's
 * own address. The build warns where a mod takes one (tools/tgg_fnaddr.c).
 *
 * The build then reads the undefined tgg_fn_ and tgg_gd_ names from the mod's
 * objects and writes the import object, one line each of
 *
 *     TGG_IMPORT_FN(name)
 *     TGG_IMPORT_DATA(name)
 *
 * which define the slot, the jump for a function, and a record (kind 7, a game
 * symbol) telling the loader the name and the slot. The loader checks every
 * name against the game before the library loads and fills each slot with
 * the symbol's address after. This works the same on every platform: no
 * operating system loader looks anything up in the executable.
 */
#ifndef TGG_IMPORT_H
#define TGG_IMPORT_H

#include "tgg/mod.h"

/* The slots and jumps stay inside the library. A DLL exports nothing it
 * doesn't mark, and GCC has no visibility for PE. */
#ifdef _WIN32
#define TGG_IMPORT_HIDDEN_
#else
#define TGG_IMPORT_HIDDEN_ visibility("hidden"),
#endif

/* The names are pasted and stringified in these bodies, never passed on to
 * another macro, so a variable's name isn't expanded into its own macro. */
#define TGG_IMPORT_DATA(name)                                                  \
    __attribute__((TGG_IMPORT_HIDDEN_ used)) void* tgg_gd_##name;              \
    TGG_RECORD_(TGG_KIND_SYMBOL, #name, &tgg_gd_##name);

#if defined(__x86_64__)
#define TGG_IMPORT_FN(name)                                                    \
    __attribute__((TGG_IMPORT_HIDDEN_ used)) void* tgg_gf_##name;              \
    TGG_RECORD_(TGG_KIND_SYMBOL, #name, &tgg_gf_##name);                       \
    __attribute__((TGG_IMPORT_HIDDEN_ naked)) void tgg_fn_##name(void)         \
    {                                                                          \
        __asm__("jmp *tgg_gf_" #name "(%rip)");                                \
    }
#elif defined(__aarch64__) && defined(__APPLE__)
/* GCC has no naked functions on AArch64: the jump is assembly of its own. */
#define TGG_IMPORT_FN(name)                                                    \
    __attribute__((TGG_IMPORT_HIDDEN_ used)) void* tgg_gf_##name;              \
    TGG_RECORD_(TGG_KIND_SYMBOL, #name, &tgg_gf_##name);                       \
    __asm__(".text\n"                                                          \
            ".private_extern _tgg_fn_" #name "\n"                              \
            ".p2align 2\n"                                                     \
            "_tgg_fn_" #name ":\n"                                             \
            "adrp x16, _tgg_gf_" #name "@PAGE\n"                               \
            "ldr x16, [x16, _tgg_gf_" #name "@PAGEOFF]\n"                      \
            "br x16\n");
#else
#error "tgg/internal/import.h: no jump for this architecture"
#endif

#endif
