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
void* tgg_script_block(int mod, size_t* len);

/* The host's hooks: the start of each logic frame; before anything reads
 * the state regions (a save, a snapshot, a checksum); after a restore */
void tgg_scripts_frame(void);
void tgg_scripts_flush(void);
void tgg_scripts_restored(void);
/* TGG_SCRIPT_STATS=1: each script mod's costs, once */
void tgg_scripts_stats(void);

/* A function the port gives scripts by its name in the list
 * (script_list.inc), such as "random" */
typedef int (*tgg_script_fn)(lua_State* L);
void tgg_script_bind(const char* name, tgg_script_fn fn);

/* The event bridge (script_events.c): the running event's mod's handlers */
bool tgg_script_event_begin(const char* event);
void tgg_script_arg_number(double v);
void tgg_script_arg_bool(int v);
void tgg_script_arg_handle(const char* kind, int32_t v);
void tgg_script_arg_nil(void);
void tgg_script_event_end(void);
/* The bridge's function for `event`, or NULL */
const void* tgg_script_event_fn(const char* event);

/* The block a sim script's state lives in, between saves: registered like a
 * TGG_STATE variable, compared as its used bytes */
enum { TGG_SCRIPT_STATE_MAX = 64 * 1024 };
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
