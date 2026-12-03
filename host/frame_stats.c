/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * TGG_FRAME_STATS=<first>-<last>: measures how much the game thread works on
 * each frame, from the start of the frame to the game waiting for the retrace
 * (excluding the pacing wait and tgg_gfx_end_frame): wall time, thread CPU
 * time, and, on Linux where perf_event_open is permitted, user-space
 * instructions and CPU cycles. Reported when the retrace count reaches <last>
 * or when the run exits via host_frame_stats_report().
 */
#ifdef __linux__
#include <linux/perf_event.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <SDL3/SDL_timer.h>

#include "host_av.h"
#include "platform.h"

enum { STAT_WALL, STAT_CPU, STAT_INSNS, STAT_CYCLES, STAT_COUNT };

static struct {
    unsigned first, last, count, cap;
    int perf_fd[2]; /* instructions, cycles; -1 when unavailable */
    uint64_t start[STAT_COUNT];
    uint64_t* samples[STAT_COUNT];
} stats = { .perf_fd = { -1, -1 } };

static uint64_t thread_cpu_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (uint64_t) ts.tv_sec * 1000000000ull + (uint64_t) ts.tv_nsec;
}

#ifdef __linux__
static int perf_open(uint64_t config)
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

static uint64_t perf_read(int fd)
{
    uint64_t value = 0;
    return fd >= 0 && read(fd, &value, sizeof(value)) == (ssize_t) sizeof(value) ? value : 0;
}

static void perf_close(int* fd)
{
    if (*fd >= 0) {
        close(*fd);
        *fd = -1;
    }
}
#else
/* Hardware counters are Linux's perf_event_open */
#define PERF_COUNT_HW_INSTRUCTIONS 0
#define PERF_COUNT_HW_CPU_CYCLES 1
static int perf_open(uint64_t config)
{
    (void) config;
    return -1;
}

static uint64_t perf_read(int fd)
{
    (void) fd;
    return 0;
}

static void perf_close(int* fd)
{
    *fd = -1;
}
#endif

static void stats_cleanup(void)
{
    for (int i = 0; i < STAT_COUNT; i++) {
        free(stats.samples[i]);
        stats.samples[i] = NULL;
    }
    perf_close(&stats.perf_fd[0]);
    perf_close(&stats.perf_fd[1]);
    stats.count = 0;
    stats.cap = 0;
    stats.last = 0;
}

static void stats_now(uint64_t out[STAT_COUNT])
{
    out[STAT_WALL] = SDL_GetTicksNS();
    out[STAT_CPU] = thread_cpu_ns();
    out[STAT_INSNS] = perf_read(stats.perf_fd[0]);
    out[STAT_CYCLES] = perf_read(stats.perf_fd[1]);
}

static int by_value(const void* a, const void* b)
{
    const uint64_t x = *(const uint64_t*) a;
    const uint64_t y = *(const uint64_t*) b;
    return x < y ? -1 : x > y;
}

static void stats_summary(const char* what, const char* unit, double scale,
                          uint64_t* v, unsigned n)
{
    uint64_t sum = 0;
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
        stats_cleanup();
        return;
    }
    fprintf(stderr, "frame stats: frames %u-%u (%u)\n", stats.first,
            stats.first + stats.count - 1, stats.count);
    stats_summary("wall", "us", 1e3, stats.samples[STAT_WALL], stats.count);
    stats_summary("thread cpu", "us", 1e3, stats.samples[STAT_CPU], stats.count);
    if (stats.perf_fd[0] >= 0) {
        stats_summary("instructions", "k", 1e3, stats.samples[STAT_INSNS], stats.count);
    }
    if (stats.perf_fd[1] >= 0) {
        stats_summary("cycles", "k", 1e3, stats.samples[STAT_CYCLES], stats.count);
    }
    stats_cleanup();
}

void host_frame_stats_end(uint32_t retrace_count)
{
    if (stats.last == 0 || retrace_count < stats.first) {
        return;
    }
    if (stats.count < stats.cap) {
        uint64_t now[STAT_COUNT];
        stats_now(now);
        for (int i = 0; i < STAT_COUNT; i++) {
            stats.samples[i][stats.count] = now[i] - stats.start[i];
        }
        stats.count++;
    }
    if (retrace_count >= stats.last || stats.count >= stats.cap) {
        host_frame_stats_report();
    }
}

void host_frame_stats_begin(void)
{
    static int initialized;
    if (!initialized) {
        initialized = 1;
        const char* env = getenv("TGG_FRAME_STATS");
        if (env != NULL &&
            sscanf(env, "%u-%u", &stats.first, &stats.last) == 2 &&
            stats.last > stats.first)
        {
            const uint64_t span = (uint64_t) stats.last - (uint64_t) stats.first + 1ull;
            if (span > 10000000ull) {
                stats_cleanup();
                return;
            }
            stats.cap = (unsigned) span;
            for (int i = 0; i < STAT_COUNT; i++) {
                stats.samples[i] = calloc(stats.cap, sizeof(uint64_t));
                if (stats.samples[i] == NULL) {
                    stats_cleanup();
                    return;
                }
            }
            stats.perf_fd[0] = perf_open(PERF_COUNT_HW_INSTRUCTIONS);
            stats.perf_fd[1] = perf_open(PERF_COUNT_HW_CPU_CYCLES);
        } else {
            stats_cleanup();
        }
    }
    if (stats.last != 0) {
        stats_now(stats.start);
    }
}
