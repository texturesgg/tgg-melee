/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * VI: SDL3 window lifecycle, event pumping, and NTSC retrace timing.
 * The game waits in HSD_VIWaitXFBFlush -> VIWaitForRetrace once per frame,
 * so that's the frame boundary: end the frame, pump SDL events, pace to the
 * NTSC field rate, run the retrace callbacks and alarms, start the next frame.
 */
#include <stdio.h>
#include <stdlib.h>

#include "host.h"
#include "platform.h"
#include "dvd/tgg_dvd.h"
#include <tgg/internal/emit.h>
#include <dolphin/dvd.h>
#include <dolphin/vi.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

/* NTSC fields: 60000/1001 Hz */
#define FIELD_NS 16683350ull

static SDL_Window* g_window;
static bool g_sdl_video_init;
static VIRetraceCallback pre_retrace;
static VIRetraceCallback post_retrace;
static u32 retrace_count;
static void* next_fb;
static void* current_fb;
static bool in_frame;
static u64 next_field_ns;

void host_sdl_init(bool headless, bool start_fullscreen)
{
    SDL_SetHint(SDL_HINT_SCREENSAVER_INHIBIT_ACTIVITY_NAME, "tgg-melee");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_GAMECUBE_RUMBLE_BRAKE, "1");
#if !defined(_WIN32) && !defined(__APPLE__)
    SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
#endif
    if (headless) {
        g_window = NULL;
        return;
    }
    if (!SDL_InitSubSystem(SDL_INIT_EVENTS | SDL_INIT_VIDEO)) {
        fprintf(stderr, "tgg-melee: failed to initialize SDL video: %s\n", SDL_GetError());
        exit(1);
    }
    g_sdl_video_init = true;
    SDL_DisableScreenSaver();

    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (start_fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN;
    }
    g_window = SDL_CreateWindow("tgg-melee", 1280, 960, flags);
    if (g_window == NULL) {
        fprintf(stderr, "tgg-melee: failed to create SDL window: %s\n", SDL_GetError());
        exit(1);
    }
    SDL_SetWindowMinimumSize(g_window, 640, 480);
    host_pad_init(false);
}

void host_sdl_shutdown(void)
{
    host_audio_shutdown();
    host_pad_shutdown();
    if (g_window != NULL) {
        SDL_DestroyWindow(g_window);
        g_window = NULL;
    }
    if (g_sdl_video_init) {
        SDL_EnableScreenSaver();
        SDL_QuitSubSystem(SDL_INIT_EVENTS | SDL_INIT_VIDEO);
        g_sdl_video_init = false;
    }
}

SDL_Window* host_window(void)
{
    return g_window;
}

void host_vi_begin(void)
{
    in_frame = true;
    tgg_gfx_begin_frame();
    next_field_ns = SDL_GetTicksNS() + FIELD_NS;
    host_frame_stats_begin();
}

void host_vi_begin_unshown(void)
{
    tgg_gfx_set_unshown(true);
}

void host_vi_flush_unshown(void)
{
    /* host_vi_begin_unshown() already suppresses GX/ui2d recording during the
     * unshown draw_fn(), so simply re-enable recording without resetting the
     * frame — resetting here would discard the previous displayed frame's
     * queued GXCopyDisp(clear=true) and leave EFB depth stale on the next
     * frame (causing 1-frame black/Z-culled flashes on catch-up & rollback). */
    tgg_gfx_set_unshown(false);
}

static void handle_events(void)
{
    if (host_exit_requested() || host_companion_quit_requested()) {
        host_quit();
        tgg_gfx_shutdown();
        host_sdl_shutdown();
        exit(0);
    }
    if (!g_sdl_video_init) {
        return;
    }
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_EVENT_QUIT:
            host_quit();
            tgg_gfx_shutdown();
            host_sdl_shutdown();
            exit(0);
        case SDL_EVENT_GAMEPAD_ADDED:
        case SDL_EVENT_GAMEPAD_REMOVED:
            host_pad_event(&event);
            break;
        default:
            break;
        }
    }
}

/* TGG_UNPACED=1 runs frames as fast as they go (off-screen checks; with
 * TGG_SYNC_DISC the game's clock follows the retrace count) */
int host_unpaced(void)
{
    static int unpaced = -1;
    if (unpaced < 0) {
        const char* env = getenv("TGG_UNPACED");
        unpaced = env != NULL && env[0] == '1';
    }
    return unpaced;
}

void VIWaitForRetrace(void)
{
    host_frame_stats_end(retrace_count);
    /* The viewer's input, then the shown screen, then the frame event: all
     * presentation, even when a logic frame waits for the display */
    const int in_logic = host_in_logic_frame;
    host_in_logic_frame = 0;
    host_viewer_input_update();
    host_screens_frame();
    host_scripts_present();
    tgg_emit_frame();
    host_companion_frame();
    host_in_logic_frame = in_logic;
    if (in_frame) {
        tgg_gfx_end_frame(true);
        in_frame = false;
    }
    handle_events();

    u64 now = SDL_GetTicksNS();
    if (host_unpaced()) {
        next_field_ns = now;
    } else if (now < next_field_ns) {
        SDL_DelayPrecise(next_field_ns - now);
        next_field_ns += FIELD_NS;
    } else if (now - next_field_ns > 2 * FIELD_NS) {
        /* Far behind (a stall): start the grid again rather than rushing */
        next_field_ns = now + FIELD_NS;
    } else {
        next_field_ns += FIELD_NS;
    }

    static int sync_disc = -1;
    if (sync_disc < 0) {
        const char* env = getenv("TGG_SYNC_DISC");
        sync_disc = env != NULL && env[0] == '1';
    }
    retrace_count++;
    host_input_script_frame(retrace_count);
    host_run_controls_frame(retrace_count);
    if (pre_retrace != NULL) {
        pre_retrace(retrace_count);
    }
    current_fb = next_fb;
    /* TGG_SYNC_DISC: wait for disc reads here, so they finish on the same
     * frame however busy the machine is and input scripts stay in step */
    if (sync_disc) {
        tgg_dvd_wait_idle();
        host_io_retrace();
    } else {
        host_run_alarms();
    }
    if (post_retrace != NULL) {
        post_retrace(retrace_count);
    }
    in_frame = true;
    tgg_gfx_begin_frame();
    host_frame_stats_begin();
}

u32 VIGetRetraceCount(void)
{
    return retrace_count;
}

u32 VIGetNextField(void)
{
    return retrace_count & 1;
}

u32 VIGetDTVStatus(void)
{
    return 0;
}

void* VIGetCurrentFrameBuffer(void)
{
    return current_fb;
}

void* VIGetNextFrameBuffer(void)
{
    return next_fb;
}

void VISetNextFrameBuffer(void* fb)
{
    next_fb = fb;
}

void VISetBlack(BOOL black)
{
    (void) black;
}

VIRetraceCallback VISetPreRetraceCallback(VIRetraceCallback cb)
{
    VIRetraceCallback old = pre_retrace;
    pre_retrace = cb;
    return old;
}

VIRetraceCallback VISetPostRetraceCallback(VIRetraceCallback cb)
{
    VIRetraceCallback old = post_retrace;
    post_retrace = cb;
    return old;
}

u16 VIPadFrameBufferWidth(u16 width)
{
    return (u16) ((width + 15) & ~15);
}

void VIInit(void) {}

void VIConfigure(const GXRenderModeObj* rm)
{
    (void) rm;
}

void VIConfigurePan(u16 xOrg, u16 yOrg, u16 width, u16 height)
{
    (void) xOrg;
    (void) yOrg;
    (void) width;
    (void) height;
}

void VIFlush(void) {}

u32 VIGetTvFormat(void)
{
    return 0;
}

void VISetWindowTitle(const char* title)
{
    if (g_window != NULL && title != NULL) {
        SDL_SetWindowTitle(g_window, title);
    }
}

void VISetWindowFullscreen(AURORA_BOOL fullscreen)
{
    if (g_window != NULL) {
        SDL_SetWindowFullscreen(g_window, fullscreen != 0);
    }
}

AURORA_BOOL VIGetWindowFullscreen(void)
{
    if (g_window == NULL) {
        return false;
    }
    return (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0;
}

void VISetWindowSize(uint32_t width, uint32_t height)
{
    if (g_window != NULL) {
        SDL_SetWindowSize(g_window, (int) width, (int) height);
    }
}

void VISetWindowPosition(uint32_t x, uint32_t y)
{
    if (g_window != NULL) {
        SDL_SetWindowPosition(g_window, (int) x, (int) y);
    }
}

void VICenterWindow(void)
{
    if (g_window != NULL) {
        SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
}

void VISetFrameBufferScale(float scale)
{
    (void) scale;
}
