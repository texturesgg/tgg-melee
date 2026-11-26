/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The viewer's own input, for presentation code: the controllers and the
 * keyboard as the person at this machine holds them, whatever a match is
 * playing (a replay's inputs, a remote player's).
 *
 *     static void on_frame(void)
 *     {
 *         const uint32_t menu = tgg_menu_input();
 *         if (menu & TGG_MENU_DOWN) {
 *             selected++;
 *         }
 *         if (tgg_key_pressed(TGG_KEY_SPACE)) {
 *             tgg_pause(!tgg_paused());
 *         }
 *     }
 *     TGG_ON(frame, on_frame);
 *
 * It is read once per displayed frame, before the frame event, so it works
 * while the game is paused (tgg_pause) and in every scene. Read it only from
 * presentation code: the frame event, hud_draw, a screen's functions
 * (tgg/screen.h). Simulation code reads HSD_PadGameStatus, which is what the
 * frame runs on and what rolls back; the viewer's input is not, and anything
 * it decides must not reach the simulation. In simulation code these read as
 * nothing, and the log says so once.
 *
 * Docs: https://textures.gg/docs/mods/latest/guides/screens#reading-input
 */
#ifndef TGG_INPUT_H
#define TGG_INPUT_H

#include "tgg/mod.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** A controller's buttons, as PADStatus has them (dolphin/pad.h). */
enum {
    TGG_BUTTON_LEFT = 0x0001,
    TGG_BUTTON_RIGHT = 0x0002,
    TGG_BUTTON_DOWN = 0x0004,
    TGG_BUTTON_UP = 0x0008,
    TGG_BUTTON_Z = 0x0010,
    TGG_BUTTON_R = 0x0020,
    TGG_BUTTON_L = 0x0040,
    TGG_BUTTON_A = 0x0100,
    TGG_BUTTON_B = 0x0200,
    TGG_BUTTON_X = 0x0400,
    TGG_BUTTON_Y = 0x0800,
    TGG_BUTTON_START = 0x1000,
};

/** One of the viewer's controllers this displayed frame. */
typedef struct tgg_controller_state {
    /** Nonzero when a controller is plugged into the port. */
    int connected;
    /** TGG_BUTTON_* held now, went down since the last displayed frame, and
     * came up since then. */
    uint32_t held, pressed, released;
    /** The control stick and C-stick, -1 to 1 on each axis, up positive. */
    float stick_x, stick_y, cstick_x, cstick_y;
    /** The analog triggers, 0 to 1. */
    float trigger_l, trigger_r;
    /** Room for what later versions add. The port zeroes it. */
    uint32_t reserved[8];
} tgg_controller_state;

/**
 * Port `port`'s controller (0 is port 1) this displayed frame. Returns its
 * `connected`; a port with nothing plugged in reads as all zeros.
 */
int tgg_input_controller(int port, tgg_controller_state* out);

/** What a menu acts on, as tgg_menu_input reports it. */
enum {
    TGG_MENU_UP = 0x0001,
    TGG_MENU_DOWN = 0x0002,
    TGG_MENU_LEFT = 0x0004,
    TGG_MENU_RIGHT = 0x0008,
    /** A, or Enter */
    TGG_MENU_ACCEPT = 0x0010,
    /** B, or Escape or Backspace */
    TGG_MENU_BACK = 0x0020,
    /** X, Y, Z and the L and R buttons: a menu's other actions */
    TGG_MENU_X = 0x0040,
    TGG_MENU_Y = 0x0080,
    TGG_MENU_Z = 0x0100,
    TGG_MENU_L = 0x0200,
    TGG_MENU_R = 0x0400,
    /** Start, or the space bar */
    TGG_MENU_START = 0x0800,
};

/**
 * This displayed frame's menu input from every controller and the keyboard
 * together, as TGG_MENU_* bits. A button counts on the frame it goes down. A
 * direction (the control stick, the D-pad, the arrow keys) counts when it
 * goes down and then repeats while it is held, at the game's own menu pace,
 * so a list scrolls the way the game's menus do.
 * See https://textures.gg/docs/mods/latest/guides/screens#menu-navigation
 */
uint32_t tgg_menu_input(void);

/** Keys, by their USB HID usage ids (as SDL's scancodes number them): where
 * the key is, whatever the keyboard layout prints on it. */
enum {
    TGG_KEY_A = 4, /* through TGG_KEY_A + 25 for Z */
    TGG_KEY_1 = 30, /* through TGG_KEY_1 + 8 for 9 */
    TGG_KEY_0 = 39,
    TGG_KEY_RETURN = 40,
    TGG_KEY_ESCAPE = 41,
    TGG_KEY_BACKSPACE = 42,
    TGG_KEY_TAB = 43,
    TGG_KEY_SPACE = 44,
    TGG_KEY_MINUS = 45,
    TGG_KEY_EQUALS = 46,
    TGG_KEY_COMMA = 54,
    TGG_KEY_PERIOD = 55,
    TGG_KEY_SLASH = 56,
    TGG_KEY_F1 = 58, /* through TGG_KEY_F1 + 11 for F12 */
    TGG_KEY_HOME = 74,
    TGG_KEY_PAGEUP = 75,
    TGG_KEY_DELETE = 76,
    TGG_KEY_END = 77,
    TGG_KEY_PAGEDOWN = 78,
    TGG_KEY_RIGHT = 79,
    TGG_KEY_LEFT = 80,
    TGG_KEY_DOWN = 81,
    TGG_KEY_UP = 82,
    TGG_KEY_LCTRL = 224,
    TGG_KEY_LSHIFT = 225,
    TGG_KEY_LALT = 226,
    TGG_KEY_RCTRL = 228,
    TGG_KEY_RSHIFT = 229,
    TGG_KEY_RALT = 230,
};

/** Nonzero while `key` is held, when the game's window has the keyboard. */
int tgg_key_down(int key);

/** Nonzero when `key` went down since the last displayed frame. */
int tgg_key_pressed(int key);

#ifdef __cplusplus
}
#endif

#endif
