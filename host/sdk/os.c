/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * OS services aurora doesn't provide: interrupt masking, alarms, reset and
 * mode flags. Adapted from melee-pc's src/pc/os.c (GPL-3.0-or-later).
 *
 * Melee is single-threaded, but aurora delivers GX draw-done on a worker
 * thread. The game brackets shared state with
 * OSDisableInterrupts/OSRestoreInterrupts, so those take a recursive mutex.
 * Alarms run on the game thread when it re-enables interrupts and once per
 * frame (host_run_alarms), where interrupt handlers would have run.
 */
#define _GNU_SOURCE
/* The reporting functions below override aurora's, which its headers declare
 * weak. A COFF linker binds a weak reference to the first weak definition it
 * meets, and a call from the game objects to none at all ends up at address
 * 0, so these definitions are strong. */
#define DECL_WEAK
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "sdk/sdk.h"
#include <dolphin/os.h>
#include <dolphin/arq.h>
#include <dolphin/card.h>
#include <dolphin/dvd.h>
#include <dolphin/os/OSAlarm.h>
#include <dolphin/os/OSError.h>
#include <dolphin/os/OSThread.h>
#include <gc_card.h>
#include <gc_iso.h>
#include <tgg/internal/emit.h>

#if defined(_WIN32) || defined(__APPLE__)
/* winpthreads' and macOS's spelling */
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP PTHREAD_RECURSIVE_MUTEX_INITIALIZER
#endif
static pthread_mutex_t intr_mutex = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static __thread int intr_depth;
static __thread int is_game_thread;

static _Atomic uint32_t s_async_posts;

void host_async_post(void)
{
    atomic_fetch_add_explicit(&s_async_posts, 1, memory_order_relaxed);
}

uint32_t host_async_posts(void)
{
    return atomic_load_explicit(&s_async_posts, memory_order_relaxed);
}

void host_os_init(void)
{
    is_game_thread = 1;
}

static uint32_t card_clock_seconds(void)
{
    return (uint32_t) OSTicksToSeconds(OSGetTime());
}

static uint8_t card_rollback_active(void)
{
    return tgg_resim() ? 1u : 0u;
}

void host_card_init(void)
{
    const GcCardHooks hooks = {
        .base_dir = host_data_dir(),
        .game_code = "GALE",
        .company_code = "01",
        .on_async_post = host_async_post,
        .on_clock_get_time = card_clock_seconds,
        .on_rollback_active = card_rollback_active,
        .on_memory_touch = host_track_touch,
    };
    gc_card_configure(&hooks);
}

/* Set while synctest runs a frame it may run again (see host.h) */
static int held;
static int alarms_held;
/* In host_io_drain or host_io_wait: everything posted is delivered */
static int io_waiting;
static unsigned activity;
/* The same, by kind (host_io_counts) */
static unsigned io_count[HOST_IO_KINDS];
#define DEFERRED_MAX 64
static void (*deferred[DEFERRED_MAX])(void);
static int deferred_count;

static void deliver_alarms(void);

void host_hold_interrupts(bool hold)
{
    BOOL intr = OSDisableInterrupts();
    held = hold;
    if (!hold) {
        for (int i = 0; i < deferred_count; i++) {
            deferred[i]();
        }
        deferred_count = 0;
    }
    OSRestoreInterrupts(intr);
}

void host_hold_alarms(bool hold)
{
    alarms_held = hold;
}

unsigned host_async_activity(void)
{
    return activity;
}

void host_io_counts(unsigned counts[HOST_IO_KINDS])
{
    memcpy(counts, io_count, sizeof io_count);
}

int host_interrupt_deferred(void (*callback)(void))
{
    BOOL intr = OSDisableInterrupts();
    bool defer = held != 0;
    if (defer) {
        if (deferred_count == DEFERRED_MAX) {
            OSPanic(__FILE__, __LINE__, "more than %d interrupts held",
                    DEFERRED_MAX);
        }
        deferred[deferred_count++] = callback;
    }
    OSRestoreInterrupts(intr);
    return defer;
}

/* ARAM transfers finished while alarms were held (see host_resim_arq_delivered) */
static unsigned resim_arq;

static void deliver_alarms(void)
{
    static __thread int delivering;
    if (!is_game_thread || delivering) {
        return;
    }
    delivering = 1;
    if (alarms_held) {
        /* Held (under rollback, and in synctest's re-runs): only an ARAM
         * transfer is delivered, since the game spins on a synchronous copy
         * until it is (a fighter's animation; in synctest, a re-run may reach
         * one the first run didn't). Everything else waits for the frame
         * boundary or a wait point (host_io_wait). */
        const unsigned delivered = (unsigned) tgg_arq_deliver();
        resim_arq += delivered;
        activity += delivered;
        io_count[HOST_IO_ARAM] += delivered;
    } else {
        host_run_alarms();
    }
    delivering = 0;
}

unsigned host_resim_arq_delivered(void)
{
    const unsigned delivered = resim_arq;
    resim_arq = 0;
    return delivered;
}

BOOL OSDisableInterrupts(void)
{
    pthread_mutex_lock(&intr_mutex);
    return intr_depth++ == 0;
}

BOOL OSEnableInterrupts(void)
{
    BOOL was_enabled = intr_depth == 0;
    while (intr_depth > 0) {
        intr_depth--;
        pthread_mutex_unlock(&intr_mutex);
    }
    deliver_alarms();
    return was_enabled;
}

BOOL OSRestoreInterrupts(BOOL level)
{
    BOOL was_enabled = intr_depth == 0;
    if (level) {
        OSEnableInterrupts();
    } else if (intr_depth > 0) {
        intr_depth--;
        pthread_mutex_unlock(&intr_mutex);
    }
    return was_enabled;
}

/* Alarms */

static OSAlarm* alarms;

void OSCreateAlarm(OSAlarm* alarm)
{
    alarm->handler = NULL;
    alarm->prev = alarm->next = NULL;
    alarm->period = 0;
}

/* Whether the alarm is in the list: a rollback can restore an alarm's own
 * fields (it's in game memory) to a time it was set, while the list, outside
 * the simulation, has moved on */
static bool listed(const OSAlarm* alarm)
{
    for (const OSAlarm* a = alarms; a != NULL; a = a->next) {
        if (a == alarm) {
            return true;
        }
    }
    return false;
}

void OSCancelAlarm(OSAlarm* alarm)
{
    BOOL intr = OSDisableInterrupts();
    if (alarm->handler != NULL) {
        activity++;
        io_count[HOST_IO_ALARM_CANCEL]++;
        if (listed(alarm)) {
            if (alarm->prev != NULL) {
                alarm->prev->next = alarm->next;
            } else if (alarms == alarm) {
                alarms = alarm->next;
            }
            if (alarm->next != NULL) {
                alarm->next->prev = alarm->prev;
            }
        }
        alarm->handler = NULL;
        alarm->prev = alarm->next = NULL;
    }
    OSRestoreInterrupts(intr);
}

_Static_assert(sizeof(OSAlarm) <= sizeof(((HostAlarms*) 0)->data[0]), "HostAlarms is too small");

void host_alarms_save(HostAlarms* saved)
{
    BOOL intr = OSDisableInterrupts();
    saved->count = 0;
    for (OSAlarm* a = alarms; a != NULL && saved->count < HOST_ALARMS_MAX; a = a->next) {
        saved->alarm[saved->count] = a;
        memcpy(saved->data[saved->count], a, sizeof(*a));
        saved->count++;
    }
    OSRestoreInterrupts(intr);
}

void host_alarms_load(const HostAlarms* saved)
{
    BOOL intr = OSDisableInterrupts();
    for (int i = 0; i < saved->count; i++) {
        memcpy(saved->alarm[i], saved->data[i], sizeof(OSAlarm));
    }
    alarms = saved->count != 0 ? saved->alarm[0] : NULL;
    OSRestoreInterrupts(intr);
}

static void insert_alarm(OSAlarm* alarm, OSTime fire, OSTime period,
                         OSTime start, bool set_start, OSAlarmHandler handler)
{
    BOOL intr = OSDisableInterrupts();
    activity++;
    io_count[HOST_IO_ALARM_SET]++;
    if (alarm->handler != NULL) {
        OSCancelAlarm(alarm);
    }
    alarm->period = period;
    if (set_start) {
        alarm->start = start;
    }
    alarm->handler = handler;
    alarm->fire = fire;
    alarm->prev = NULL;
    alarm->next = alarms;
    if (alarms != NULL) {
        alarms->prev = alarm;
    }
    alarms = alarm;
    OSRestoreInterrupts(intr);
}

void OSSetAlarm(OSAlarm* alarm, OSTime tick, OSAlarmHandler handler)
{
    insert_alarm(alarm, OSGetTime() + tick, 0, 0, false, handler);
}

void OSSetPeriodicAlarm(OSAlarm* alarm, OSTime start, OSTime period,
                        OSAlarmHandler handler)
{
    insert_alarm(alarm, OSGetTime() + start, period, start, true, handler);
}

void host_run_alarms(void)
{
    /* ARAM transfers, memory-card calls and disc reads finish here, as
     * their interrupts would */
    const unsigned aram = (unsigned) tgg_arq_deliver();
    const unsigned card = (unsigned) gc_card_deliver();
    /* A disc read finishes on the disc thread, whenever the disc is done.
     * Under TGG_SYNC_DISC its completion waits for the next retrace or wait
     * point (host_io_retrace, host_io_wait), so it reaches the game in the
     * same place on every run, however fast the disc thread was. There every
     * read is finished first, including those the completions just above
     * start (an ARAM transfer's callback starts the next disc read of a
     * streamed file) */
    const int sync = is_game_thread && host_clock_virtual();
    unsigned disc = 0;
    if (!sync) {
        disc = (unsigned) gc_dvd_deliver();
    } else if (io_waiting) {
        for (;;) {
            gc_dvd_wait_idle();
            const unsigned n = (unsigned) gc_dvd_deliver();
            if (n == 0) {
                break;
            }
            disc += n;
        }
    }
    activity += aram + card + disc;
    io_count[HOST_IO_ARAM] += aram;
    io_count[HOST_IO_CARD] += card;
    io_count[HOST_IO_DISC] += disc;

    OSTime now = OSGetTime();
    BOOL intr = OSDisableInterrupts();
    int fired = 0;
    for (OSAlarm* a = alarms; a != NULL && fired < 1024;) {
        if (a->fire <= now) {
            fired++;
            activity++;
            io_count[a->period > 0 ? HOST_IO_ALARM_PERIODIC : HOST_IO_ALARM_FIRE]++;
            OSAlarmHandler handler = a->handler;
            if (a->period > 0) {
                /* Catch up on missed periods, up to a point, so periodic
                 * timekeeping (the movie player's 60 Hz alarm) stays in step
                 * with real time without spiralling after a stall */
                for (int i = 0;
                     i < 10 && a->fire <= now && a->handler == handler; i++)
                {
                    a->fire += a->period;
                    if (handler != NULL) {
                        handler(a, NULL);
                    }
                }
                if (a->handler == handler && a->fire <= now) {
                    a->fire = now + a->period;
                }
            } else {
                OSCancelAlarm(a);
                if (handler != NULL) {
                    handler(a, NULL);
                }
            }
            /* Handler may have cancelled or inserted alarms (including our
             * successor); restart from the list head. Fired alarms were either
             * unlinked or advanced past `now`. */
            a = alarms;
            continue;
        }
        a = a->next;
    }
    if (!held) {
        host_audio_pump();
    }
    OSRestoreInterrupts(intr);
}

void host_io_drain(void)
{
    io_waiting++;
    /* A file the game streams in (HSD_DevCom) goes a piece at a time, each
     * piece's completion posting the next: it ends when nothing more happens */
    for (int i = 0; i < 100000; i++) {
        gc_dvd_wait_idle();
        const unsigned before = activity;
        const uint32_t posts = host_async_posts();
        host_run_alarms();
        if (activity == before && host_async_posts() == posts) {
            break;
        }
    }
    io_waiting--;
}

void host_io_wait(void)
{
    if (is_game_thread && (alarms_held || host_clock_virtual())) {
        gc_dvd_wait_idle();
        io_waiting++;
        host_run_alarms();
        io_waiting--;
    }
}

void host_io_retrace(void)
{
    io_waiting++;
    host_run_alarms();
    io_waiting--;
}

void host_alarm_wait(void)
{
    if (!is_game_thread || alarms_held || !host_clock_virtual()) {
        return;
    }
    /* The lock without OSDisableInterrupts, whose restore would run alarms */
    pthread_mutex_lock(&intr_mutex);
    bool any = false;
    OSTime first = 0;
    for (const OSAlarm* a = alarms; a != NULL; a = a->next) {
        if (!any || a->fire < first) {
            first = a->fire;
            any = true;
        }
    }
    pthread_mutex_unlock(&intr_mutex);
    if (any) {
        host_clock_advance_to(first);
    }
}

/* Reset and mode flags */

static u32 progressive;
static u32 sound_mode = 1; /* stereo */

void OSResetSystem(int reset, u32 resetCode, BOOL forceMenu)
{
    (void) reset;
    (void) resetCode;
    (void) forceMenu;
    exit(0);
}

u32 OSGetResetCode(void)
{
    return 0;
}

BOOL OSGetResetSwitchState(void)
{
    return 0;
}

u32 OSGetProgressiveMode(void)
{
    return progressive;
}

void OSSetProgressiveMode(u32 on)
{
    progressive = on;
}

u32 OSGetSoundMode(void)
{
    return sound_mode;
}

void OSSetSoundMode(u32 mode)
{
    sound_mode = mode;
}

u32 OSGetConsoleSimulatedMemSize(void)
{
    return HOST_MEM1_SIZE;
}

s32 OSCheckActiveThreads(void)
{
    return 1;
}

void OSInitAlarm(void) {}

/* Exceptions and the debugger: the PC build has no PowerPC context to save
 * or report, so the crash reporter's hooks do nothing */

OSErrorHandler OSSetErrorHandler(OSError error, OSErrorHandler handler)
{
    (void) error;
    (void) handler;
    return NULL;
}

u32 OSSaveContext(OSContext* context)
{
    (void) context;
    return 0;
}

BOOL DBIsDebuggerPresent(void)
{
    return 0;
}

/* Only the debug console's crash reporter starts a thread */

BOOL OSCreateThread(OSThread* thread, void* (*func)(void*), void* param,
                    void* stack, u32 stackSize, OSPriority priority, u16 attr)
{
    (void) thread;
    (void) func;
    (void) param;
    (void) stack;
    (void) stackSize;
    (void) priority;
    (void) attr;
    return 0;
}

s32 OSResumeThread(OSThread* thread)
{
    (void) thread;
    return 0;
}

/* Reporting: aurora defines these weak; the game's own are strong (top of file) */

void OSVReport(const char* msg, va_list list)
{
    vfprintf(stdout, msg, list);
    fflush(stdout);
}

void OSReport(const char* msg, ...)
{
    va_list args;
    va_start(args, msg);
    OSVReport(msg, args);
    va_end(args);
}

void OSPanic(const char* file, int line, const char* msg, ...)
{
    va_list args;
    va_start(args, msg);
    fprintf(stderr, "PANIC %s:%d: ", file, line);
    vfprintf(stderr, msg, args);
    fputc('\n', stderr);
    va_end(args);
    abort();
}
