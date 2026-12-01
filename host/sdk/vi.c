/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * VI: retrace timing on top of aurora's frame loop. aurora owns the window
 * and framebuffer (VIInit, VIConfigure). The game waits in
 * HSD_VIWaitXFBFlush -> VIWaitForRetrace once per frame, so that's the
 * frame boundary: end the frame, handle window events, pace to the NTSC
 * field rate, run the retrace callbacks and alarms, start the next frame.
 */
#ifdef __linux__
#include <linux/perf_event.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "host.h"
#include "platform.h"
#include <aurora/aurora.h>
#include <tgg/internal/emit.h>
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

/* TGG_FRAME_STATS=<first>-<last>: how much the game thread works on each
 * frame, from the start of the frame to the game waiting for the retrace
 * (so neither the pacing wait nor aurora_end_frame): wall time, the
 * thread's CPU time, and, where the kernel lets a process count its own,
 * the instructions and cycles it ran in user space. Instructions barely
 * depend on what else the machine is doing, so they show small changes to
 * the game's code. Reported when the frame count reaches <last> or the run
 * exits there. */
enum { STAT_WALL, STAT_CPU, STAT_INSNS, STAT_CYCLES, STAT_COUNT };

static struct {
    unsigned first, last, count;
    int perf_fd[2]; /* instructions, cycles; -1 when unavailable */
    u64 start[STAT_COUNT];
    u64* samples[STAT_COUNT];
} stats;

static u64 thread_cpu_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (u64) ts.tv_sec * 1000000000ull + (u64) ts.tv_nsec;
}

#ifdef __linux__
static int perf_open(u64 config)
{
    struct perf_event_attr attr = {
        .type = PERF_TYPE_HARDWARE,
        .size = sizeof(attr),
        .config = config,
        .exclude_kernel = 1,
        .exclude_hv = 1,
    };
    return (int) syscall(SYS_perf_event_open, &attr, 0, -1, -1, 0);
}

static u64 perf_read(int fd)
{
    u64 value = 0;
    return fd >= 0 && read(fd, &value, sizeof(value)) == sizeof(value) ? value : 0;
}
#else
/* Hardware counters are Linux's perf_event_open */
#define PERF_COUNT_HW_INSTRUCTIONS 0
#define PERF_COUNT_HW_CPU_CYCLES 1
static int perf_open(u64 config)
{
    (void) config;
    return -1;
}

static u64 perf_read(int fd)
{
    (void) fd;
    return 0;
}
#endif

static void stats_now(u64 out[STAT_COUNT])
{
    out[STAT_WALL] = SDL_GetTicksNS();
    out[STAT_CPU] = thread_cpu_ns();
    out[STAT_INSNS] = perf_read(stats.perf_fd[0]);
    out[STAT_CYCLES] = perf_read(stats.perf_fd[1]);
}

static int by_value(const void* a, const void* b)
{
    u64 x = *(const u64*) a, y = *(const u64*) b;
    return x < y ? -1 : x > y;
}

static void stats_summary(const char* what, const char* unit, double scale,
                          u64* v, unsigned n)
{
    u64 sum = 0;
    for (unsigned i = 0; i < n; i++) {
        sum += v[i];
    }
    qsort(v, n, sizeof(*v), by_value);
    fprintf(stderr,
            "frame stats: %s: mean %.1f %s, median %.1f %s, p95 %.1f %s\n",
            what, (double) sum / n / scale, unit, (double) v[n / 2] / scale,
            unit, (double) v[n * 95 / 100] / scale, unit);
}

void host_frame_stats_report(void)
{
    if (stats.count == 0) {
        return;
    }
    fprintf(stderr, "frame stats: frames %u-%u (%u)\n", stats.first,
            stats.first + stats.count - 1, stats.count);
    stats_summary("wall", "us", 1e3, stats.samples[STAT_WALL], stats.count);
    stats_summary("thread cpu", "us", 1e3, stats.samples[STAT_CPU],
                  stats.count);
    if (stats.perf_fd[0] >= 0) {
        stats_summary("instructions", "k", 1e3, stats.samples[STAT_INSNS],
                      stats.count);
    }
    if (stats.perf_fd[1] >= 0) {
        stats_summary("cycles", "k", 1e3, stats.samples[STAT_CYCLES],
                      stats.count);
    }
    stats.count = 0;
    stats.last = 0;
}

static void stats_frame_end(void)
{
    if (stats.last == 0 || retrace_count < stats.first) {
        return;
    }
    u64 now[STAT_COUNT];
    stats_now(now);
    for (int i = 0; i < STAT_COUNT; i++) {
        stats.samples[i][stats.count] = now[i] - stats.start[i];
    }
    stats.count++;
    if (retrace_count >= stats.last) {
        host_frame_stats_report();
    }
}

static void stats_frame_begin(void)
{
    static int initialized;
    if (!initialized) {
        initialized = 1;
        const char* env = getenv("TGG_FRAME_STATS");
        if (env != NULL &&
            sscanf(env, "%u-%u", &stats.first, &stats.last) == 2 &&
            stats.last > stats.first)
        {
            for (int i = 0; i < STAT_COUNT; i++) {
                stats.samples[i] =
                    calloc(stats.last - stats.first + 1, sizeof(u64));
            }
            stats.perf_fd[0] = perf_open(PERF_COUNT_HW_INSTRUCTIONS);
            stats.perf_fd[1] = perf_open(PERF_COUNT_HW_CPU_CYCLES);
        } else {
            stats.last = 0;
        }
    }
    if (stats.last != 0) {
        stats_now(stats.start);
    }
}

void host_vi_begin(void)
{
    in_frame = aurora_begin_frame();
#ifdef TGG_GFX_OWN
    tgg_gfx_begin_frame();
#endif
    next_field_ns = SDL_GetTicksNS() + FIELD_NS;
    stats_frame_begin();
}

void host_vi_begin_unshown(void)
{
#ifdef TGG_GFX_OWN
    tgg_gfx_set_unshown(true);
#endif
}

void host_vi_flush_unshown(void)
{
    if (in_frame) {
#ifdef TGG_GFX_OWN
        tgg_gfx_end_frame(false);
        tgg_gfx_begin_frame();
#endif
        aurora_end_frame_unshown();
        in_frame = aurora_begin_frame();
    }
}

static void handle_events(void)
{
    if (host_exit_requested() || host_companion_quit_requested()) {
        host_quit();
#ifdef TGG_GFX_OWN
        tgg_gfx_shutdown();
#endif
        aurora_shutdown();
        exit(0);
    }
    for (const AuroraEvent* event = aurora_update();
         event != NULL && event->type != AURORA_NONE; event++)
    {
        if (event->type == AURORA_EXIT) {
            host_quit();
#ifdef TGG_GFX_OWN
            tgg_gfx_shutdown();
#endif
            aurora_shutdown();
            exit(0);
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
    stats_frame_end();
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
#ifdef TGG_GFX_OWN
        tgg_gfx_end_frame(true);
#endif
        aurora_end_frame();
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
        aurora_dvd_wait_idle();
        host_io_retrace();
    } else {
        host_run_alarms();
    }
    if (post_retrace != NULL) {
        post_retrace(retrace_count);
    }
    in_frame = aurora_begin_frame();
#ifdef TGG_GFX_OWN
    tgg_gfx_begin_frame();
#endif
    stats_frame_begin();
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
