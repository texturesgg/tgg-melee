/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Dolphin OS clock: monotonic timebase (40.5 MHz), local calendar conversion,
 * timescale support (tgg_set_speed), and deterministic virtual clock under
 * TGG_SYNC_DISC=1.
 */
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <SDL3/SDL_timer.h>
#include <dolphin/os.h>
#include <dolphin/os/OSTime.h>

#include "host.h"
#include "sdk/sdk.h"

u32 VIGetRetraceCount(void);

/* 2000-01-01 00:00:00 in Unix seconds (days_from_civil(2000,1,1) = 10957) */
#define GCN_EPOCH_DAYS 10957LL
#define GCN_EPOCH_UNIX_SECS (GCN_EPOCH_DAYS * 86400LL)

#define FIELD_NS 16683350LL
#define READ_NS 100000LL

/* ---- Pure-integer Gregorian calendar (Howard Hinnant's civil algorithms) - */

static int64_t days_from_civil(int y, unsigned m, unsigned d)
{
    y -= (m <= 2);
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned) (y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? -3u : 9u)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097LL + (int64_t) doe - 719468LL;
}

static void civil_from_days(int64_t z, int* out_y, unsigned* out_m, unsigned* out_d,
                            unsigned* out_yday, unsigned* out_wday)
{
    /* 1970-01-01 was Thursday (4) */
    const int64_t wd = z >= -4 ? (z + 4) % 7 : (z + 5) % 7 + 6;
    *out_wday = (unsigned) wd;

    const int64_t shifted = z + 719468LL;
    const int64_t era = (shifted >= 0 ? shifted : shifted - 146096LL) / 146097LL;
    const unsigned doe = (unsigned) (shifted - era * 146097LL);
    const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int y = (int) (yoe + era * 400LL);
    const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const unsigned mp = (5u * doy + 2u) / 153u;
    const unsigned d = doy - (153u * mp + 2u) / 5u + 1u;
    const unsigned m = mp + (mp < 10u ? 3u : -9u);
    y += (m <= 2u);

    *out_y = y;
    *out_m = m;
    *out_d = d;
    *out_yday = (unsigned) (z - days_from_civil(y, 1, 1));
}

static OSTime ns_to_ticks(int64_t ns)
{
    const int64_t secs = ns / 1000000000LL;
    const int64_t rem = ns % 1000000000LL;
    return secs * (OSTime) OS_TIMER_CLOCK + (rem * (OSTime) OS_TIMER_CLOCK) / 1000000000LL;
}

/* ---- Virtual clock (TGG_SYNC_DISC=1) ------------------------------------- */

static _Atomic uint32_t s_retrace = ~0u;
static _Atomic int64_t s_reads = 0;
static _Atomic int64_t s_last = 0;
static bool s_virtual;
static __thread bool s_game_thread;

static int64_t virtual_now_ns(void)
{
    const uint32_t retrace = VIGetRetraceCount();
    if (!s_game_thread) {
        const int64_t reads = atomic_load(&s_retrace) == retrace ? atomic_load(&s_reads) : 0;
        int64_t now = (int64_t) retrace * FIELD_NS + reads * READ_NS;
        const int64_t last = atomic_load(&s_last);
        if (now < last) {
            now = last;
        }
        return now;
    }
    if (atomic_exchange(&s_retrace, retrace) != retrace) {
        atomic_store(&s_reads, 0);
    }
    const int64_t r = atomic_fetch_add(&s_reads, 1) + 1;
    int64_t now = (int64_t) retrace * FIELD_NS + r * READ_NS;
    const int64_t last = atomic_load(&s_last);
    if (now < last) {
        now = last;
    }
    atomic_store(&s_last, now);
    return now;
}

/* ---- Real monotonic + scaled clock --------------------------------------- */

static pthread_mutex_t clock_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool clock_ready;
static int64_t local_offset_secs;
static int64_t base_game_ticks;
static int64_t last_native_ns;
static double scaled_accum_ns;
static double timescale = 1.0;

static int64_t current_native_ns(void)
{
    return s_virtual ? virtual_now_ns() : (int64_t) SDL_GetTicksNS();
}

static void init_clock_locked(void)
{
    if (clock_ready) {
        return;
    }
    clock_ready = true;

    const time_t now_wall = time(NULL);
    struct tm local_tm;
#ifdef _WIN32
    if (localtime_s(&local_tm, &now_wall) != 0) {
        memset(&local_tm, 0, sizeof local_tm);
        local_tm.tm_year = 100;
        local_tm.tm_mday = 1;
    }
#else
    if (localtime_r(&now_wall, &local_tm) == NULL) {
        memset(&local_tm, 0, sizeof local_tm);
        local_tm.tm_year = 100;
        local_tm.tm_mday = 1;
    }
#endif
    const int64_t local_days =
        days_from_civil(local_tm.tm_year + 1900, (unsigned) (local_tm.tm_mon + 1),
                        (unsigned) local_tm.tm_mday);
    const int64_t local_unix_secs = local_days * 86400LL + (int64_t) local_tm.tm_hour * 3600LL +
                                    (int64_t) local_tm.tm_min * 60LL + (int64_t) local_tm.tm_sec;
    local_offset_secs = local_unix_secs - (int64_t) now_wall;

    const int64_t wall_gcn_secs = local_unix_secs - GCN_EPOCH_UNIX_SECS;
    last_native_ns = current_native_ns();
    scaled_accum_ns = 0.0;
    base_game_ticks = wall_gcn_secs * (OSTime) OS_TIMER_CLOCK;
}

static OSTime game_clock_ticks(void)
{
    pthread_mutex_lock(&clock_mutex);
    init_clock_locked();
    const int64_t now_ns = current_native_ns();
    const int64_t delta = now_ns - last_native_ns;
    last_native_ns = now_ns;
    if (delta > 0) {
        scaled_accum_ns += (double) delta * timescale;
    }
    const OSTime ticks = base_game_ticks + ns_to_ticks((int64_t) scaled_accum_ns);
    pthread_mutex_unlock(&clock_mutex);
    return ticks;
}

void host_clock_set_timescale(float scale)
{
    pthread_mutex_lock(&clock_mutex);
    init_clock_locked();
    const int64_t now_ns = current_native_ns();
    const int64_t delta = now_ns - last_native_ns;
    last_native_ns = now_ns;
    if (delta > 0) {
        scaled_accum_ns += (double) delta * timescale;
    }
    timescale = scale > 0.0f ? (double) scale : 1.0;
    pthread_mutex_unlock(&clock_mutex);
}

void host_clock_init(void)
{
    const char* env = getenv("TGG_SYNC_DISC");
    if (env != NULL && env[0] == '1') {
        s_virtual = true;
        s_game_thread = true;
    }
    pthread_mutex_lock(&clock_mutex);
    init_clock_locked();
    pthread_mutex_unlock(&clock_mutex);
}

int host_clock_virtual(void)
{
    return s_virtual ? 1 : 0;
}

static OSTime time_at_read(int64_t reads)
{
    pthread_mutex_lock(&clock_mutex);
    init_clock_locked();
    const int64_t made = atomic_load(&s_reads);
    const int64_t last = atomic_load(&s_last);
    const int64_t saved_native = last_native_ns;
    const double saved_accum = scaled_accum_ns;

    atomic_store(&s_reads, reads - 1);
    atomic_store(&s_last, 0);
    const int64_t now_ns = current_native_ns();
    const int64_t delta = now_ns - last_native_ns;
    double accum = scaled_accum_ns;
    if (delta > 0) {
        accum += (double) delta * timescale;
    }
    const OSTime t = base_game_ticks + ns_to_ticks((int64_t) accum);

    atomic_store(&s_reads, made);
    atomic_store(&s_last, last);
    last_native_ns = saved_native;
    scaled_accum_ns = saved_accum;
    pthread_mutex_unlock(&clock_mutex);
    return t;
}

void host_clock_advance_to(OSTime target)
{
    if (!s_virtual) {
        return;
    }
    pthread_mutex_lock(&clock_mutex);
    init_clock_locked();
    const uint32_t retrace = atomic_load(&s_retrace);
    const int64_t reads = atomic_load(&s_reads);
    const int64_t last = atomic_load(&s_last);
    const int64_t saved_native = last_native_ns;
    const double saved_accum = scaled_accum_ns;

    const int64_t now_ns = current_native_ns();
    const int64_t delta = now_ns - last_native_ns;
    last_native_ns = now_ns;
    if (delta > 0) {
        scaled_accum_ns += (double) delta * timescale;
    }
    const OSTime now_ticks = base_game_ticks + ns_to_ticks((int64_t) scaled_accum_ns);
    if (now_ticks >= target) {
        atomic_store(&s_retrace, retrace);
        atomic_store(&s_reads, reads);
        atomic_store(&s_last, last);
        last_native_ns = saved_native;
        scaled_accum_ns = saved_accum;
        pthread_mutex_unlock(&clock_mutex);
        return;
    }
    pthread_mutex_unlock(&clock_mutex);

    const int64_t retrace_ns = (int64_t) VIGetRetraceCount() * FIELD_NS;
    const int64_t max_reads = (INT64_MAX - retrace_ns) / READ_NS;
    int64_t below = atomic_load(&s_reads);
    if (below >= max_reads) {
        return;
    }
    int64_t step = 1;
    int64_t reaches = max_reads;
    while (below < max_reads) {
        const int64_t probe = step > max_reads - below ? max_reads : below + step;
        if (time_at_read(probe) >= target) {
            reaches = probe;
            break;
        }
        below = probe;
        if (step < (1LL << 40)) {
            step *= 2;
        }
    }
    while (reaches - below > 1) {
        const int64_t mid = below + (reaches - below) / 2;
        if (time_at_read(mid) < target) {
            below = mid;
        } else {
            reaches = mid;
        }
    }
    atomic_store(&s_reads, reaches > 0 ? reaches - 1 : 0);
}

/* ---- Dolphin OS time API ------------------------------------------------- */

OSTime OSGetTime(void)
{
    return game_clock_ticks();
}

OSTick OSGetTick(void)
{
    return (OSTick) (OSGetTime() & 0xFFFFFFFFULL);
}

OSTime OSGetSystemTime(void)
{
    pthread_mutex_lock(&clock_mutex);
    init_clock_locked();
    const int64_t off = local_offset_secs;
    pthread_mutex_unlock(&clock_mutex);
    const int64_t secs = (int64_t) time(NULL) + off - GCN_EPOCH_UNIX_SECS;
    return secs * (OSTime) OS_TIMER_CLOCK;
}

void OSTicksToCalendarTime(OSTime ticks, OSCalendarTime* td)
{
    if (td == NULL) {
        return;
    }
    int64_t total_us = OSTicksToMicroseconds(ticks);
    int64_t total_secs = total_us / 1000000LL;
    int64_t rem_us = total_us % 1000000LL;
    if (rem_us < 0) {
        rem_us += 1000000LL;
        total_secs -= 1;
    }

    int64_t days = total_secs / 86400LL;
    int64_t day_secs = total_secs % 86400LL;
    if (day_secs < 0) {
        day_secs += 86400LL;
        days -= 1;
    }

    int y = 2000;
    unsigned m = 1, d = 1, yday = 0, wday = 0;
    civil_from_days(GCN_EPOCH_DAYS + days, &y, &m, &d, &yday, &wday);

    td->sec = (int) (day_secs % 60LL);
    td->min = (int) ((day_secs / 60LL) % 60LL);
    td->hour = (int) (day_secs / 3600LL);
    td->mday = (int) d;
    td->mon = (int) (m - 1u);
    td->year = y;
    td->wday = (int) wday;
    td->yday = (int) yday;
    td->msec = (int) (rem_us / 1000LL);
    td->usec = (int) (rem_us % 1000LL);
}

OSTime OSCalendarTimeToTicks(OSCalendarTime* td)
{
    if (td == NULL) {
        return 0;
    }
    const int64_t days =
        days_from_civil(td->year, (unsigned) (td->mon + 1), (unsigned) td->mday) - GCN_EPOCH_DAYS;
    const int64_t secs = days * 86400LL + (int64_t) td->hour * 3600LL +
                         (int64_t) td->min * 60LL + (int64_t) td->sec;
    const int64_t us = secs * 1000000LL + (int64_t) td->msec * 1000LL + (int64_t) td->usec;
    return OSMicrosecondsToTicks(us);
}
