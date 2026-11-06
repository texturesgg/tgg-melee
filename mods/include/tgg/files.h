/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The player's files: listing a folder, and where Slippi keeps replays.
 *
 *     static void add(const tgg_dir_entry* e, void* user)
 *     {
 *         if (!e->is_dir && tgg_has_suffix(e->name, ".slp")) { ... }
 *     }
 *
 *     tgg_dir_list(folder, add, NULL);
 *
 * Paths are UTF-8 on every system, with '/' between folders ('\' works too
 * on Windows). Use these from presentation code: what a folder holds differs
 * from machine to machine, so it must never reach the simulation.
 *
 * Docs: https://textures.gg/docs/mods/latest/files
 */
#ifndef TGG_FILES_H
#define TGG_FILES_H

#include "tgg/mod.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One entry of a folder, as tgg_dir_list hands it over. */
typedef struct tgg_dir_entry {
    /** Its name in the folder, without the folder. */
    const char* name;
    /** Nonzero for a folder. */
    int is_dir;
    /** Its size in bytes (0 for a folder). */
    uint64_t size;
    /** When it was last changed, in seconds since 1970 (UTC). */
    int64_t mtime;
} tgg_dir_entry;

/**
 * Calls `fn` for each entry of the folder `path`, in no set order, skipping
 * "." and ".." and names starting with a dot. Returns the number of entries,
 * or -1 when the folder can't be read. `fn` may be NULL, to count them or
 * check that the folder can be read.
 */
int tgg_dir_list(const char* path, void (*fn)(const tgg_dir_entry* entry, void* user), void* user);

/** Nonzero when `name` ends with `suffix`, letter case aside (".slp"). */
int tgg_has_suffix(const char* name, const char* suffix);

/**
 * The folders Slippi saves replays in by default on this system, most
 * likely first: the Slippi folder in Documents on Windows and macOS, and
 * ~/Slippi then ~/Documents/Slippi on Linux. Writes up to `max` paths to
 * `out` (each valid for the rest of the run) and returns how many; a folder
 * that doesn't exist is still listed, so check it with tgg_dir_list.
 */
int tgg_slippi_folders(const char** out, int max);

/** The port's data folder (saves, settings.json, mods), without a trailing
 * '/'. */
const char* tgg_data_dir(void);

#ifdef __cplusplus
}
#endif

#endif
