/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The operating system calls the host makes that differ between Linux, macOS
 * and Windows: platform_posix.c and platform_win32.c each implement this, and the
 * build picks one. Everything else in the host is portable C over aurora, SDL
 * and the C standard library (pthreads on Windows come from winpthreads).
 */
#ifndef TGG_HOST_PLATFORM_H
#define TGG_HOST_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
/* clock_gettime and CLOCK_* come from winpthreads */
#include <pthread_time.h>
#endif

typedef enum HostMapStatus {
    HOST_MAP_OK,
    HOST_MAP_MISSING,
    HOST_MAP_FAILED,
} HostMapStatus;

/* Maps a whole file read-only (a private copy-on-write view). */
HostMapStatus host_map_file(const char* path, const uint8_t** base, size_t* size);
void host_unmap_file(const uint8_t* base, size_t size);

/* The number of CPUs that can run threads now. */
size_t host_cpu_count(void);

/* The directory the executable is in, with a trailing '/', in a malloc'd
 * string; NULL if the system can't say. */
char* host_exe_dir(void);

/* Memory aligned to a power of two (MinGW has no aligned_alloc); freed with
 * host_aligned_free. */
void* host_aligned_alloc(size_t alignment, size_t size);
void host_aligned_free(void* p);

/* Reports an unhandled crash (the faulting address and a call stack as
 * module+offset) on stderr before the process ends. */
void host_install_crash_handler(void);

/* Asks the process to leave cleanly on SIGTERM and SIGINT (Ctrl-C, Ctrl-Break,
 * closing the console and shutting down on Windows): host_exit_requested turns
 * true, and the game thread leaves at its next frame. A process that doesn't
 * leave within a few seconds is ended. Call it after the graphics library
 * starts, which sets handlers of its own. */
void host_install_exit_handler(void);
bool host_exit_requested(void);

/* The size of the pages host_pages_protect works on: 16 KB on Apple
 * silicon, 4 KB everywhere else the port runs. */
#if defined(__APPLE__) && defined(__aarch64__)
#define HOST_PAGE_SIZE 16384u
#else
#define HOST_PAGE_SIZE 4096u
#endif

/* Write watching, for rollback (track.c): makes whole pages read-only or
 * writable again, and routes a write to a read-only page to `handler`, which
 * returns true when it made the page writable (the write then happens) and
 * false for a fault that isn't its own. False where the platform can't. */
bool host_pages_protect(void* page, size_t len, bool writable);
bool host_write_faults_install(bool (*handler)(void* addr));

/* Makes one directory. True if it exists afterwards. */
bool host_mkdir(const char* path);

/* Sets an environment variable for getenv, unless it is already set. */
void host_setenv_default(const char* name, const char* value);

/* Sets an environment variable, or removes it when `value` is NULL. */
void host_setenv(const char* name, const char* value);

/* A helper program the game runs (restart.c): its stdout is a pipe the game
 * reads without waiting, its stdin is empty and its stderr is the game's. */
typedef struct HostProc HostProc;
/* Starts `argv[0]` (a path, or a name looked up on PATH) with `argv`, NULL
 * terminated. NULL if it can't start. */
HostProc* host_proc_start(const char* const* argv);
/* Reads what the program has written so far, up to `cap` bytes: the count, 0
 * when nothing is waiting, -1 once it has closed its stdout. */
int host_proc_read(HostProc* proc, char* buf, size_t cap);
/* Stops the program if it is still running, and frees `proc`. */
void host_proc_close(HostProc* proc);

/* Sleeps for approximately `ms` milliseconds. */
void host_sleep_ms(unsigned ms);

/* Replaces the running game with `exe` started with `argv` (NULL terminated)
 * and the current environment. Returns only if that failed. */
void host_reexec(const char* exe, char* const* argv);

#endif
