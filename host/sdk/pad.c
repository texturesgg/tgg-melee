/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Dolphin PAD and SI on SDL3 gamepads.
 *
 * Supports GameCube USB adapters (SDL3 HIDAPI native driver), NSO GameCube
 * controllers, Xbox/PlayStation/Switch controllers, hotplug via SDL events,
 * GameCube rumble brake semantics, and virtual controller overrides for
 * TGG_INPUT_SCRIPT.
 */
#include <dolphin/pad.h>
#include <dolphin/si.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_power.h>
#include <SDL3/SDL_properties.h>

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "host.h"
#include "sdk/sdk.h"

#define GC_ADAPTER_VID 0x057Eu
#define GC_ADAPTER_PID 0x0337u
#define NSO_GC_PID     0x2073u
#define APPLE_VID      0x05ACu
#define APPLE_REMOTE_PID 0x0003u

/* Emulated digital trigger threshold for non-GameCube controllers (~95% pull,
 * preserving lightshield across analog travel and clicking at full press). */
#define TRIGGER_DIGITAL_THRESHOLD 31151

#define DEFAULT_RUMBLE_INTENSITY 32768u

typedef struct PadSlot {
    SDL_Gamepad* gamepad;
    SDL_JoystickID id;
    uint16_t vid;
    uint16_t pid;
    SDL_GamepadType type;
    bool is_gc_adapter;
    bool is_nso_gc;
    bool has_rumble;
    bool has_virtual;
    PADStatus virtual_status;
} PadSlot;

static PadSlot g_slots[PAD_CHANMAX];
static bool g_sdl_pad_initialized;

static int find_slot_by_id(SDL_JoystickID id)
{
    for (int i = 0; i < PAD_CHANMAX; i++) {
        if (g_slots[i].gamepad != NULL && g_slots[i].id == id) {
            return i;
        }
    }
    return -1;
}

static void add_gamepad(SDL_JoystickID id)
{
    if (id == 0 || find_slot_by_id(id) >= 0) {
        return;
    }
    SDL_Gamepad* gp = SDL_OpenGamepad(id);
    if (gp == NULL) {
        return;
    }
    const uint16_t vid = SDL_GetGamepadVendor(gp);
    const uint16_t pid = SDL_GetGamepadProduct(gp);
    if (vid == APPLE_VID && pid == APPLE_REMOTE_PID) {
        SDL_CloseGamepad(gp);
        return;
    }

    int slot = -1;
    const int preferred = SDL_GetGamepadPlayerIndex(gp);
    if (preferred >= 0 && preferred < PAD_CHANMAX && g_slots[preferred].gamepad == NULL) {
        slot = preferred;
    } else {
        for (int i = 0; i < PAD_CHANMAX; i++) {
            if (g_slots[i].gamepad == NULL) {
                slot = i;
                break;
            }
        }
    }
    if (slot < 0) {
        SDL_CloseGamepad(gp);
        return;
    }

    const SDL_PropertiesID props = SDL_GetGamepadProperties(gp);
    g_slots[slot].gamepad = gp;
    g_slots[slot].id = id;
    g_slots[slot].vid = vid;
    g_slots[slot].pid = pid;
    g_slots[slot].type = SDL_GetGamepadType(gp);
    g_slots[slot].is_gc_adapter = (vid == GC_ADAPTER_VID && pid == GC_ADAPTER_PID);
    g_slots[slot].is_nso_gc = (g_slots[slot].type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO &&
                               pid == NSO_GC_PID);
    g_slots[slot].has_rumble =
        SDL_GetBooleanProperty(props, SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, true);
    SDL_SetGamepadPlayerIndex(gp, slot);
}

static void remove_gamepad(SDL_JoystickID id)
{
    const int slot = find_slot_by_id(id);
    if (slot < 0) {
        return;
    }
    SDL_CloseGamepad(g_slots[slot].gamepad);
    g_slots[slot].gamepad = NULL;
    g_slots[slot].id = 0;
    g_slots[slot].vid = 0;
    g_slots[slot].pid = 0;
    g_slots[slot].type = SDL_GAMEPAD_TYPE_UNKNOWN;
    g_slots[slot].is_gc_adapter = false;
    g_slots[slot].is_nso_gc = false;
    g_slots[slot].has_rumble = false;
}

void host_pad_init(bool headless)
{
    if (headless || g_sdl_pad_initialized) {
        return;
    }
    if (!SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "tgg-melee: failed to initialize SDL gamepad subsystem: %s\n",
                SDL_GetError());
        return;
    }
    g_sdl_pad_initialized = true;

    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (ids != NULL) {
        for (int i = 0; i < count; i++) {
            add_gamepad(ids[i]);
        }
        SDL_free(ids);
    }
}

void host_pad_event(const void* sdl_event)
{
    const SDL_Event* ev = (const SDL_Event*) sdl_event;
    if (ev == NULL) {
        return;
    }
    if (ev->type == SDL_EVENT_GAMEPAD_ADDED) {
        add_gamepad(ev->gdevice.which);
    } else if (ev->type == SDL_EVENT_GAMEPAD_REMOVED) {
        remove_gamepad(ev->gdevice.which);
    }
}

void host_pad_shutdown(void)
{
    for (int i = 0; i < PAD_CHANMAX; i++) {
        if (g_slots[i].gamepad != NULL) {
            if (g_slots[i].has_rumble) {
                SDL_RumbleGamepad(g_slots[i].gamepad, 0, 0, 0);
            }
            SDL_CloseGamepad(g_slots[i].gamepad);
            g_slots[i].gamepad = NULL;
            g_slots[i].id = 0;
        }
    }
    if (g_sdl_pad_initialized) {
        SDL_QuitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
        g_sdl_pad_initialized = false;
    }
}

static s8 scale_stick(Sint16 raw, bool invert)
{
    float norm = (float) raw / 32767.0f;
    if (invert) {
        norm = -norm;
    }
    long v = lroundf(norm * 127.0f);
    if (v < -127) {
        v = -127;
    } else if (v > 127) {
        v = 127;
    }
    return (s8) v;
}

static u8 scale_trigger(Sint16 raw)
{
    if (raw <= 0) {
        return 0;
    }
    long v = lroundf(((float) raw / 32767.0f) * 255.0f);
    if (v < 0) {
        v = 0;
    } else if (v > 255) {
        v = 255;
    }
    return (u8) v;
}

typedef struct ButtonMap {
    SDL_GamepadButton sdl;
    u16 gc;
} ButtonMap;

static const ButtonMap k_map_standard[] = {
    { SDL_GAMEPAD_BUTTON_SOUTH,          PAD_BUTTON_A },
    { SDL_GAMEPAD_BUTTON_EAST,           PAD_BUTTON_B },
    { SDL_GAMEPAD_BUTTON_WEST,           PAD_BUTTON_X },
    { SDL_GAMEPAD_BUTTON_NORTH,          PAD_BUTTON_Y },
    { SDL_GAMEPAD_BUTTON_START,          PAD_BUTTON_START },
    { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_TRIGGER_Z },
    { SDL_GAMEPAD_BUTTON_DPAD_UP,        PAD_BUTTON_UP },
    { SDL_GAMEPAD_BUTTON_DPAD_DOWN,      PAD_BUTTON_DOWN },
    { SDL_GAMEPAD_BUTTON_DPAD_LEFT,      PAD_BUTTON_LEFT },
    { SDL_GAMEPAD_BUTTON_DPAD_RIGHT,     PAD_BUTTON_RIGHT },
};

static const ButtonMap k_map_xbox[] = {
    { SDL_GAMEPAD_BUTTON_SOUTH,          PAD_BUTTON_A },
    { SDL_GAMEPAD_BUTTON_EAST,           PAD_BUTTON_X },
    { SDL_GAMEPAD_BUTTON_WEST,           PAD_BUTTON_B },
    { SDL_GAMEPAD_BUTTON_NORTH,          PAD_BUTTON_Y },
    { SDL_GAMEPAD_BUTTON_START,          PAD_BUTTON_START },
    { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_TRIGGER_Z },
    { SDL_GAMEPAD_BUTTON_DPAD_UP,        PAD_BUTTON_UP },
    { SDL_GAMEPAD_BUTTON_DPAD_DOWN,      PAD_BUTTON_DOWN },
    { SDL_GAMEPAD_BUTTON_DPAD_LEFT,      PAD_BUTTON_LEFT },
    { SDL_GAMEPAD_BUTTON_DPAD_RIGHT,     PAD_BUTTON_RIGHT },
};

static const ButtonMap k_map_gamecube[] = {
    { SDL_GAMEPAD_BUTTON_SOUTH,          PAD_BUTTON_A },
    { SDL_GAMEPAD_BUTTON_EAST,           PAD_BUTTON_X },
    { SDL_GAMEPAD_BUTTON_WEST,           PAD_BUTTON_B },
    { SDL_GAMEPAD_BUTTON_NORTH,          PAD_BUTTON_Y },
    { SDL_GAMEPAD_BUTTON_START,          PAD_BUTTON_START },
    { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_TRIGGER_Z },
    { SDL_GAMEPAD_BUTTON_MISC3,          PAD_TRIGGER_L },
    { SDL_GAMEPAD_BUTTON_MISC4,          PAD_TRIGGER_R },
    { SDL_GAMEPAD_BUTTON_DPAD_UP,        PAD_BUTTON_UP },
    { SDL_GAMEPAD_BUTTON_DPAD_DOWN,      PAD_BUTTON_DOWN },
    { SDL_GAMEPAD_BUTTON_DPAD_LEFT,      PAD_BUTTON_LEFT },
    { SDL_GAMEPAD_BUTTON_DPAD_RIGHT,     PAD_BUTTON_RIGHT },
};

static const ButtonMap k_map_nso_gamecube[] = {
    { SDL_GAMEPAD_BUTTON_SOUTH,          PAD_BUTTON_A },
    { SDL_GAMEPAD_BUTTON_EAST,           PAD_BUTTON_X },
    { SDL_GAMEPAD_BUTTON_WEST,           PAD_BUTTON_B },
    { SDL_GAMEPAD_BUTTON_NORTH,          PAD_BUTTON_Y },
    { SDL_GAMEPAD_BUTTON_START,          PAD_BUTTON_START },
    { SDL_GAMEPAD_BUTTON_BACK,           PAD_TRIGGER_Z },
    { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,  PAD_TRIGGER_L },
    { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_TRIGGER_R },
    { SDL_GAMEPAD_BUTTON_DPAD_UP,        PAD_BUTTON_UP },
    { SDL_GAMEPAD_BUTTON_DPAD_DOWN,      PAD_BUTTON_DOWN },
    { SDL_GAMEPAD_BUTTON_DPAD_LEFT,      PAD_BUTTON_LEFT },
    { SDL_GAMEPAD_BUTTON_DPAD_RIGHT,     PAD_BUTTON_RIGHT },
};

static void read_gamepad_slot(const PadSlot* slot, PADStatus* out)
{
    SDL_Gamepad* gp = slot->gamepad;
    const ButtonMap* map = k_map_standard;
    size_t count = sizeof(k_map_standard) / sizeof(k_map_standard[0]);

    if (slot->is_gc_adapter || slot->type == SDL_GAMEPAD_TYPE_GAMECUBE) {
        map = k_map_gamecube;
        count = sizeof(k_map_gamecube) / sizeof(k_map_gamecube[0]);
    } else if (slot->is_nso_gc) {
        map = k_map_nso_gamecube;
        count = sizeof(k_map_nso_gamecube) / sizeof(k_map_nso_gamecube[0]);
    } else if (slot->type == SDL_GAMEPAD_TYPE_XBOX360 ||
               slot->type == SDL_GAMEPAD_TYPE_XBOXONE)
    {
        map = k_map_xbox;
        count = sizeof(k_map_xbox) / sizeof(k_map_xbox[0]);
    }

    u16 buttons = 0;
    for (size_t i = 0; i < count; i++) {
        if (SDL_GetGamepadButton(gp, map[i].sdl)) {
            buttons |= map[i].gc;
        }
    }

    const Sint16 lx = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTX);
    const Sint16 ly = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTY);
    const Sint16 rx = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHTX);
    const Sint16 ry = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHTY);
    const Sint16 lt = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    const Sint16 rt = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);

    const bool emulate_triggers = !(slot->is_gc_adapter || slot->is_nso_gc ||
                                    slot->type == SDL_GAMEPAD_TYPE_GAMECUBE);
    if (emulate_triggers) {
        if (lt >= TRIGGER_DIGITAL_THRESHOLD) {
            buttons |= PAD_TRIGGER_L;
        }
        if (rt >= TRIGGER_DIGITAL_THRESHOLD) {
            buttons |= PAD_TRIGGER_R;
        }
    }

    out->button = buttons;
    out->stickX = scale_stick(lx, false);
    out->stickY = scale_stick(ly, true);
    out->substickX = scale_stick(rx, false);
    out->substickY = scale_stick(ry, true);
    out->triggerLeft = scale_trigger(lt);
    out->triggerRight = scale_trigger(rt);
    if ((buttons & PAD_TRIGGER_L) != 0) {
        out->triggerLeft = 180;
    }
    if ((buttons & PAD_TRIGGER_R) != 0) {
        out->triggerRight = 180;
    }
    out->err = PAD_ERR_NONE;
}

/* ---- Public Dolphin PAD API --------------------------------------------- */

BOOL PADInit(void)
{
    return TRUE;
}

BOOL PADReset(u32 mask)
{
    (void) mask;
    return TRUE;
}

BOOL PADRecalibrate(u32 mask)
{
    (void) mask;
    return TRUE;
}

void PADSetSpec(u32 spec)
{
    (void) spec;
}

void PADSetAnalogMode(u32 mode)
{
    (void) mode;
}

void PADSetSamplingRate(u32 msec)
{
    (void) msec;
}

u32 PADRead(PADStatus* status)
{
    u32 rumble_support = 0;
    for (u32 i = 0; i < PAD_CHANMAX; i++) {
        memset(&status[i], 0, sizeof(PADStatus));
        if (g_slots[i].has_virtual) {
            status[i] = g_slots[i].virtual_status;
            status[i].err = PAD_ERR_NONE;
            continue;
        }
        if (g_slots[i].gamepad != NULL) {
            read_gamepad_slot(&g_slots[i], &status[i]);
            if (g_slots[i].has_rumble) {
                rumble_support |= (PAD_CHAN0_BIT >> i);
            }
            continue;
        }
        status[i].err = PAD_ERR_NO_CONTROLLER;
    }
    return rumble_support;
}

void PADSetVirtualStatus(u32 port, const PADStatus* status)
{
    if (port < PAD_CHANMAX && status != NULL) {
        g_slots[port].virtual_status = *status;
        g_slots[port].has_virtual = true;
    }
}

void PADClearVirtualStatus(u32 port)
{
    if (port < PAD_CHANMAX) {
        g_slots[port].has_virtual = false;
    }
}

void PADClearAllVirtualStatus(void)
{
    for (u32 i = 0; i < PAD_CHANMAX; i++) {
        g_slots[i].has_virtual = false;
    }
}

void PADControlMotor(u32 chan, u32 cmd)
{
    if (chan >= PAD_CHANMAX || g_slots[chan].gamepad == NULL || !g_slots[chan].has_rumble) {
        return;
    }
    SDL_Gamepad* gp = g_slots[chan].gamepad;
    if (g_slots[chan].is_gc_adapter) {
        if (cmd == PAD_MOTOR_STOP) {
            SDL_RumbleGamepad(gp, 0, 1, 0);
        } else if (cmd == PAD_MOTOR_RUMBLE) {
            SDL_RumbleGamepad(gp, 1, 1, 0);
        } else if (cmd == PAD_MOTOR_STOP_HARD) {
            SDL_RumbleGamepad(gp, 0, 0, 0);
        }
    } else {
        if (cmd == PAD_MOTOR_STOP) {
            SDL_RumbleGamepad(gp, 0, 0, 1);
        } else if (cmd == PAD_MOTOR_RUMBLE) {
            SDL_RumbleGamepad(gp, DEFAULT_RUMBLE_INTENSITY, DEFAULT_RUMBLE_INTENSITY, 0);
        } else if (cmd == PAD_MOTOR_STOP_HARD) {
            SDL_RumbleGamepad(gp, 0, 0, 0);
        }
    }
}

void PADControlAllMotors(const u32* cmdArr)
{
    if (cmdArr == NULL) {
        return;
    }
    for (u32 i = 0; i < PAD_CHANMAX; i++) {
        PADControlMotor(i, cmdArr[i]);
    }
}

/* ---- Clamping (exact Dolphin SDK clamp regions) ------------------------- */

typedef struct PadClampRegion {
    u8 minTrigger;
    u8 maxTrigger;
    s8 minStick;
    s8 maxStick;
    s8 xyStick;
    s8 minSubstick;
    s8 maxSubstick;
    s8 xySubstick;
    s8 radStick;
    s8 radSubstick;
} PadClampRegion;

static const PadClampRegion k_clamp = {
    30, 180,     /* triggers */
    15, 72, 40,  /* left stick */
    15, 59, 31,  /* right stick */
    56, 44,      /* circle radii */
};

static void clamp_trigger(u8* trigger, u8 min_v, u8 max_v)
{
    if (*trigger <= min_v) {
        *trigger = 0;
    } else {
        if (*trigger > max_v) {
            *trigger = max_v;
        }
        *trigger = (u8) (*trigger - min_v);
    }
}

static void clamp_circle(s8* px, s8* py, s8 radius, s8 min_v)
{
    int x = *px;
    int y = *py;

    if (-min_v < x && x < min_v) {
        x = 0;
    } else if (x > 0) {
        x -= min_v;
    } else {
        x += min_v;
    }

    if (-min_v < y && y < min_v) {
        y = 0;
    } else if (y > 0) {
        y -= min_v;
    } else {
        y += min_v;
    }

    const int sq = x * x + y * y;
    if ((int) radius * (int) radius < sq) {
        const int32_t len = (int32_t) sqrt((double) sq);
        x = x * radius / len;
        y = y * radius / len;
    }

    *px = (s8) x;
    *py = (s8) y;
}

static void clamp_stick(s8* px, s8* py, s8 max_v, s8 xy, s8 min_v)
{
    int32_t x = *px;
    int32_t y = *py;
    int32_t sign_x = 1;
    int32_t sign_y = 1;

    if (x < 0) {
        sign_x = -1;
        x = -x;
    }
    if (y < 0) {
        sign_y = -1;
        y = -y;
    }

    x = x <= min_v ? 0 : x - min_v;
    y = y <= min_v ? 0 : y - min_v;
    if (x == 0 && y == 0) {
        *px = 0;
        *py = 0;
        return;
    }

    x = x * max_v / (127 - min_v);
    y = y * max_v / (127 - min_v);

    if (xy * y <= xy * x) {
        const int32_t d = xy * x + (max_v - xy) * y;
        if (xy * max_v < d) {
            x = xy * max_v * x / d;
            y = xy * max_v * y / d;
        }
    } else {
        const int32_t d = xy * y + (max_v - xy) * x;
        if (xy * max_v < d) {
            x = xy * max_v * x / d;
            y = xy * max_v * y / d;
        }
    }

    *px = (s8) (sign_x * x);
    *py = (s8) (sign_y * y);
}

void PADClamp(PADStatus* status)
{
    for (u32 i = 0; i < PAD_CHANMAX; i++) {
        if (status[i].err != PAD_ERR_NONE) {
            continue;
        }
        clamp_stick(&status[i].stickX, &status[i].stickY,
                    k_clamp.maxStick, k_clamp.xyStick, k_clamp.minStick);
        clamp_stick(&status[i].substickX, &status[i].substickY,
                    k_clamp.maxSubstick, k_clamp.xySubstick, k_clamp.minSubstick);
        clamp_trigger(&status[i].triggerLeft, k_clamp.minTrigger, k_clamp.maxTrigger);
        clamp_trigger(&status[i].triggerRight, k_clamp.minTrigger, k_clamp.maxTrigger);
    }
}

void PADClampCircle(PADStatus* status)
{
    for (u32 i = 0; i < PAD_CHANMAX; i++) {
        if (status[i].err != PAD_ERR_NONE) {
            continue;
        }
        clamp_circle(&status[i].stickX, &status[i].stickY,
                     k_clamp.radStick, k_clamp.minStick);
        clamp_circle(&status[i].substickX, &status[i].substickY,
                     k_clamp.radSubstick, k_clamp.minSubstick);
        clamp_trigger(&status[i].triggerLeft, k_clamp.minTrigger, k_clamp.maxTrigger);
        clamp_trigger(&status[i].triggerRight, k_clamp.minTrigger, k_clamp.maxTrigger);
    }
}

/* ---- Public Dolphin SI API ---------------------------------------------- */

u32 SIProbe(s32 chan)
{
    if (chan < 0 || chan >= PAD_CHANMAX) {
        return SI_ERROR_NO_RESPONSE;
    }
    if (g_slots[chan].gamepad != NULL) {
        if (g_slots[chan].is_gc_adapter) {
            SDL_Joystick* joy = SDL_GetGamepadJoystick(g_slots[chan].gamepad);
            if (joy != NULL &&
                SDL_GetJoystickPowerInfo(joy, NULL) == SDL_POWERSTATE_UNKNOWN)
            {
                return SI_GC_WAVEBIRD;
            }
        }
        return SI_GC_CONTROLLER;
    }
    return g_slots[chan].has_virtual ? SI_GC_CONTROLLER : SI_ERROR_NO_RESPONSE;
}
