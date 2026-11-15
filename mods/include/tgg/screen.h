/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Screens: a menu of a mod's own, shown full screen over the game's menu
 * background, reached from the Mods page (Y on the main menu). From a screen
 * a mod can start a VS match, and the screen comes back when it ends.
 *
 *     static void browser_frame(void)
 *     {
 *         const uint32_t menu = tgg_menu_input();
 *         if (menu & TGG_MENU_BACK) {
 *             tgg_screen_close();
 *         }
 *     }
 *
 *     static void browser_draw(void)
 *     {
 *         tgg_draw_text(320, 40, 32, TGG_RGBA(255, 255, 255, 255), TGG_ALIGN_CENTER, "Replays");
 *     }
 *
 *     static const tgg_screen browser = {
 *         .title = "Replays",
 *         .frame = browser_frame,
 *         .draw = browser_draw,
 *     };
 *     TGG_SCREEN("browser", browser);
 *
 * A screen's functions are presentation code: they run once per displayed
 * frame while it is shown, read the viewer's input (tgg/input.h) and draw
 * (tgg/draw.h). The screen itself runs no game logic, so there's nothing in
 * it to roll back; a match it starts is an ordinary match.
 *
 * Docs: https://textures.gg/docs/mods/latest/screens
 */
#ifndef TGG_SCREEN_H
#define TGG_SCREEN_H

#include "tgg/match.h"
#include "tgg/mod.h"

#ifdef __cplusplus
extern "C" {
#endif

/** A screen: what TGG_SCREEN declares. Every function may be NULL. */
typedef struct tgg_screen {
    /** Its row on the Mods page; NULL keeps it off the page (a mod opens it
     * itself with tgg_screen_open). */
    const char* title;
    /** It is shown: opened, or back after a match it started. `from_match`
     * is nonzero for the second. */
    void (*enter)(int from_match);
    /** Each displayed frame while it is shown, before the frame event: read
     * input, decide. */
    void (*frame)(void);
    /** Each displayed frame while it is shown, in hud_draw, before the
     * hud_draw subscribers: draw the screen. */
    void (*draw)(void);
    /** It stops being shown: closed, or a match it started is starting. */
    void (*leave)(void);
    /** Nonzero: a shared screen. In a session its `frame` runs in lockstep on
     * every game, from every player's input (tgg_session_menu_input), so what
     * it decides is the same everywhere (tgg/session.h). Offline it runs as any
     * screen. */
    int shared;
} tgg_screen;

/**
 * Declares a screen: `id` is its id in the mod (a string, the characters of
 * a mod id), `var` a static const tgg_screen. The Mods page lists every
 * declared screen with a title, in load order.
 * See https://textures.gg/docs/mods/latest/screens
 */
#define TGG_SCREEN(id, var) TGG_RECORD_(TGG_KIND_CONTENT, "screen:" id, &(var))

/**
 * Shows `screen` (one a mod declared with TGG_SCREEN) in place of the current one: from
 * the main menu, the Mods page or another screen. The switch happens at the
 * end of the displayed frame. In a session, a shared screen the host opens
 * opens on every game, and the other games can't open one themselves.
 * Returns 0, or -1 when the game isn't on one of those (in a match, say) or
 * it's another game's to open, and nothing happens.
 */
int tgg_screen_open(const tgg_screen* screen);

/**
 * Leaves the shown screen for where the player came from: the Mods page for
 * a screen opened from it, else the main menu. Does nothing when no screen
 * is shown.
 */
void tgg_screen_close(void);

/** The screen shown now, or NULL (the Mods page is the port's own and reads
 * as NULL). */
const tgg_screen* tgg_screen_shown(void);

/**
 * Declared screen `index`, in load order, or NULL past the last. `id` (may
 * be NULL) gets its full id, "<mod id>/<screen id>", the same on every game
 * with the mod: a lobby lists the shared ones (tgg_screen.shared) to offer
 * them, and the games in a session open the one picked by its id.
 */
const tgg_screen* tgg_screen_at(int index, const char** id);

/**
 * From a screen: leaves it for a VS match set up as `match` says (as
 * tgg_boot_match takes one: rules, stage, players), loading its fighters and
 * stage as the character and stage selects would. After the match ends
 * (GAME!, a quit, or tgg_end_match) the screen is shown again, with no
 * results screen in between, and its `enter` gets from_match nonzero. The
 * port copies `match`. Returns 0, or -1 when no screen is shown.
 * See https://textures.gg/docs/mods/latest/screens#playing-a-match
 */
int tgg_screen_play_match(const tgg_match* match);

/** How tgg_choose_match chooses. */
typedef struct tgg_choose_how {
    /** The rules, and the picks the character select starts from; NULL for
     * VS mode's own (the saved rules and the last picks). */
    const tgg_match* start;
    /** The stage every match plays on, as a content id
     * ("melee/final-destination"), with no stage select; NULL for the players
     * to pick one on the stage select. */
    const char* stage;
} tgg_choose_how;

/**
 * From a screen: the players choose a match on the game's own character
 * select, then its stage select unless `how` fixes the stage, and the screen
 * comes back with `done` called once with what they chose (a match to play
 * with tgg_screen_play_match, or to read the fighters from), or NULL if they
 * backed out. In a session every game calls it from the shared screen: each
 * player picks on their own select, as online VS mode does, the host picks
 * the stage, and every game gets the same match. Returns 0, or -1 when no
 * screen is shown.
 * See https://textures.gg/docs/mods/latest/screens#choosing-a-match
 */
int tgg_choose_match(const tgg_choose_how* how, void (*done)(const tgg_match* match));

/**
 * Ends the match that's running, as if it had reached its end: the game
 * leaves it at the end of this displayed frame and goes on to what follows
 * (back to the screen that started it, or the results). Call it from
 * presentation code. Returns 0, or -1 when no match is running.
 */
int tgg_end_match(void);

/** The game's menu sounds, for tgg_menu_sound. */
enum {
    TGG_SOUND_BACK = 0,
    TGG_SOUND_ACCEPT = 1,
    TGG_SOUND_MOVE = 2,
    TGG_SOUND_ERROR = 3,
};

/**
 * Plays one of the game's menu sounds, as its own menus do: moving the
 * cursor, accepting, going back, or a choice that can't be made. Does
 * nothing while a match is running.
 */
void tgg_menu_sound(int sound);

#ifdef __cplusplus
}
#endif

#endif
