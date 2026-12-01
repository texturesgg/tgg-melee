/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The viewer's own input (tgg/input.h): the controllers and the keyboard,
 * read once per displayed frame before the frame event.
 *
 * The controllers come from PADRead, the same reports the game's poll reads
 * (with TGG_INPUT_SCRIPT's virtual controllers), taken here a second time
 * for presentation code, so what a match plays on (a replay, a remote
 * player) never shows here. The keyboard is SDL's state, which the host
 * pumps every frame. Neither touches the game's memory.
 */
#include <dolphin/pad.h>
#include <dolphin/vi.h>
#include <sysdolphin/baselib/controller.h>

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_scancode.h>

#include <stdio.h>
#include <string.h>

#include "host.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/input.h"

#define KEYS 256

static struct {
    tgg_controller_state pad[4];
    u8 key[KEYS], key_before[KEYS];
    uint32_t menu;
    /* Each direction's repeat countdown, from when it went down */
    int repeat[4];
    uint32_t dirs_before;
} in;


int host_in_logic_frame;

/* Simulation code gets nothing, and the log says why once */
static int in_simulation(void)
{
    static int warned;
    if (!host_in_logic_frame) {
        return 0;
    }
    if (!warned) {
        warned = 1;
        fprintf(stderr, "input: tgg/input.h was read in simulation code, where it reads as nothing "
                        "(see https://textures.gg/docs/mods/latest/guides/screens#reading-input)\n");
    }
    return 1;
}
static float axis(s8 v, float scale)
{
    float f = (float) v / scale;
    return f > 1 ? 1 : f < -1 ? -1 : f;
}

/* The menu directions held on any controller or key */
static uint32_t directions(void)
{
    uint32_t d = 0;
    for (int p = 0; p < 4; p++) {
        const tgg_controller_state* pad = &in.pad[p];
        if (!pad->connected) {
            continue;
        }
        if ((pad->held & TGG_BUTTON_UP) || pad->stick_y > 0.5f) {
            d |= TGG_MENU_UP;
        }
        if ((pad->held & TGG_BUTTON_DOWN) || pad->stick_y < -0.5f) {
            d |= TGG_MENU_DOWN;
        }
        if ((pad->held & TGG_BUTTON_LEFT) || pad->stick_x < -0.5f) {
            d |= TGG_MENU_LEFT;
        }
        if ((pad->held & TGG_BUTTON_RIGHT) || pad->stick_x > 0.5f) {
            d |= TGG_MENU_RIGHT;
        }
    }
    d |= in.key[TGG_KEY_UP] ? TGG_MENU_UP : 0;
    d |= in.key[TGG_KEY_DOWN] ? TGG_MENU_DOWN : 0;
    d |= in.key[TGG_KEY_LEFT] ? TGG_MENU_LEFT : 0;
    d |= in.key[TGG_KEY_RIGHT] ? TGG_MENU_RIGHT : 0;
    return d;
}

void host_viewer_input_update(void)
{
    PADStatus raw[PAD_CHANMAX];
    memset(raw, 0, sizeof raw);
    PADRead(raw);
    for (int p = 0; p < 4; p++) {
        tgg_controller_state* pad = &in.pad[p];
        const uint32_t before = pad->held;
        if (raw[p].err != PAD_ERR_NONE) {
            memset(pad, 0, sizeof *pad);
            pad->released = before;
            continue;
        }
        pad->connected = 1;
        pad->held = raw[p].button & 0x1F7F;
        pad->pressed = pad->held & ~before;
        pad->released = before & ~pad->held;
        pad->stick_x = axis(raw[p].stickX, 80.0f);
        pad->stick_y = axis(raw[p].stickY, 80.0f);
        pad->cstick_x = axis(raw[p].substickX, 80.0f);
        pad->cstick_y = axis(raw[p].substickY, 80.0f);
        pad->trigger_l = raw[p].triggerLeft / 140.0f > 1 ? 1 : raw[p].triggerLeft / 140.0f;
        pad->trigger_r = raw[p].triggerRight / 140.0f > 1 ? 1 : raw[p].triggerRight / 140.0f;
    }

    memcpy(in.key_before, in.key, sizeof in.key);
    int n = 0;
    const bool* keys = SDL_GetKeyboardState(&n);
    for (int k = 0; k < KEYS; k++) {
        in.key[k] = keys != NULL && k < n && keys[k];
    }

    const bool alt_held = in.key[SDL_SCANCODE_LALT] || in.key[SDL_SCANCODE_RALT];
    const bool f11_pressed = in.key[SDL_SCANCODE_F11] && !in.key_before[SDL_SCANCODE_F11];
    const bool return_pressed = in.key[TGG_KEY_RETURN] && !in.key_before[TGG_KEY_RETURN];
    const bool kp_enter_pressed =
        in.key[SDL_SCANCODE_KP_ENTER] && !in.key_before[SDL_SCANCODE_KP_ENTER];
    if (!host_headless() && (f11_pressed || (alt_held && (return_pressed || kp_enter_pressed)))) {
        host_prefs_set_fullscreen(!VIGetWindowFullscreen());
    }

    /* Buttons on the frame they go down; directions then repeat at the
     * game's menu pace (HSD_PadLibData's repeat start and interval) */
    uint32_t menu = 0;
    static const struct {
        uint32_t button, bit;
    } map[] = {
        { TGG_BUTTON_A, TGG_MENU_ACCEPT }, { TGG_BUTTON_B, TGG_MENU_BACK },
        { TGG_BUTTON_X, TGG_MENU_X },      { TGG_BUTTON_Y, TGG_MENU_Y },
        { TGG_BUTTON_Z, TGG_MENU_Z },      { TGG_BUTTON_L, TGG_MENU_L },
        { TGG_BUTTON_R, TGG_MENU_R },      { TGG_BUTTON_START, TGG_MENU_START },
    };
    for (int p = 0; p < 4; p++) {
        for (size_t i = 0; i < sizeof map / sizeof *map; i++) {
            if (in.pad[p].pressed & map[i].button) {
                menu |= map[i].bit;
            }
        }
    }
    menu |= (!alt_held && tgg_key_pressed(TGG_KEY_RETURN)) ? TGG_MENU_ACCEPT : 0;
    menu |= tgg_key_pressed(TGG_KEY_ESCAPE) || tgg_key_pressed(TGG_KEY_BACKSPACE) ? TGG_MENU_BACK
                                                                                   : 0;
    menu |= tgg_key_pressed(TGG_KEY_SPACE) ? TGG_MENU_START : 0;

    const int start = HSD_PadLibData.repeat_start > 0 ? HSD_PadLibData.repeat_start : 20;
    const int every = HSD_PadLibData.repeat_interval > 0 ? HSD_PadLibData.repeat_interval : 6;
    const uint32_t dirs = directions();
    for (int i = 0; i < 4; i++) {
        const uint32_t bit = 1u << i;
        if (!(dirs & bit)) {
            in.repeat[i] = 0;
        } else if (!(in.dirs_before & bit)) {
            menu |= bit;
            in.repeat[i] = start;
        } else if (--in.repeat[i] <= 0) {
            menu |= bit;
            in.repeat[i] = every;
        }
    }
    in.dirs_before = dirs;
    in.menu = menu;
}

int tgg_input_controller(int port, tgg_controller_state* out)
{
    if (port < 0 || port > 3 || in_simulation()) {
        memset(out, 0, sizeof *out);
        return 0;
    }
    *out = in.pad[port];
    return out->connected;
}

uint32_t tgg_menu_input(void)
{
    return in_simulation() ? 0 : in.menu;
}

int tgg_key_down(int key)
{
    return !in_simulation() && key >= 0 && key < KEYS && in.key[key];
}

int tgg_key_pressed(int key)
{
    return !in_simulation() && key >= 0 && key < KEYS && in.key[key] && !in.key_before[key];
}
