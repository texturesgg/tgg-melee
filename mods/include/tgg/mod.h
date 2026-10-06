/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-melee mod API. A mod includes this, then the game headers it needs.
 *
 * Every declaration below becomes a fixed-size record in the mod's
 * "tggdecls" section. The port reads a mod's records from its file before
 * loading it, so a mod that's going to be refused never runs, and tools
 * read the same records to list a mod's hooks without running it.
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
 * Mods build on each other. A core mod declares its API once, in a header
 * it ships, and other mods include that header and call the functions:
 *
 *     #define REF_CORE TGG_PROVIDER(ref_core, "ref.core", 1)
 *     TGG_API(REF_CORE, int, register_clone, (int base_kind, const char* name));
 *
 * A mod that imports from another names it in its manifest's "depends",
 * loads after it, and does not load if it doesn't, or if it provides
 * another major version. TGG_EXPORT and TGG_IMPORT are the records
 * underneath, for when a header won't do.
 */
#ifndef TGG_MOD_H
#define TGG_MOD_H

#include <stdbool.h>
#include <stdint.h>

#if !defined(TGG_RUNTIME) && !defined(TGG_BUILTIN_MODULE)
#include "tgg/layout.h" /* written by the port's build: TGG_GAME_ABI, TGG_GAME_TARGET */

/* The game's bool is an int, as in MSL; a one-byte bool moves the fields of
 * every game struct after it. The SDK puts the port's stdbool.h first on the
 * include path, and C23, where bool is a keyword, can't be used. */
_Static_assert(sizeof(bool) == 4, "build with the SDK's include path and -std=gnu17");
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* The API this header is, carried in every mod as a record. A mod built
 * against a newer minor, or another major, doesn't load. */
#define TGG_API_MAJOR 0
#define TGG_API_MINOR 1

/* "TGG1", little-endian: the first field of every record. */
#define TGG_DECL_MAGIC 0x31474754u
#define TGG_DECL_SYMBOL_SIZE 120

enum tgg_decl_kind {
    TGG_KIND_BEFORE = 1,
    TGG_KIND_AFTER = 2,
    TGG_KIND_REPLACE = 3,
    /* The game layout the mod was compiled against; symbol holds its id. */
    TGG_KIND_GAME_ABI = 4,
    /* A function other mods may import; symbol is "name@major". */
    TGG_KIND_EXPORT = 5,
    /* symbol is "provider-id/name@major"; fn points at the pointer to fill. */
    TGG_KIND_IMPORT = 6,
    /* A game symbol, exported or static; fn points at the pointer to fill. */
    TGG_KIND_SYMBOL = 7,
    /* The target the mod was compiled for, e.g. x86_64-linux-gnu. */
    TGG_KIND_TARGET = 8,
    /* Game state the mod keeps in its own variable; a tgg_state_decl. */
    TGG_KIND_STATE = 9,
    /* An event subscription (tgg/events.h); symbol is the event's name. */
    TGG_KIND_EVENT = 10,
    /* 11 and 12 are content and settings. */
    /* The function TGG_INIT names. */
    TGG_KIND_INIT = 13,
    /* The API version the mod was built against, "major.minor". */
    TGG_KIND_API_VERSION = 14,
};

/* 136 bytes on LP64; the layout is part of the package format. */
typedef struct tgg_decl {
    uint32_t magic;
    uint32_t kind;
    char symbol[TGG_DECL_SYMBOL_SIZE];
    const void* fn;
} tgg_decl;

/* A TGG_KIND_STATE record: the same 136 bytes, with the variable's size
 * where the end of the string would be. */
typedef struct tgg_state_decl {
    uint32_t magic;
    uint32_t kind;
    char name[TGG_DECL_SYMBOL_SIZE - 8];
    uint64_t size;
    void* var;
} tgg_state_decl;

_Static_assert(sizeof(tgg_decl) == 136, "tgg_decl layout");
_Static_assert(sizeof(tgg_state_decl) == sizeof(tgg_decl), "tgg_state_decl layout");

#define TGG_CAT2_(a, b) a##b
#define TGG_CAT_(a, b) TGG_CAT2_(a, b)
#define TGG_STR2_(x) #x
#define TGG_STR_(x) TGG_STR2_(x)

/* A mod's records are in the "tggdecls" section of its library. A module
 * built into the executable (tgg/builtin.h) names itself with
 * TGG_BUILTIN_MODULE, a C identifier, and keeps its records in a section of
 * its own, so the loader reads them like any mod's. */
#ifdef TGG_BUILTIN_MODULE
#ifdef _WIN32
/* The linker joins .tggd$<module>$a, $m and $z into one section, in that order. */
#define TGG_DECLS_SECTION_ ".tggd$" TGG_STR_(TGG_BUILTIN_MODULE) "$m"
#else
#define TGG_DECLS_SECTION_ TGG_STR_(TGG_CAT_(tggdecls_, TGG_BUILTIN_MODULE))
#endif
#else
#define TGG_DECLS_SECTION_ "tggdecls"
#endif

/* Records are named by line and __COUNTER__: the line keeps the names apart
 * where __COUNTER__ restarts, as in clangd, which parses the headers apart
 * from the file. */
#define TGG_DECL_NAME_ TGG_CAT_(TGG_CAT_(tgg_decl_, __LINE__), TGG_CAT_(_, __COUNTER__))

#define TGG_RECORD_(kind, name, fn)                                            \
    __attribute__((used, section(TGG_DECLS_SECTION_), aligned(8))) static const \
        tgg_decl TGG_DECL_NAME_ = {                                            \
            TGG_DECL_MAGIC, (kind), name, (const void*) (fn)}

#define TGG_DECLARED_(sym)                                                     \
    _Static_assert(sizeof(&(sym)) != 0, "")

#define TGG_BEFORE(sym, fn)                                                    \
    TGG_DECLARED_(sym);                                                        \
    TGG_RECORD_(TGG_KIND_BEFORE, #sym, fn)

#define TGG_AFTER(sym, fn)                                                     \
    TGG_DECLARED_(sym);                                                        \
    TGG_RECORD_(TGG_KIND_AFTER, #sym, fn)

#define TGG_REPLACE(sym, fn)                                                   \
    _Static_assert(                                                            \
        __builtin_types_compatible_p(__typeof__(&(sym)), __typeof__(&(fn))),   \
        "TGG_REPLACE: " #fn " must have the type of " #sym);                   \
    TGG_RECORD_(TGG_KIND_REPLACE, #sym, fn)

#define TGG_EXPORT(name, fn) TGG_RECORD_(TGG_KIND_EXPORT, #name, fn)

#define TGG_IMPORT(var, provider, name)                                        \
    _Static_assert(sizeof(var) == sizeof(void*), "TGG_IMPORT: " #var           \
        " must be a function pointer");                                        \
    TGG_RECORD_(TGG_KIND_IMPORT, provider "/" #name, &(var))

/* A mod's API, declared once in a header the provider ships. The provider's
 * id and the API's major version are named once:
 *
 *     // ref_core.h
 *     #define REF_CORE TGG_PROVIDER(ref_core, "ref.core", 1)
 *     TGG_API(REF_CORE, int, register_clone, (int base_kind, const char* name));
 *
 * In ref.core itself the declaration is the function's prototype and its
 * export; ref.core defines the function as usual and the compiler checks it
 * against the header. In any other mod it is a pointer with the same type,
 * set before the mod's TGG_INIT runs, so callers write register_clone(...)
 * either way. The token (ref_core) is the provider's id with every character
 * that can't be in a C identifier turned into '_'; the build defines
 * TGG_SELF_<token> as 1 in the provider. Records carry the name as
 * "register_clone@1": a mod built against another major version doesn't
 * load. */
#define TGG_PROVIDER(token, id, major) token, id, major
#define TGG_API(provider, ret, fn, params) TGG_API_(provider, ret, fn, params)
#define TGG_API_(token, id, major, ret, fn, params)                            \
    TGG_CAT_(TGG_API_SELF_, TGG_IS_ONE_(TGG_CAT_(TGG_SELF_, token)))           \
    (id, major, ret, fn, params)
#define TGG_API_SELF_1(id, major, ret, fn, params)                             \
    ret fn params;                                                             \
    TGG_RECORD_(TGG_KIND_EXPORT, #fn "@" #major, fn)
#define TGG_API_SELF_0(id, major, ret, fn, params)                             \
    static ret(*fn) params;                                                    \
    TGG_RECORD_(TGG_KIND_IMPORT, id "/" #fn "@" #major, &fn)
/* 1 when x expands to 1, otherwise 0 (as Linux's IS_ENABLED). */
#define TGG_IS_ONE_(x) TGG_IS_ONE2_(TGG_CAT_(TGG_ONE_PROBE_, x))
#define TGG_IS_ONE2_(probe) TGG_ARG2_(probe, 0, ~)
#define TGG_ONE_PROBE_1 ~, 1,
#define TGG_ARG2_(a, b, ...) b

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
#define TGG_BEFORE_NAMED(name, fn) TGG_RECORD_(TGG_KIND_BEFORE, name, fn)
#define TGG_AFTER_NAMED(name, fn) TGG_RECORD_(TGG_KIND_AFTER, name, fn)
#define TGG_REPLACE_NAMED(name, fn) TGG_RECORD_(TGG_KIND_REPLACE, name, fn)
#define TGG_GAME_SYMBOL(var, name)                                             \
    _Static_assert(sizeof(var) == sizeof(void*), "TGG_GAME_SYMBOL: " #var      \
        " must be a pointer");                                                 \
    TGG_RECORD_(TGG_KIND_SYMBOL, name, &(var))

/* The hooked function itself, skipping every hook and replacement. NULL if
 * the symbol is not a hookable function of the game. Each use site looks it
 * up once. */
const void* tgg_original_(const char* symbol);
#define TGG_ORIGINAL_ONCE_(name)                                               \
    ({                                                                         \
        static const void* tgg_original_fn_;                                   \
        if (tgg_original_fn_ == 0) {                                           \
            tgg_original_fn_ = tgg_original_(name);                            \
        }                                                                      \
        tgg_original_fn_;                                                      \
    })
#define TGG_ORIGINAL(sym) ((__typeof__(&(sym))) TGG_ORIGINAL_ONCE_(#sym))
#define TGG_ORIGINAL_NAMED(type, name) ((type) TGG_ORIGINAL_ONCE_(name))

/* A game function's address in a mod is the mod's own jump to it
 * (tgg/import.h), so comparing it with a pointer the game stored, or with
 * another mod's, doesn't match with ==, and the build warns where a mod takes
 * one (tools/tgg_fnaddr.c). Two ways to say what you mean:
 *
 *     TGG_GAME_FN(f)           the game's own address of the function f, read
 *                              from its slot: compare it, store it in a game
 *                              structure. Only at run time, not in a static
 *                              initializer (the address isn't known until load).
 *     TGG_IS_GAME_FN(ptr, f)   whether ptr is the game's function f, however
 *                              ptr got here:
 *
 *         if (TGG_IS_GAME_FN(fp->anim_cb, ftCo_Wait_Anim)) { ... }
 *
 * Neither takes the jump's address, so the build has nothing to warn about.
 * f is a game function's name, which the compiler checks. */
#define TGG_GAME_FN(f)                                                         \
    (__extension__({                                                           \
        extern void* tgg_gf_##f __attribute__((visibility("hidden")));         \
        (void) sizeof(&f);                                                     \
        (void*) tgg_gf_##f;                                                    \
    }))

/* Whether two function pointers are the same function, for pointers that
 * aren't a game function's name: it follows a jump of that kind to the
 * game's function first, and compares anything else as it is. Writing a game
 * function's name here takes its jump's address (and warns); use
 * TGG_IS_GAME_FN for that. */
#if defined(__x86_64__)
static inline const void* tgg_fn_target_(const void* f)
{
    const unsigned char* p = (const unsigned char*) f;
    if (p != 0 && p[0] == 0xf3 && p[1] == 0x0f && p[2] == 0x1e && p[3] == 0xfa) {
        p += 4; /* endbr64 */
    }
    if (p != 0 && p[0] == 0xff && p[1] == 0x25) { /* jmp *disp32(%rip) */
        int disp;
        __builtin_memcpy(&disp, p + 2, sizeof disp);
        return *(const void* const*) (p + 6 + disp);
    }
    return f;
}
#define TGG_SAME_FN(a, b)                                                      \
    (tgg_fn_target_((const void*) (a)) == tgg_fn_target_((const void*) (b)))
#define TGG_IS_GAME_FN(ptr, f)                                                 \
    (tgg_fn_target_((const void*) (ptr)) == TGG_GAME_FN(f))
#endif

/* Game state a mod keeps in its own variable: the port saves and restores
 * it with the game's memory, so it rolls back with everything else. Any
 * variable the simulation reads across frames must be declared:
 *
 *     static struct { int combo; float meter[4]; } state;
 *     TGG_STATE(state);
 *
 * State in game memory (fighters, TGG_GAME_SYMBOL data) needs nothing. */
#define TGG_STATE(var)                                                         \
    __attribute__((used, section(TGG_DECLS_SECTION_), aligned(8))) static      \
        const tgg_state_decl TGG_DECL_NAME_ = {                                \
            TGG_DECL_MAGIC, TGG_KIND_STATE, #var, sizeof(var), (void*) &(var)}

/* The mod's init function, at most one per mod. It runs once, in load
 * order, after every accepted mod's hooks are in place and its imports and
 * game symbols are set, before the game starts:
 *
 *     static void init(void) { tgg_log("online"); }
 *     TGG_INIT(init);
 */
#define TGG_INIT(fn)                                                           \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&(fn)),             \
        void (*)(void)), "TGG_INIT: " #fn " must be void " #fn "(void)");      \
    TGG_RECORD_(TGG_KIND_INIT, "", fn)

/* Nonzero while the port re-runs frames after a rollback. Hooks still run
 * then and must update game state as before, but should skip effects
 * outside the game, such as sound, which already happened. */
int tgg_resim(void);

/* Writes one line to the game's log, after the mod's id. Lines written
 * while the port re-runs frames are dropped. */
#define tgg_log(...) tgg_log_(&tgg_self_, __VA_ARGS__)
void tgg_log_(const void* self, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

#if !defined(TGG_RUNTIME) && !defined(TGG_BUILTIN_MODULE)
/* An address in the mod's library, which tells the port which mod calls. */
#ifdef _WIN32
__attribute__((selectany)) const char tgg_self_ = 0;
#else
__attribute__((weak, visibility("hidden"))) const char tgg_self_ = 0;
#endif

TGG_RECORD_(TGG_KIND_GAME_ABI, TGG_GAME_ABI, 0);
TGG_RECORD_(TGG_KIND_TARGET, TGG_GAME_TARGET, 0);
TGG_RECORD_(TGG_KIND_API_VERSION, TGG_STR_(TGG_API_MAJOR) "." TGG_STR_(TGG_API_MINOR), 0);
#endif

#ifdef __cplusplus
}
#endif

#endif
