/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The mod loader, as the port's host drives it from main before the game
 * starts. Each folder of the mods directory is a mod named by its id. The steps
 * run in this order:
 *
 *   tgg_mods_scan      reads each
 *                      manifest and its library's records from the file,
 *                      without loading it, and refuses what can't load in
 *                      this build;
 *   (host)             converts each mod's files, refusing a mod whose
 *                      files that count toward netplay don't convert (tgg_mods_refuse);
 *   tgg_mods_resolve   fixes the load order and refuses what can't load
 *                      together: dependencies, conflicting replacements,
 *                      missing imports, and anything depending on a refused
 *                      mod;
 *   tgg_mods_load      loads the accepted libraries, fills their imports and
 *                      game symbols, and patches the hooked functions;
 *   (host)             serves the accepted mods' files, in load order;
 *   tgg_mods_init      runs each mod's TGG_INIT in load order.
 *
 * Refusal is per mod, logged with the reason.
 */
#ifndef TGG_MODS_H
#define TGG_MODS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Reads the built-in modules and every mod in dir (NULL for none). Returns
 * the number found, refused or not. */
int tgg_mods_scan(const char* dir);
int tgg_mods_count(void);
const char* tgg_mods_id(int mod);
/* The mod's folder. */
/* The mod's folder. */
const char* tgg_mods_path(int mod);
/* The queries below return int: the host's bool is the game's int, and the runtime's is
 * a one-byte _Bool, so a bool result would leave garbage in the upper bits. */
int tgg_mods_refused(int mod);
/* Why a mod was refused, or NULL. */
const char* tgg_mods_refusal(int mod);
/* The last warning a mod got at load (a hook that misses some calls), or NULL. */
const char* tgg_mods_warning(int mod);
void tgg_mods_refuse(int mod, const char* why);

/* The docs for this release, "https://textures.gg/docs/mods/<major.minor>" (latest in a dev
 * build), which messages that need the reader to look further link to as "(see <url>/page#anchor)".
 * Written by the build (game_info.c). */
extern const char tgg_game_docs_url[];
/* The host found a file of the mod that can affect play (an override of a
 * file other than the kinds netplay peers may differ on), so the mod counts
 * toward the mod-set id even without code. `why` is what the log says. */
void tgg_mods_mark_counted(int mod, const char* why);
/* The host found a file of the mod that is free because of what it checked,
 * such as a costume that only changes textures; the log says `what` for a mod
 * that stays free. */
void tgg_mods_note_free(int mod, const char* what);
/* Whether the mod is in the mod-set id: any mod with code (a built-in module
 * included), a mod of files alone with a file that can affect play, and what
 * a counted mod depends on. Final after tgg_mods_load. */
int tgg_mods_counted(int mod);
/* Whether the mod has code: a library, or a built-in module. */
int tgg_mods_has_code(int mod);

void tgg_mods_resolve(void);
/* The accepted mods in load order, as indices; valid after
 * tgg_mods_resolve, and shorter after tgg_mods_load if a library failed. */
int tgg_mods_order(const int** order);

void tgg_mods_load(void);

/* A file the overlay serves that enters the mod-set id: a file that can affect
 * play, and every file of a counted mod. */
void tgg_mods_add_counted_file(const char* disc_path, const uint8_t sha256[32]);

void tgg_mods_init(void);

/* 16 hex digits over the counted mods in load order (built-in modules
 * included, by id and version) and the counted files; empty when there are
 * none. Valid after tgg_mods_init. */
const char* tgg_mods_set_id(void);

/* Variables accepted mods declared with TGG_STATE, which rollback saves
 * and restores with the game's memory. */
typedef struct tgg_state_region {
    const char* name; /* "mod-id:variable" */
    void* ptr;
    size_t len;
    /* A display or offline mod's: this game's alone. Saved and restored,
     * but not in the netplay checksum, since another game may not have it */
    bool local;
    /* A script's state block (script.h): its header and the bytes it says
     * it uses are compared as they are */
    bool plain;
} tgg_state_region;
int tgg_mods_state(const tgg_state_region** regions);
/* How many of a plain region's bytes are compared: a script block's header
 * and the data it says it uses */
size_t tgg_mods_state_used(const tgg_state_region* region);

/* A function a native mod offers scripts, from its assets/script-api.json
 * (docs/scripts.md, "Calling a native mod"). Types are 'i' int, 'b' bool,
 * 'f' float, 's' string, and 'v' for a result of none. */
#define TGG_SCRIPT_API_PARAMS 4
typedef struct tgg_mods_script_fn {
    char name[48]; /* what scripts call it */
    char returns;
    char params[TGG_SCRIPT_API_PARAMS + 1]; /* NUL-ended */
    char param_names[TGG_SCRIPT_API_PARAMS][32];
    const void* fn;
} tgg_mods_script_fn;
/* The functions mod `id` offers scripts (none for most, and none for a
 * counted mod), or -1 when it isn't loaded or is switched off for a netplay
 * session */
int tgg_mods_script_api(const char* id, const tgg_mods_script_fn** fns);
/* Calls `f` with its arguments, as many as f->params names, as the C function
 * its table describes; the result in *out. 0 when the shape isn't one the
 * port has (it always is, for a table the loader read). */
typedef union tgg_native_value {
    int i;
    float f;
    const char* s;
} tgg_native_value;
int tgg_mods_script_call(const tgg_mods_script_fn* f, const tgg_native_value* args, tgg_native_value* out);

/* Calls fn for each record of `kind` of the accepted mods, in load order:
 * the mod, the record's symbol, and what its fn points at (relocated).
 * Valid after tgg_mods_load. */
typedef void tgg_mods_record_fn(int mod, const char* symbol, const void* fn, void* user);
void tgg_mods_each_record(uint32_t kind, tgg_mods_record_fn* fn, void* user);
/* The index of the mod with this id, or -1 */
int tgg_mods_index(const char* id);
/* The loaded mod whose library holds `addr` (a mod's tgg_self_), or -1 */
int tgg_mods_of(const void* addr);
/* The mod's name from its manifest, or its id */
const char* tgg_mods_name(int mod);
/* The mod's manifest version, or "" */
const char* tgg_mods_version(int mod);
/* The mod's netplay impact class: Display (free), Gameplay (counted), or Offline */
enum { TGG_MOD_CLASS_DISPLAY = 0, TGG_MOD_CLASS_GAMEPLAY = 1, TGG_MOD_CLASS_OFFLINE = 2 };
int tgg_mods_class(int mod);

/* A fighter in a mod's manifest "content" (the registries, host/registry.c) */
#define TGG_FIGHTER_ATTRS_MAX 32
/* Menu art, in the order of the game's CH_ART_* (melee/kind_table.h) */
enum { TGG_FIGHTER_ART_ICON, TGG_FIGHTER_ART_PORTRAIT, TGG_FIGHTER_ART_STOCK, TGG_FIGHTER_ART_RESULT_NAME, TGG_FIGHTER_ART_COUNT };
typedef struct tgg_mods_attr {
    char name[64]; /* a field of ftCo_DatAttrs */
    double value;
} tgg_mods_attr;
typedef struct tgg_mods_fighter {
    char id[65];    /* the mod's own id for it */
    char name[64];
    char base[132]; /* "melee/mario", or "<mod id>/<fighter id>" */
    tgg_mods_attr attrs[TGG_FIGHTER_ATTRS_MAX];
    int n_attrs;
    /* Art, PNG files in the mod's assets/, by TGG_FIGHTER_ART_*; "" keeps the base's */
    char art[TGG_FIGHTER_ART_COUNT][96];
} tgg_mods_fighter;
/* The fighters the mod's manifest adds, in its order */
int tgg_mods_fighters(int mod, const tgg_mods_fighter** fighters);
/* A costume in a mod's manifest "content": a file on top of one of a fighter's
 * own costumes (`like`), which is all the simulation sees */
enum { TGG_COSTUME_ART_PORTRAIT, TGG_COSTUME_ART_STOCK, TGG_COSTUME_ART_COUNT };
typedef struct tgg_mods_costume {
    char id[65];       /* the mod's own id for it */
    char fighter[132]; /* "melee/fox", or "<mod id>/<fighter id>" */
    char file[96];     /* in the mod's assets/ */
    char name[64];
    int like;          /* -1 until read */
    /* PNG files in the mod's assets/, by TGG_COSTUME_ART_*; "" keeps the like costume's */
    char art[TGG_COSTUME_ART_COUNT][96];
} tgg_mods_costume;
/* The costumes the mod's manifest adds, in its order */
int tgg_mods_costumes(int mod, const tgg_mods_costume** costumes);
/* A stage in a mod's manifest "content": a copy of its base's with its own
 * file, art and music; a TGG_STAGE record of the same id gives it code */
enum { TGG_STAGE_ART_ICON, TGG_STAGE_ART_NAME, TGG_STAGE_ART_COUNT };
typedef struct tgg_mods_stage {
    char id[65];    /* the mod's own id for it */
    char name[64];
    char base[132]; /* "melee/final-destination", or "<mod id>/<stage id>" */
    char file[96];  /* in the mod's assets/, or "" for the base's */
    /* PNG files in the mod's assets/, by TGG_STAGE_ART_*; "" keeps the base's */
    char art[TGG_STAGE_ART_COUNT][96];
    /* Its music and the alternate track: "melee/<song>" or a file in assets/; "" keeps the base's */
    char music[2][96];
    int random;     /* in the random pool */
} tgg_mods_stage;
/* The stages the mod's manifest adds, in its order */
int tgg_mods_stages(int mod, const tgg_mods_stage** stages);
/* Whether the mod declares a dependency on the mod `id` */
int tgg_mods_depends_on(int mod, const char* id);

/* Settings (tgg/settings.h): fills every accepted mod's setting variables
 * from their defaults, then `path` (settings.json), then TGG_SET. Before
 * tgg_mods_init. */
void tgg_mods_settings_load(const char* path);
/* Every setting, in load order: its mod, key and description */
typedef struct tgg_setting tgg_setting;
int tgg_mods_settings_count(void);
const tgg_setting* tgg_mods_setting(int i, int* mod, const char** key);
/* Setting i's variable changed: checked, saved to the file, and the mod-set
 * id made again when the mod counts. Refused in a match (-1), and the
 * variable goes back to its saved value. */
int tgg_mods_setting_changed(int i);

/* Set while the port re-runs frames; tgg_resim() returns it. */
void tgg_mods_set_resim(bool resim);

/* The synctest's per-mod check. Before tgg_mods_load, allow_skip makes every
 * hook skippable (a hook that only replaces then goes through the dispatcher
 * instead of a direct jump). After, set_skip names a mod, by index, whose
 * hooks and event handlers aren't called until it is set to -1; a skipped
 * replacement calls the original. */
void tgg_mods_allow_skip(bool allow);
void tgg_mods_set_skip(int mod);

/* Offline mods (manifest "class": "offline") switch off while a netplay
 * session is on (the host calls this when one starts and ends); whether mod
 * `mod`'s hooks, events, screens and menu entries are off now */
void tgg_mods_set_online(bool online);
bool tgg_mods_is_off(int mod);

/* Script mods (src/script.h): the host calls these at the start of each
 * logic frame, before anything reads the state regions (a save, a snapshot,
 * a checksum), and after a restore; stats once at exit (TGG_SCRIPT_STATS) */
void tgg_scripts_frame(void);
void tgg_scripts_flush(void);
void tgg_scripts_restored(void);
void tgg_scripts_stats(void);
/* Hot reload, for tgg mod dev: TGG_SCRIPT_DEV=<mod id> watches that script
 * mod's files. Called once per shown frame, before the frame event: a changed
 * view.luau runs in a fresh state from now, a changed sim.luau from the next
 * logic frame with its state carried over. A gameplay script waits while
 * `netplay` is on; during a replay its reload is logged. A file that doesn't
 * load leaves the old code running, and tgg_scripts_dev_error says why. */
void tgg_scripts_dev_frame(bool netplay, bool replay);
const char* tgg_scripts_dev_error(void);
/* Each gameplay script's state as a hash, for the games in a session to compare
 * between matches: up to cap of them, their mods in mods. How many. */
int tgg_scripts_shared_hashes(int* mods, uint32_t* hashes, int cap);
/* A port function scripts get by its name in the list
 * (src/script_list.inc), such as "random" */
typedef struct lua_State lua_State;
void tgg_script_bind(const char* name, int (*fn)(lua_State* L));

#endif
