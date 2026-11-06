/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The game clock: derived from the retrace count under TGG_SYNC_DISC=1, and
 * scaled by frame control's speed (host_clock_set_scale).
 *
 * The game polls the controllers from a periodic alarm on the OS clock, and
 * the alarms catch up on the periods a slow frame missed, so on a busy
 * machine the game runs several ticks for each retrace. An input script
 * names retraces, so what it presses lands on a different game tick from one
 * run to the next (a START that arrives during the title's 20 tick countdown
 * is lost, a title that runs its 600 ticks out early plays the demo). With
 * TGG_SYNC_DISC=1 the OS clock is therefore derived from the retrace count:
 * one field per retrace, plus 100 microseconds for every read within a frame, so
 * a loop that waits on the clock (the game waits for its controller poll
 * alarm before it ends the frame) still ends.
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
u32 VIGetRetraceCount(void);
void host_clock_init(void);
void host_clock_set_scale(float scale);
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

aurora::time::native_clock::time_point virtual_now() noexcept
{
    const uint32_t retrace = VIGetRetraceCount();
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
        aurora::time::internal::set_now_function(virtual_now);
    }
}

/* Frame control's speed (host/control.c): the game's clock runs at `scale`
 * times the native clock, which is the retrace clock above under
 * TGG_SYNC_DISC=1 and real time otherwise. */
void host_clock_set_scale(float scale)
{
    aurora::time::set_scale(scale);
}
