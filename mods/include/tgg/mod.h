/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-melee mod API. Every mod includes this.
 *
 * Every declaration below becomes a fixed-size record in the mod's
 * "tggdecls" section. The port reads a mod's records from its file before
 * loading it, so a mod that's going to be refused never runs, and tools
 * read the same records to list a mod's hooks without running it.
 *
 * Docs: https://textures.gg/docs/mods/latest/writing-mods
 *
 *     static void init(void) { tgg_log("online"); }
 *     TGG_INIT(init);
 *
 * What a mod can reach from here and the other headers of tgg/ is the stable
 * tier: a mod built against it loads on any game with its API version and
 * target, across decomp syncs. Hooks on the game's own functions and its
 * symbols by name are the game tier, in tgg/game/.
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

#include <stdint.h>

#if !defined(TGG_RUNTIME)
#include "tgg/target.h" /* written by the port's build: TGG_TARGET */
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** The mod API's major version, carried in every mod as a record. A mod built
 * against another major doesn't load. */
#define TGG_API_MAJOR 0
/** The mod API's minor version, carried in every mod as a record. A mod built
 * against a newer minor than the game has doesn't load, and while the major
 * is 0, neither does one built against an older minor.
 * See https://textures.gg/docs/mods/latest/package-format#records */
#define TGG_API_MINOR 10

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
    /* The game layout a game-tier mod was compiled against; symbol holds its
     * id. A stable-tier mod has none. */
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

/* A mod's records are in the "tggdecls" section of its library. */
#if defined(__APPLE__)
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

/**
 * Declares a variable of the mod's own as game state: the port saves and
 * restores it with the game's memory, so it rolls back with everything else.
 * Any variable the simulation reads across frames must be declared.
 *
 *     static struct { int combo; float meter[4]; } state;
 *     TGG_STATE(state);
 *
 * State in game memory (the game's own, and data a game-tier mod writes there) needs nothing, and
 * neither do constants, tables filled once in TGG_INIT, or variables only
 * presentation code uses. Without it, a variable the simulation reads drifts
 * after a rollback and desyncs netplay. Keep plain values in it (counts,
 * frames, floats, indexes, a tgg_fighter), not addresses.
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
 * that needs the game here: content numbers, and in a game-tier mod, game
 * addresses (TGG_GAME_FN values, pointers to game data).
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
 * holds: the game's name, version and layout, and every mod that counts toward
 * the mod-set id with its version and its counted settings as they are now. A replay player resolves it to the
 * exact mods the replay needs. Valid when tgg_mod_set_id is, until the next
 * call.
 *
 *     {"format": 1, "game": {"name": "tgg-melee", "version": "0.1.0",
 *      "layout": "8b4abb940a5ef012"},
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

#if !defined(TGG_RUNTIME)
/* An address in the mod's library, which tells the port which mod calls. */
#ifdef _WIN32
__attribute__((selectany)) const char tgg_self_ = 0;
#else
__attribute__((weak, visibility("hidden"))) const char tgg_self_ = 0;
#endif

TGG_RECORD_(TGG_KIND_TARGET, TGG_TARGET, 0);
TGG_RECORD_(TGG_KIND_API_VERSION, TGG_STR_(TGG_API_MAJOR) "." TGG_STR_(TGG_API_MINOR), 0);
#endif

#ifdef __cplusplus
}
#endif

#endif
