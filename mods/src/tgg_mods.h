/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The mod loader, as the port's host drives it from main before the game
 * starts. Each folder of the mods directory is a mod named by its id, and the
 * modules built into the executable (tgg/builtin.h) are mods that come
 * first. The steps run in this order:
 *
 *   tgg_mods_scan      registers the built-in modules, then reads each
 *                      manifest and its library's records from the file,
 *                      without loading it, and refuses what can't load in
 *                      this build;
 *   (host)             converts each mod's files, refusing a mod whose
 *                      gameplay files don't convert (tgg_mods_refuse);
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
/* The mod's folder; NULL for a built-in module. */
const char* tgg_mods_path(int mod);
bool tgg_mods_builtin(int mod);
bool tgg_mods_refused(int mod);
void tgg_mods_refuse(int mod, const char* why);
/* The host found the mod changes play (it overrides a gameplay file), so
 * it counts as gameplay whatever its manifest says. */
void tgg_mods_mark_gameplay(int mod);

void tgg_mods_resolve(void);
/* The accepted mods in load order, as indices; valid after
 * tgg_mods_resolve, and shorter after tgg_mods_load if a library failed. */
int tgg_mods_order(const int** order);

void tgg_mods_load(void);

/* A gameplay file the overlay serves, for the mod-set id. */
void tgg_mods_add_gameplay_file(const char* disc_path, const uint8_t sha256[32]);

void tgg_mods_init(void);

/* 16 hex digits over the gameplay mods in load order (built-in modules
 * included, by id and version) and the gameplay files they serve; empty when
 * there are none. Valid after tgg_mods_init. */
const char* tgg_mods_set_id(void);

/* Variables accepted mods declared with TGG_STATE, which rollback saves
 * and restores with the game's memory. */
typedef struct tgg_state_region {
    const char* name; /* "mod-id:variable" */
    void* ptr;
    size_t len;
} tgg_state_region;
int tgg_mods_state(const tgg_state_region** regions);

/* Set while the port re-runs frames; tgg_resim() returns it. */
void tgg_mods_set_resim(bool resim);

#endif
