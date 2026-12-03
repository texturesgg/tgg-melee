/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Script mods (docs/scripts.md): Luau files a mod ships in scripts/, run by
 * the port in a sandbox. script.cpp holds the runtime, script_list.cpp the
 * lister, script_events.c the event bridge; the loader (loader.c) opens and
 * loads them beside native mods.
 */
#ifndef TGG_MODS_SCRIPT_H
#define TGG_MODS_SCRIPT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct lua_State lua_State;

/* What opening a script mod found */
typedef struct tgg_script_opened {
    bool gameplay;      /* it uses something that changes a match */
    char why[160];      /* the first such use: "changes fighter_damage, sim.luau:2" */
    char refused[640];  /* why it can't load, or "" */
} tgg_script_opened;

/* Reads and lists mod `mod`'s scripts in `dir`/scripts: nothing runs yet */
void tgg_script_open(int mod, const char* id, const char* dir, tgg_script_opened* out);

/* Calls fn for each of its files (sim.luau, view.luau and what they
 * require), by name: what the mod-set id hashes */
void tgg_script_each_file(int mod, void (*fn)(const char* name, const void* data, size_t len, void* user),
                          void* user);

/* Makes its states and runs each file's top level: false with *why set if
 * it fails. */
bool tgg_script_start(int mod, char* why, size_t cap);

/* Subscribes its event handlers (events.c), and says where its state's block
 * is (NULL for a mod without sim.luau) */
void tgg_script_subscribe(int mod);
/* Runs its view.luau's tgg.on.init handlers: once, where a C mod's TGG_INIT runs, after
 * the settings are read (tgg_mods_init) */
void tgg_script_init(int mod);
void* tgg_script_block(int mod, size_t* len);

/* The host's hooks: the start of each logic frame; before anything reads
 * the state regions (a save, a snapshot, a checksum); after a restore */
void tgg_scripts_frame(void);
void tgg_scripts_flush(void);
void tgg_scripts_restored(void);
/* TGG_SCRIPT_STATS=1: each script mod's costs, once */
void tgg_scripts_stats(void);
/* The most safepoints its sim.luau took in one logic frame, said against the budget a
 * frame has (TGG_SCRIPT_SAFEPOINTS) into out, "" without a sim.luau. tgg-script run says it,
 * and with TGG_SCRIPT_DEV the port does as it grows. */
void tgg_script_budget(int mod, char* out, size_t len);
/* How many values tgg.on.posted has been given, and how many tgg.post made (tgg-script run) */
void tgg_script_posts(int mod, unsigned* given, unsigned* made);
/* Hot reload, for tgg mod dev: TGG_SCRIPT_DEV=<mod id> watches that script
 * mod's files. Called once per shown frame, before the frame event: a changed
 * view.luau runs in a fresh state from now, a changed sim.luau from the next
 * logic frame with its state carried over. A gameplay script waits while
 * `netplay` is on; during a replay its reload is logged. A file that doesn't
 * load leaves the old code running, and tgg_scripts_dev_error says why. */
void tgg_scripts_dev_frame(bool netplay, bool replay);
const char* tgg_scripts_dev_error(void);

/* A function the port gives scripts by its name in the list
 * (script_list.inc): "random", "stage.camera_left", a handle's read
 * "fighter.percent" or method "fighter:set_x" */
/* The loader's (loader.c): mod `mod`'s manifest setting `key`, false when it
 * has none. *kind is a TGG_SETTING_KIND_*; *value holds a yes or no, a whole
 * number or a choice's index, *text a text's value or a choice's text. */
bool tgg_mods_script_setting(int mod, const char* key, int* kind, int* value, const char** text);
/* The loader's: a screen or menu record ("screen:<id>", "menu-add:<menu>/<entry>",
 * "menu-change:<menu>/<entry>") a script mod makes while it loads, pointing at
 * `desc` (a tgg_screen or tgg_menu_entry), checked as a C mod's record is. NULL,
 * or why it can't. */
const char* tgg_mods_script_content(int mod, const char* symbol, const void* desc);

typedef int (*tgg_script_fn)(lua_State* L);
void tgg_script_bind(const char* name, tgg_script_fn fn);

/* The handles' kinds: the tag of the light userdata a handle is */
enum { TGG_SCRIPT_FIGHTER = 1, TGG_SCRIPT_PLAYER = 2, TGG_SCRIPT_ITEM = 3 };
/* A view's image (tgg/draw.h), the pointer itself: never in a sim state */
enum { TGG_SCRIPT_IMAGE = 4 };

/* For the port's adapters (host/script_api.cpp): the mod a state is, its id, and
 * whether its file is still loading. A function a view keeps by a key (a screen's
 * draw, a menu entry's action) is called later with tgg_script_view_call: with an
 * argument when has_arg (a boolean or a string, as arg_kind says), and its string
 * result copied to out when out isn't NULL. False when the view has no such
 * function or it faulted. A reload's view keeps its own under the same keys. */
int tgg_script_mod(lua_State* L);
const char* tgg_script_id(lua_State* L);
bool tgg_script_loading(lua_State* L);
/* Extends a view script's wall-clock budget by `elapsed_ns` so host C I/O
 * (first-time disc image loads, offline hotload conversion) isn't billed
 * against the script's 2 ms Luau CPU budget. */
void tgg_script_budget_extend(lua_State* L, int64_t elapsed_ns);
void tgg_script_keep(lua_State* L, const char* key, int idx);
void tgg_script_unkeep(lua_State* L, const char* key);
bool tgg_script_view_has_kept(int mod, const char* key);
void tgg_script_set_view_reload_hook(void (*fn)(int mod, const char* id));
enum { TGG_SCRIPT_ARG_NONE, TGG_SCRIPT_ARG_BOOL, TGG_SCRIPT_ARG_STRING };
bool tgg_script_view_call(int mod, const char* key, int arg_kind, int arg, const char* text, char* out, size_t cap);
/* Pushes one value made from `arg` (a match's table) */
typedef void (*tgg_script_pusher)(lua_State* L, const void* arg);
/* tgg_script_view_call with one argument `push` makes from `arg`, or nil when arg is NULL */
bool tgg_script_view_call_push(int mod, const char* key, tgg_script_pusher push, const void* arg);
/* Calls a view handoff callback kept under `key` with one pushed argument:
 * returns 0 if it returned true or nil, or -1 on false/error (writing `reason`). */
int tgg_script_view_call_handoff(int mod, const char* key, tgg_script_pusher push, const void* arg, char* reason,
                                 size_t reason_cap);
/* A screen tgg.screen.add made, as scripts hold it */
enum { TGG_SCRIPT_SCREEN = 5 };

/* Shared screens (sim.luau's tgg.screen.add): the function sim.luau keeps by `key`, run
 * as shared code, which tgg.session's calls need, under its own counted budget. As
 * tgg_script_view_call; false when there's none, the sim faulted, or it faults now. */
bool tgg_script_shared_call(int mod, const char* key, int arg_kind, int arg, tgg_script_pusher push,
                            const void* pushed);
/* The port's tgg_session_players: in a session, gameplay scripts' tick and tick_end
 * don't run outside a match */
void tgg_script_set_session(int (*players)(void));
/* The port's tgg_frame and tgg_frame_final, for tgg.post */
void tgg_script_set_frames(int (*frame)(void), int (*final)(void));
/* Whether `L` is a sim state, and whether shared code is running now */
bool tgg_script_is_sim(lua_State* L);
bool tgg_script_in_shared(void);
/* Where mod `mod`'s sim faulted ("sim.luau:31"), or NULL: now, outside a match, or
 * (in_match) in the match that last ended */
const char* tgg_script_faulted_at(int mod, bool in_match);
/* Clears both: a shared screen starts again clean */
void tgg_script_unfault(int mod);
/* Each gameplay script's state as a hash, for the games in a session to compare
 * between matches: up to cap of them, their mods in mods. How many. */
int tgg_scripts_shared_hashes(int* mods, uint32_t* hashes, int cap);

/* The generated bindings' one way of taking arguments and giving results
 * (script_bind.inc): each check raises a Luau error for a wrong argument */
int32_t tgg_script_check_handle(lua_State* L, int idx, int kind);
int tgg_script_check_int(lua_State* L, int idx, const char* name);
float tgg_script_check_float(lua_State* L, int idx, const char* name);
int tgg_script_check_bool(lua_State* L, int idx, const char* name);
const char* tgg_script_check_string(lua_State* L, int idx, const char* name);
/* A handle, nil for none (TGG_NO_FIGHTER...); a string, nil for NULL */
void tgg_script_push_handle(lua_State* L, int kind, int32_t v);
void tgg_script_push_string(lua_State* L, const char* s);

/* The event bridge (script_events.c): the running event's mod's handlers,
 * given its arguments in order. A struct argument is a table of its fields;
 * after the handlers, tgg_script_event_end says whether a tgg.change handler
 * ran, and tgg_script_changed gives the fields it may change, in order. */
bool tgg_script_event_begin(const char* event);
void tgg_script_arg_number(double v);
void tgg_script_arg_bool(int v);
void tgg_script_arg_handle(int kind, int32_t v);
void tgg_script_arg_nil(void);
/* A tgg_match, as the table the port's pusher makes (nil in tgg-script, which has none) */
void tgg_script_arg_match(const void* match);
void tgg_script_set_match_pusher(tgg_script_pusher push);
void tgg_script_arg_struct(const char* name);
/* kind: 0 float, 1 int, 2 bool, 3 fighter, 4 player, 5 item */
void tgg_script_field(const char* name, int kind, double v, int change);
void tgg_script_field_string(const char* name, const char* v, int change);
bool tgg_script_event_end(void);
double tgg_script_changed(int i);
/* The bridge's function for `event`, or NULL */
const void* tgg_script_event_fn(const char* event);

/* The block a sim script's state lives in, between saves: registered like a
 * TGG_STATE variable, compared as its used bytes */
enum { TGG_SCRIPT_STATE_MAX = 64 * 1024 };
/* Safepoints a sim script may take in one logic frame */
enum { TGG_SCRIPT_SAFEPOINTS = 5000 };
typedef struct tgg_script_block_t {
    uint32_t len;   /* bytes of data */
    uint8_t fault;  /* 0, or 1 faulted in a match, 2 outside one */
    uint8_t pad[3];
    uint32_t safepoints; /* the budget used this logic frame */
    uint8_t data[TGG_SCRIPT_STATE_MAX];
} tgg_script_block_t;

#ifdef __cplusplus
}
#endif

#endif
