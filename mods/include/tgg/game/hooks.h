/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Hooks on the game's own functions, and the game's symbols by name: the
 * game tier (tgg/game/tier.h). A mod that includes this is built for one
 * game layout and rebuilt for the next.
 *
 *     static void on_landing(Fighter_GObj* gobj) { ... }
 *     TGG_AFTER(ftCo_LandingAir_IASA, on_landing);
 *
 *     static void landing(Fighter_GObj* gobj)
 *     {
 *         if (...) return;
 *         TGG_ORIGINAL(ftCo_Landing_IASA)(gobj);
 *     }
 *     TGG_REPLACE(ftCo_Landing_IASA, landing);
 *
 * Before and after hooks take the hooked function's parameters and return
 * void. They run in mod load order around the function: every before hook,
 * then the function (or the one replacement), then every after hook. The
 * caller sees the return value of the function or its replacement. A
 * replacement has the hooked function's exact type, checked at compile time,
 * and reaches the unhooked function through TGG_ORIGINAL. Two mods that
 * replace the same function cannot both load.
 *
 * A hooked symbol must be declared by the game headers the mod includes;
 * the declaration is what catches a misspelled name at compile time.
 *
 * Docs: https://textures.gg/docs/mods/latest/native/hooks
 */
#ifndef TGG_GAME_HOOKS_H
#define TGG_GAME_HOOKS_H

#include "tgg/game/tier.h"

#define TGG_DECLARED_(sym)                                                     \
    _Static_assert(sizeof(&(sym)) != 0, "")

/**
 * Runs `fn` before the game function `sym`, with the same arguments.
 *
 * `fn` takes the hooked function's parameters and returns void. Every before
 * hook runs, in mod load order, then the function (or its replacement), then
 * every after hook. A before hook can't change the arguments or skip the
 * call. To do that, use TGG_REPLACE.
 *
 * `sym` must be declared by a game header you include, so a misspelled name
 * fails to compile. Static functions are hooked with TGG_BEFORE_NAMED.
 *
 * Hooks on game logic run again when the port re-runs frames after a
 * rollback, so keep your state in game memory or TGG_STATE. The hook changes
 * the game's behavior for everyone, so every code mod counts toward the
 * mod-set id that players compare before a netplay match.
 *
 * @code
 * static void on_landing(Fighter_GObj* gobj) { tgg_log("landed"); }
 * TGG_BEFORE(ftCo_LandingAir_IASA, on_landing);
 * @endcode
 *
 * See https://textures.gg/docs/mods/latest/native/hooks#before-after-replace
 */
#define TGG_BEFORE(sym, fn)                                                    \
    TGG_DECLARED_(sym);                                                        \
    TGG_RECORD_(TGG_KIND_BEFORE, #sym, fn)

/**
 * Runs `fn` after the game function `sym` returns, with the same arguments.
 *
 * `fn` takes the hooked function's parameters and returns void. The caller
 * still sees the return value of the function (or its replacement). Use it to
 * adjust what the function did, like a fighter's fields once its update ran.
 * A function that returns a struct larger than 16 bytes can't take a before or
 * after hook (use TGG_REPLACE).
 *
 * Hooks on game logic run again when frames are re-run after a rollback, and
 * every code mod counts toward the mod-set id for netplay.
 *
 * See https://textures.gg/docs/mods/latest/native/hooks#before-after-replace
 */
#define TGG_AFTER(sym, fn)                                                     \
    TGG_DECLARED_(sym);                                                        \
    TGG_RECORD_(TGG_KIND_AFTER, #sym, fn)

/**
 * Replaces the game function `sym` with `fn`, which has exactly its type (the
 * compiler checks).
 *
 * Callers get `fn`'s return value. To keep the game's behavior and change
 * only part of it, call the original with TGG_ORIGINAL(sym). Only one mod can
 * replace a function: a second one is refused, and so is one replacing what a
 * built-in module replaces. Before and after hooks still run around the
 * replacement.
 *
 * @code
 * static void landing(Fighter_GObj* gobj)
 * {
 *     if (skip) return;
 *     TGG_ORIGINAL(ftCo_Landing_IASA)(gobj);
 * }
 * TGG_REPLACE(ftCo_Landing_IASA, landing);
 * @endcode
 *
 * It changes how the game plays, so every code mod counts toward the mod-set
 * id for netplay.
 *
 * See https://textures.gg/docs/mods/latest/native/hooks#before-after-replace
 */
#define TGG_REPLACE(sym, fn)                                                   \
    _Static_assert(                                                            \
        __builtin_types_compatible_p(__typeof__(&(sym)), __typeof__(&(fn))),   \
        "TGG_REPLACE: " #fn " must have the type of " #sym);                   \
    TGG_RECORD_(TGG_KIND_REPLACE, #sym, fn)

/* Static game functions and data are not declared in headers, so they are
 * named by string, "file.c:symbol" (the source file's name, no directory),
 * as the SDK's symbols.txt lists them. A plain string names an exported
 * symbol, or the one static with that name. These skip the compile-time
 * checks the identifier forms make:
 *
 *     TGG_BEFORE_NAMED("ftCo_Attack1.c:checkAttack11", before_jab_check);
 *
 *     static CSSIcon (*icons)[26];
 *     TGG_GAME_SYMBOL(icons, "mncharsel.c:icons");
 *
 * TGG_GAME_SYMBOL sets the pointer before any TGG_INIT runs. */
/** TGG_BEFORE by name, for a static function or one no header declares:
 * "file.c:symbol". No compile-time check: get `fn`'s signature right yourself.
 * See https://textures.gg/docs/mods/latest/native/hooks#static-functions-and-data */
#define TGG_BEFORE_NAMED(name, fn) TGG_RECORD_(TGG_KIND_BEFORE, name, fn)
/** TGG_AFTER by name: "file.c:symbol". No compile-time check.
 * See https://textures.gg/docs/mods/latest/native/hooks#static-functions-and-data */
#define TGG_AFTER_NAMED(name, fn) TGG_RECORD_(TGG_KIND_AFTER, name, fn)
/** TGG_REPLACE by name: "file.c:symbol". No compile-time check, so the type
 * of `fn` must match the game function's. Reach the original with
 * TGG_ORIGINAL_NAMED.
 * See https://textures.gg/docs/mods/latest/native/hooks#static-functions-and-data */
#define TGG_REPLACE_NAMED(name, fn) TGG_RECORD_(TGG_KIND_REPLACE, name, fn)
/**
 * Points the pointer `var` at a game variable (or any game symbol) that no
 * header declares, by name: "file.c:symbol" for a static, or the plain name.
 * The pointer is set before any TGG_INIT runs, so use it from there on.
 * The type of the pointer is yours to get right.
 *
 * Reading it is free. Writing game data is part of the simulation, so it
 * rolls back with the game, and every code mod counts toward the mod-set id
 * for netplay.
 *
 * See https://textures.gg/docs/mods/latest/native/hooks#static-functions-and-data
 */
#define TGG_GAME_SYMBOL(var, name)                                             \
    _Static_assert(sizeof(var) == sizeof(void*), "TGG_GAME_SYMBOL: " #var      \
        " must be a pointer");                                                 \
    TGG_RECORD_(TGG_KIND_SYMBOL, name, &(var))

/** What TGG_ORIGINAL looks up. Don't call it. NULL if the symbol isn't a
 * hookable function of the game. */
const void* tgg_original_(const char* symbol);
#define TGG_ORIGINAL_ONCE_(name)                                               \
    ({                                                                         \
        static const void* tgg_original_fn_;                                   \
        if (tgg_original_fn_ == 0) {                                           \
            tgg_original_fn_ = tgg_original_(name);                            \
        }                                                                      \
        tgg_original_fn_;                                                      \
    })
/**
 * The game function `sym` itself, skipping every hook and replacement, as a
 * function pointer of its type. A replacement that calls it keeps the game's
 * behavior and changes only what it needs to. It works anywhere in the mod,
 * not only in the replacement. Each use site looks it up once.
 *
 * @code
 * TGG_ORIGINAL(ftCo_Landing_IASA)(gobj);
 * @endcode
 *
 * See https://textures.gg/docs/mods/latest/native/hooks#calling-the-original
 */
#define TGG_ORIGINAL(sym) ((__typeof__(&(sym))) TGG_ORIGINAL_ONCE_(#sym))
/** TGG_ORIGINAL by name, cast to the function pointer type `type`:
 * `TGG_ORIGINAL_NAMED(void (*)(Fighter_GObj*), "ftCo_Attack1.c:checkAttack11")`.
 * See https://textures.gg/docs/mods/latest/native/hooks#static-functions-and-data */
#define TGG_ORIGINAL_NAMED(type, name) ((type) TGG_ORIGINAL_ONCE_(name))

/**
 * The game's own address of the game function `f`, to use as a value.
 *
 * A game function's address in a mod is the mod's own jump to it
 * (tgg/internal/import.h), so comparing it with a pointer the game stored, or with
 * another mod's, doesn't match with ==, and the build warns where a mod takes
 * one (tools/tgg_fnaddr.c). Whenever you need a game function as a value
 * rather than a call (comparing it with a pointer the game stored, storing it
 * in a game structure, putting it in a table), write TGG_GAME_FN(f): the
 * game's own address of f, read from its slot, so plain == works:
 *
 *     if (fp->anim_cb == TGG_GAME_FN(ftCo_Wait_Anim)) { ... }
 *
 * Run time only, not in a static initializer (the address isn't known until
 * load): set those in TGG_INIT. Calling f, or passing it to the game as a
 * callback, needs nothing. f is a game function's name, which the compiler
 * checks.
 *
 * See https://textures.gg/docs/mods/latest/native/hooks#a-game-functions-address
 */
#define TGG_GAME_FN(f)                                                         \
    (__extension__({                                                           \
        extern void* tgg_gf_##f __attribute__((visibility("hidden")));         \
        (void) sizeof(&f);                                                     \
        (void*) tgg_gf_##f;                                                    \
    }))


#endif
