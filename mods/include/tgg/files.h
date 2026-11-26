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
 * Docs: https://textures.gg/docs/mods/latest/native/files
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

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * The folders Slippi saves replays in by default on this system, most
 * likely first: the Slippi folder in Documents on Windows and macOS, and
 * ~/Slippi then ~/Documents/Slippi on Linux. Writes up to `max` paths to
 * `out` (each valid for the rest of the run) and returns how many; a folder
 * that doesn't exist is still listed, so check it with tgg_dir_list.
 */
int tgg_slippi_folders(const char** out, int max);
#endif

/** The port's data folder (saves, settings.json, mods), without a trailing
 * '/'. */
const char* tgg_data_dir(void);

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * Add the file at `host_path`, anywhere on this machine, to the game's disc
 * as a new file, and write its disc path to `out` (`cap` bytes; 64 is
 * enough): "/added/<16 hex digits>.dat", named by its contents, so
 * adding a file twice gives the same path. Archives convert as a mod's own
 * files do, with the same cache. `like` is the disc file it stands in for
 * ("PlFxOr.dat"), or NULL: a costume, stage, effect or HUD file is compared
 * with that one to find out whether it only changes looks
 * (tgg_file_looks_only). Only from TGG_INIT.
 * Returns 0, or -1 when the file can't be read or doesn't convert (the log
 * says why). Files added this way aren't part of the mod-set id: what they
 * change is decided where the game loads them (the costume_file event).
 * See https://textures.gg/docs/mods/latest/native/files#adding-files
 */
int tgg_files_add(const char* host_path, const char* like, char* out, int cap);
#endif

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * A costume to add on top of one of a fighter's own costumes. A match only
 * ever sees `like`, the fighter's own costume this one stands on, so players
 * with different costumes still play together. The file is checked against
 * that costume's (tgg_file_looks_only); one that changes more than looks loads
 * as the like costume while rollback is on.
 */
typedef struct tgg_costume {
    /** The mod's own id for it: 1 to 64 of a-z, 0-9, '.', '-' and '_'. */
    const char* id;
    /** "melee/fox", or an added fighter's "<mod id>/<fighter id>". */
    const char* fighter;
    /** The costume's file (a .dat), anywhere on this machine. */
    const char* file;
    /** The fighter's own costume it stands on: 0 for the first. */
    int like;
    /** The character select portrait and the stock icon, PNG files, or NULL
     * for the like costume's. */
    const char* portrait;
    const char* stock_icon;
} tgg_costume;

/**
 * Add a costume. The character select offers a fighter's own costumes, then
 * the costumes mods' manifests add, in load order, then these, in the order
 * added. Only from TGG_INIT. Returns 0, or -1 (the log says why).
 * See https://textures.gg/docs/mods/latest/native/files#adding-costumes
 */
#define tgg_costume_add(costume) tgg_costume_add_(&tgg_self_, (costume))
int tgg_costume_add_(const void* self, const tgg_costume* costume);

/**
 * Load the file at `host_path` in place of the disc's `disc_path`. For the
 * menus and the trophy gallery (`MnSlChr.usd`, `TyMario.dat`), which never
 * affect a match, always. For a stage, effect or HUD file (`GrNBa.dat`,
 * `EfCoData.dat`, `IfAll.usd`), wherever it can't change play: the file is
 * checked against the disc's (tgg_file_looks_only), and one that changes more
 * than looks loads as the disc's while rollback is on, and the log says so. A
 * later call or mod wins, as with `files/`. Only from TGG_INIT. Returns 0, or
 * -1 for another path or a file that can't be read or doesn't convert.
 * See https://textures.gg/docs/mods/latest/native/files#adding-files
 */
int tgg_files_replace(const char* disc_path, const char* host_path);

/**
 * Whether the disc file `disc_path` changes nothing but looks: 1 for the
 * disc's own files, menu and trophy files, costumes whose joint tree matches
 * the disc's, and stage, effect and HUD files from tgg_files_replace that
 * differ from the disc's only in models, textures and colors (see
 * files-and-assets#files-and-netplay in the docs); 0 for anything else the
 * game knows; -1 for a path it doesn't.
 */
int tgg_file_looks_only(const char* disc_path);
#endif

#ifdef __cplusplus
}
#endif

#endif
