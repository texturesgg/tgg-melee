/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The game's own menus, changed by mods: an entry added to the main menu,
 * VS Mode, Data and the rest, or an entry the game has relabeled, hidden,
 * moved or made to do something else. Entries look and move like the game's:
 * a mod entry's label is drawn in the game's font on the game's panel.
 *
 *     static const tgg_menu_entry online = {
 *         .label = "Online",
 *         .description = "Play people over the internet.",
 *         .after = "main/vs",
 *         .screen = &connect_screen,
 *     };
 *     TGG_MENU_ADD("main/online", online);
 *
 *     static const tgg_menu_entry no_name_entry = { .hidden = 1 };
 *     TGG_MENU_CHANGE("vs/name", no_name_entry);
 *
 * Added entries stack: each mod's go where it says, in load order. Changing
 * an entry is one mod's: a mod that changes an entry another mod already
 * changes doesn't load, as with two replace hooks.
 *
 * The menus and their entries, by id:
 *
 *     main      main/1p  main/vs  main/trophies  main/options  main/data
 *     1p        1p/regular  1p/event  1p/stadium  1p/training
 *     vs        vs/melee  vs/tournament  vs/special  vs/rules  vs/name
 *     trophies  trophies/gallery  trophies/lottery  trophies/collection
 *     options   options/rumble  options/sound  options/screen  options/language
 *               options/erase
 *     data      data/snapshots  data/sound-test  data/records  data/special
 *               data/archives
 *
 * A mod's own submenu, a menu like VS Mode with only mods' entries, opens from
 * an entry whose `submenu` names it; its entries are "<name>/<entry>":
 *
 *     static const tgg_menu_entry online = { .label = "Online", .after = "main/vs",
 *                                            .submenu = "online" };
 *     TGG_MENU_ADD("main/online", online);
 *     static const tgg_menu_entry room = { .label = "Make a room", .action = make_room,
 *                                          .describe = room_line };
 *     TGG_MENU_ADD("online/make-room", room);
 *
 * A menu shows at most ten entries. With no mods, every menu is the game's.
 *
 * Docs: https://textures.gg/docs/mods/latest/reference/curated#tggmenuh
 */
#ifndef TGG_MENU_H
#define TGG_MENU_H

#include "tgg/mod.h"
#include "tgg/screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/** An entry a mod adds (TGG_MENU_ADD), or its change to one (TGG_MENU_CHANGE).
 * Every field may be 0: a change leaves what it doesn't set as it was. */
typedef struct tgg_menu_entry {
    /** The label, in the game's font. Up to about 16 characters fit. */
    const char* label;
    /** The line under the menu while the entry is selected. */
    const char* description;
    /** The entry it comes after, by id ("main/vs"). An added entry with none
     * goes last. */
    const char* after;
    /** Nonzero: not shown. */
    int hidden;
    /** What A does: opens this screen (tgg/screen.h) ... */
    const tgg_screen* screen;
    /** ... or calls this, from the menu (presentation code). */
    void (*action)(void);
    /** ... or opens the submenu with this name, made of the entries mods add to
     * it ("online/make-room"): a menu like VS Mode or Data, titled with this
     * entry's label. B goes back to this entry. */
    const char* submenu;
    /** The description, worked out each frame while the entry is selected: for
     * one that changes (a room's code, who's in). It wins over `description`. */
    const char* (*describe)(void);
    /** On an entry with a submenu: called when B leaves the submenu. */
    void (*leave)(void);
    /** The game's entry whose picture shows beside the menu while this one is
     * selected ("main/vs"); none: no picture. */
    const char* picture;
    /** Nonzero: playable online. While a netplay session is on, the host's
     * main menu offers VS Mode and the shared entries, and picking one opens
     * its screen on every game (a shared screen, tgg/session.h). */
    int shared;
    /** Nonzero: also on the host's main menu while a session is on, and opens
     * on the host's game only: a connect mod's own entry, to see or leave the
     * session. */
    int online;
    /** Room for what later versions add: leave it zero. */
    const void* reserved[4];
} tgg_menu_entry;

/** Adds entry `id` ("<menu>/<name>", a new name): `var` is a static const
 * tgg_menu_entry. */
#define TGG_MENU_ADD(id, var) TGG_RECORD_(TGG_KIND_CONTENT, "menu-add:" id, &(var))

/** From an entry's action in a submenu: goes back to the entry it opened from,
 * as B does (without calling `leave`). */
void tgg_menu_back(void);

/** From an entry's action in a submenu: opens the game's own Name Entry
 * keyboard, for up to four characters (a room code). `done` gets what was
 * typed, in ASCII, or NULL when the player backs out, on the next displayed
 * frame; the submenu is back on the entry. 0, or -1 outside a submenu. */
int tgg_menu_keyboard(void (*done)(const char* text));

/** The id of entry `i` (from 0) among the main menu's entries that play
 * online (`shared`, with a screen), in the menu's order: "main/first-to-3".
 * NULL past the last. For a mod that lists the modes there are to play
 * online, such as a match maker. */
const char* tgg_menu_shared(int i);

/** Entry `id`'s label, or NULL when there's no such entry. */
const char* tgg_menu_label(const char* id);

/** Picks the main menu's shared entry `id` as if the player had: opens its
 * screen, and on the host of a netplay session, on every game. From
 * presentation code. 0, or -1 when `id` isn't a shared entry with a screen
 * or the screen can't open. */
int tgg_menu_pick(const char* id);

/** Changes the game's entry `id` ("main/data"): its label, description,
 * place, whether it shows, or what A does. One mod per entry. */
#define TGG_MENU_CHANGE(id, var) TGG_RECORD_(TGG_KIND_CONTENT, "menu-change:" id, &(var))

#ifdef __cplusplus
}
#endif

#endif
