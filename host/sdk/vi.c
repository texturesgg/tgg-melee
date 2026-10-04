/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * VI: retrace timing on top of aurora's frame loop. aurora owns the window
 * and framebuffer (VIInit, VIConfigure). The game waits in
 * HSD_VIWaitXFBFlush -> VIWaitForRetrace once per frame, so that's the
 * frame boundary: end the frame, handle window events, pace to the NTSC
 * field rate, run the retrace callbacks and alarms, start the next frame.
 */
#include <stdlib.h>

#include "host.h"
#include <aurora/aurora.h>
#include <aurora/event.h>
#include <dolphin/dvd.h>
#include <dolphin/vi.h>
#include <SDL3/SDL_timer.h>

/* NTSC fields: 60000/1001 Hz */
#define FIELD_NS 16683350ull

static VIRetraceCallback pre_retrace;
static VIRetraceCallback post_retrace;
static u32 retrace_count;
static void* next_fb;
static void* current_fb;
static bool in_frame;
static u64 next_field_ns;

void host_vi_begin(void)
{
    in_frame = aurora_begin_frame();
    next_field_ns = SDL_GetTicksNS() + FIELD_NS;
}

static void handle_events(void)
{
    for (const AuroraEvent* event = aurora_update();
         event != NULL && event->type != AURORA_NONE; event++)
    {
        if (event->type == AURORA_EXIT) {
            aurora_shutdown();
            exit(0);
        }
    }
}

void VIWaitForRetrace(void)
{
    if (in_frame) {
        aurora_end_frame();
        in_frame = false;
    }
    handle_events();

    u64 now = SDL_GetTicksNS();
    if (now < next_field_ns) {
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
        aurora_dvd_wait_idle();
    }
    host_run_alarms();
    if (post_retrace != NULL) {
        post_retrace(retrace_count);
    }
    in_frame = aurora_begin_frame();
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
