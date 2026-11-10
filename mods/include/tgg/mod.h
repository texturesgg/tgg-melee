/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-melee mod API. A mod includes this, then the game headers it needs.
 *
 * Every declaration below becomes a fixed-size record in the mod's
 * "tggdecls" section. The port reads a mod's records from its file before
 * loading it, so a mod that's going to be refused never runs, and tools
 * read the same records to list a mod's hooks without running it.
 *
 * Docs: https://textures.gg/docs/mods/latest/writing-mods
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

/** The mod API's major version, carried in every mod as a record. A mod built
 * against another major doesn't load. */
#define TGG_API_MAJOR 0
/** The mod API's minor version, carried in every mod as a record. A mod built
 * against a newer minor than the game has doesn't load.
 * See https://textures.gg/docs/mods/latest/package-format#records */
#define TGG_API_MINOR 3

/* "TGG1", little-endian: the first field of every record. */
#define TGG_DECL_MAGIC 0x31474754u
#define TGG_DECL_SYMBOL_SIZE 120

/** What a record in a mod's "tggdecls" section says. The macros in this header
 * write them, so a mod never does. Tools read them to list a mod's hooks
 * without running it.
 * See https://textures.gg/docs/mods/latest/package-format#records */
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
    /* Content the mod adds; symbol is "<kind>:<id>" ("screen:browser", a
     * tgg/screen.h screen), fn points at its description. */
    TGG_KIND_CONTENT = 11,
    /* A setting (tgg/settings.h); symbol is its key, fn points at its
     * tgg_setting. */
    TGG_KIND_SETTING = 12,
    /* The function TGG_INIT names. */
    TGG_KIND_INIT = 13,
    /* The API version the mod was built against, "major.minor". */
    TGG_KIND_API_VERSION = 14,
};

/** One record: a fixed 136 bytes on LP64. The layout is part of the package
 * format.
 * See https://textures.gg/docs/mods/latest/package-format#records */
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
#elif defined(__APPLE__)
/* A Mach-O section is named in its segment, in at most 16 characters. */
#define TGG_DECLS_SECTION_ "__DATA,tggd_" TGG_STR_(TGG_BUILTIN_MODULE)
#else
#define TGG_DECLS_SECTION_ TGG_STR_(TGG_CAT_(tggdecls_, TGG_BUILTIN_MODULE))
#endif
#elif defined(__APPLE__)
#define TGG_DECLS_SECTION_ "__DATA,tggdecls"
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
 * See https://textures.gg/docs/mods/latest/hooks#before-after-replace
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
 * See https://textures.gg/docs/mods/latest/hooks#before-after-replace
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
 * See https://textures.gg/docs/mods/latest/hooks#before-after-replace
 */
#define TGG_REPLACE(sym, fn)                                                   \
    _Static_assert(                                                            \
        __builtin_types_compatible_p(__typeof__(&(sym)), __typeof__(&(fn))),   \
        "TGG_REPLACE: " #fn " must have the type of " #sym);                   \
    TGG_RECORD_(TGG_KIND_REPLACE, #sym, fn)

/**
 * The record under TGG_API in the mod that provides a function: offers `fn`
 * to other mods as `name`. Prefer TGG_API in a header.
 * See https://textures.gg/docs/mods/latest/writing-mods#mods-that-build-on-each-other
 */
#define TGG_EXPORT(name, fn) TGG_RECORD_(TGG_KIND_EXPORT, #name, fn)

/**
 * The record under TGG_API in a mod that uses another's function: `var` is a
 * function pointer the port fills before TGG_INIT runs. `provider` is the
 * providing mod's id, and the mod must list it in its manifest's "depends".
 * Prefer TGG_API in a header.
 * See https://textures.gg/docs/mods/latest/writing-mods#mods-that-build-on-each-other
 */
#define TGG_IMPORT(var, provider, name)                                        \
    _Static_assert(sizeof(var) == sizeof(void*), "TGG_IMPORT: " #var           \
        " must be a function pointer");                                        \
    TGG_RECORD_(TGG_KIND_IMPORT, provider "/" #name, &(var))

/**
 * Names a provider in TGG_API: `token`, `id`, `major`.
 * `token` is the provider's mod id with every character that can't be in a C
 * name turned into `_` ("ref.core" is `ref_core`), `id` is the mod id as a
 * string, and `major` is the API's major version.
 * See https://textures.gg/docs/mods/latest/writing-mods#mods-that-build-on-each-other
 */
#define TGG_PROVIDER(token, id, major) token, id, major

/**
 * A mod's API, declared once in a header the provider ships. The provider's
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
 * load.
 *
 * A mod that uses the API lists the provider in its manifest's "depends".
 * Change `major` when a signature changes, so mods built against the old one
 * are refused instead of calling it wrong.
 *
 * See https://textures.gg/docs/mods/latest/writing-mods#mods-that-build-on-each-other
 */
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
/** TGG_BEFORE by name, for a static function or one no header declares:
 * "file.c:symbol". No compile-time check: get `fn`'s signature right yourself.
 * See https://textures.gg/docs/mods/latest/hooks#static-functions-and-data */
#define TGG_BEFORE_NAMED(name, fn) TGG_RECORD_(TGG_KIND_BEFORE, name, fn)
/** TGG_AFTER by name: "file.c:symbol". No compile-time check.
 * See https://textures.gg/docs/mods/latest/hooks#static-functions-and-data */
#define TGG_AFTER_NAMED(name, fn) TGG_RECORD_(TGG_KIND_AFTER, name, fn)
/** TGG_REPLACE by name: "file.c:symbol". No compile-time check, so the type
 * of `fn` must match the game function's. Reach the original with
 * TGG_ORIGINAL_NAMED.
 * See https://textures.gg/docs/mods/latest/hooks#static-functions-and-data */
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
 * See https://textures.gg/docs/mods/latest/hooks#static-functions-and-data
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
 * See https://textures.gg/docs/mods/latest/hooks#calling-the-original
 */
#define TGG_ORIGINAL(sym) ((__typeof__(&(sym))) TGG_ORIGINAL_ONCE_(#sym))
/** TGG_ORIGINAL by name, cast to the function pointer type `type`:
 * `TGG_ORIGINAL_NAMED(void (*)(Fighter_GObj*), "ftCo_Attack1.c:checkAttack11")`.
 * See https://textures.gg/docs/mods/latest/hooks#static-functions-and-data */
#define TGG_ORIGINAL_NAMED(type, name) ((type) TGG_ORIGINAL_ONCE_(name))

/**
 * The game's own address of the game function `f`, to use as a value.
 *
 * A game function's address in a mod is the mod's own jump to it
 * (tgg/import.h), so comparing it with a pointer the game stored, or with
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
 * See https://textures.gg/docs/mods/latest/hooks#a-game-functions-address
 */
#define TGG_GAME_FN(f)                                                         \
    (__extension__({                                                           \
        extern void* tgg_gf_##f __attribute__((visibility("hidden")));         \
        (void) sizeof(&f);                                                     \
        (void*) tgg_gf_##f;                                                    \
    }))

/**
 * Declares a variable of the mod's own as game state: the port saves and
 * restores it with the game's memory, so it rolls back with everything else.
 * Any variable the simulation reads across frames must be declared.
 *
 *     static struct { int combo; float meter[4]; } state;
 *     TGG_STATE(state);
 *
 * State in game memory (fighters, TGG_GAME_SYMBOL data) needs nothing, and
 * neither do constants, tables filled once in TGG_INIT, or variables only
 * presentation code uses. Without it, a variable the simulation reads drifts
 * after a rollback and desyncs netplay. Keep plain values in it (counts,
 * frames, floats, indexes), not addresses: store a player index, not a
 * Fighter*.
 *
 * See https://textures.gg/docs/mods/latest/state-and-rollback#what-rolls-back
 */
#define TGG_STATE(var)                                                         \
    __attribute__((used, section(TGG_DECLS_SECTION_), aligned(8))) static      \
        const tgg_state_decl TGG_DECL_NAME_ = {                                \
            TGG_DECL_MAGIC, TGG_KIND_STATE, #var, sizeof(var), (void*) &(var)}

/**
 * The mod's init function `fn`, `void fn(void)`, at most one per mod. It runs
 * once, in load order, after every accepted mod's hooks are in place and its
 * imports and game symbols are set, before the game starts. Set up anything
 * that needs a game address here (TGG_GAME_FN values, pointers to game data).
 *
 *     static void init(void) { tgg_log("online"); }
 *     TGG_INIT(init);
 *
 * See https://textures.gg/docs/mods/latest/writing-mods#what-a-mod-looks-like
 */
#define TGG_INIT(fn)                                                           \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&(fn)),             \
        void (*)(void)), "TGG_INIT: " #fn " must be void " #fn "(void)");      \
    TGG_RECORD_(TGG_KIND_INIT, "", fn)

/**
 * Nonzero while the port re-runs frames after a rollback. Hooks still run
 * then and must update game state as before, but should skip effects
 * outside the game, such as sound or writing a file, which already happened.
 * tgg_log already drops its lines then.
 * See https://textures.gg/docs/mods/latest/state-and-rollback#re-runs
 */
int tgg_resim(void);

/**
 * The mod-set id: 16 hex digits over every mod that counts toward netplay, in
 * load order (each one's id, version and the SHA-256 of its library, the
 * built-in modules included), and every file that can affect play. Two games
 * play alike only when their ids match, so netplay peers compare it before a
 * match. Empty when nothing counts. Valid once every mod's TGG_INIT has run
 * (in any event, not in TGG_INIT itself).
 * See https://textures.gg/docs/mods/latest/rollback#what-peers-compare
 */
const char* tgg_mod_set_id(void);

/**
 * The mods that count toward the mod-set id, as "id version" in load order,
 * separated by ", ": for telling a player what differs. Valid when
 * tgg_mod_set_id is.
 */
const char* tgg_mod_set_names(void);

/**
 * The mod-set id without the libraries' own hashes: 16 hex digits over each
 * counted mod's id, version, source (the commit of the reviewed source
 * textures.gg built it from, the manifest's "source") and settings, and the
 * counted files. A mod's library differs between platforms (a Linux build and
 * a macOS build of the same source), so two players on different platforms
 * compare this. Players on the
 * same platform compare tgg_mod_set_id. Valid when tgg_mod_set_id is.
 * See https://textures.gg/docs/mods/latest/rollback#what-peers-compare
 */
const char* tgg_mod_set_versions(void);

/**
 * 16 hex digits over every mod that loaded, display mods included: each one's
 * id, version and source. Netplay compares it as well as the mod-set id when
 * the host asks for every mod to match (a tournament, a ladder). Valid when
 * tgg_mod_set_id is.
 * See https://textures.gg/docs/mods/latest/rollback#what-peers-compare
 */
const char* tgg_mod_set_all(void);

/**
 * The display mods that loaded, as "id version" separated by ", ", or "":
 * mods a review marked as only changing what a player sees, which stay out of
 * the mod-set id. For telling a player what the other game has. Valid when
 * tgg_mod_set_id is.
 */
const char* tgg_mod_set_display(void);

/**
 * The running game as a mod profile, the JSON a replay's metadata.tgg.profile
 * holds: the game's name, version and layout, each built-in module on or off,
 * and every other mod that counts toward the mod-set id with its version and
 * its counted settings as they are now. A replay player resolves it to the
 * exact mods the replay needs. Valid when tgg_mod_set_id is, until the next
 * call.
 *
 *     {"format": 1, "game": {"name": "tgg-melee", "version": "0.1.0",
 *      "layout": "8b4abb940a5ef012", "settings": {"tgg.unlocks": true}},
 *      "mods": [{"id": "tgg.competitive-rules", "version": "0.1.2",
 *                "settings": {"stocks": 4}}]}
 */
const char* tgg_mod_set_profile(void);

/**
 * The version of the mod `id` ("1.2.0") when it's loaded, else NULL: for a
 * mod that works better with another one installed, or that tells the
 * player which one to install. Valid from TGG_INIT on, the mods that load
 * after this one included.
 */
const char* tgg_mod_loaded(const char* id);

/**
 * A function the loaded mod `id` exports, by its record's name,
 * "name@major" as TGG_API writes it ("replay_playing@1"), else NULL: for a
 * mod that uses another's API when it's there, without listing it in
 * "depends". Cast it to the function's type, which the provider's header
 * gives. Valid from TGG_INIT on.
 *
 *     int (*playing)(void) = (int (*)(void)) tgg_mod_export("tgg.replay-player",
 *                                                            "replay_playing@1");
 *     if (playing != NULL && playing()) { ... }
 *
 * See https://textures.gg/docs/mods/latest/writing-mods#mods-that-build-on-each-other
 */
const void* tgg_mod_export(const char* id, const char* name);

/**
 * This build of the game: "<name> <version> <layout id>". Peers compare it
 * with the mod-set id: the game's own code differs between builds.
 */
const char* tgg_game_build(void);

/**
 * Writes one line to the game's log, after the mod's id, with printf
 * formatting. Lines written while the port re-runs frames are dropped, so
 * each shows once.
 *
 * @code
 * tgg_log("combo %d", n);   // my-mod: combo 3
 * @endcode
 *
 * See https://textures.gg/docs/mods/latest/debugging#the-log
 */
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
