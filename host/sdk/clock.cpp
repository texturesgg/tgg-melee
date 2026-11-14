/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The clock under TGG_SYNC_DISC=1.
 *
 * The game polls the controllers from a periodic alarm on the OS clock, and
 * the alarms catch up on the periods a slow frame missed, so on a busy
 * machine the game runs several ticks for each retrace. An input script
 * names retraces, so what it presses lands on a different game tick from one
 * run to the next (a START that arrives during the title's 20 tick countdown
 * is lost, a title that runs its 600 ticks out early plays the demo). With
 * TGG_SYNC_DISC=1 the OS clock is therefore derived from the retrace count:
 * one field per retrace, plus 100 microseconds for every read the game thread
 * makes within a frame, so a loop that waits on the clock (the game waits for
 * its controller poll alarm before it ends the frame) still ends. Reads from
 * other threads (aurora's audio, GPU and disc workers) see the same time
 * without moving it, since how often they read depends on the machine.
 *
 * aurora keeps the hook for replacing its clock in a private header; the
 * declaration here repeats it.
 */
#undef bool

#include <aurora/time.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>

extern "C" {
#include <dolphin/types.h>
#include <dolphin/os/OSTime.h>
u32 VIGetRetraceCount(void);
void host_clock_init(void);
int host_clock_virtual(void);
void host_clock_advance_to(OSTime target);
OSTime OSGetTime(void);
}

namespace aurora::time::internal {
using NowFunction = native_clock::time_point (*)() noexcept;
void set_now_function(NowFunction function) noexcept;
} // namespace aurora::time::internal

namespace {

constexpr int64_t kFieldNs = 16683350;
constexpr int64_t kReadNs = 100000;

std::atomic<uint32_t> s_retrace{~0u};
std::atomic<int64_t> s_reads{0};
std::atomic<int64_t> s_last{0};
bool s_virtual;
thread_local bool s_game_thread;

aurora::time::native_clock::time_point virtual_now() noexcept
{
    const uint32_t retrace = VIGetRetraceCount();
    if (!s_game_thread) {
        const int64_t reads = s_retrace == retrace ? s_reads.load() : 0;
        int64_t now = retrace * kFieldNs + reads * kReadNs;
        if (now < s_last) {
            now = s_last;
        }
        return aurora::time::native_clock::time_point{
            aurora::time::native_clock::duration{now}};
    }
    if (s_retrace.exchange(retrace) != retrace) {
        s_reads = 0;
    }
    int64_t now = retrace * kFieldNs + ++s_reads * kReadNs;
    if (now < s_last) {
        now = s_last;
    }
    s_last = now;
    return aurora::time::native_clock::time_point{
        aurora::time::native_clock::duration{now}};
}

} // namespace

void host_clock_init(void)
{
    const char* env = getenv("TGG_SYNC_DISC");
    if (env != nullptr && env[0] == '1') {
        s_virtual = true;
        s_game_thread = true;
        aurora::time::internal::set_now_function(virtual_now);
    }
}

int host_clock_virtual(void)
{
    return s_virtual;
}

/* The time read number `reads` of this retrace returns, leaving the
 * reads made so far as they were */
static OSTime time_at_read(int64_t reads)
{
    const int64_t made = s_reads;
    const int64_t last = s_last;
    s_reads = reads - 1;
    s_last = 0;
    const OSTime time = OSGetTime();
    s_reads = made;
    s_last = last;
    return time;
}

/* Moves the clock on as reads would, until the next read is the first that
 * reaches target. A loop that waits for an alarm reads the clock over and
 * over until one of its reads gets there; this reaches the same read (so
 * the alarm fires at the same time, and every read after it has the same
 * value) without the work each pass of the loop does. */
void host_clock_advance_to(OSTime target)
{
    if (!s_virtual) {
        return;
    }
    const uint32_t retrace = s_retrace;
    const int64_t reads = s_reads;
    const int64_t last = s_last;
    if (OSGetTime() >= target) {
        /* The next read reaches it already: take this one back */
        s_retrace = retrace;
        s_reads = reads;
        s_last = last;
        return;
    }
    /* That read (number s_reads of this retrace) is short of target, and a
     * later one reaches it: find the first that does */
    int64_t below = s_reads;
    int64_t step = 1;
    while (time_at_read(below + step) < target) {
        below += step;
        if (step < (int64_t{1} << 40)) {
            step *= 2;
        }
    }
    int64_t reaches = below + step;
    while (reaches - below > 1) {
        const int64_t mid = below + (reaches - below) / 2;
        if (time_at_read(mid) < target) {
            below = mid;
        } else {
            reaches = mid;
        }
    }
    /* The reads before it are made; their times are all below target, as
     * is s_last, so the next read returns the time of read `reaches` */
    s_reads = reaches - 1;
}
