/* SPDX-License-Identifier: GPL-3.0-or-later */
/* host/platform.h on Windows. */
#include "platform.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

HostMapStatus host_map_file(const char* path, const uint8_t** base, size_t* size)
{
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_FILE_NOT_FOUND ||
                       GetLastError() == ERROR_PATH_NOT_FOUND
                   ? HOST_MAP_MISSING
                   : HOST_MAP_FAILED;
    }
    LARGE_INTEGER length;
    if (!GetFileSizeEx(file, &length) || length.QuadPart == 0) {
        CloseHandle(file);
        return HOST_MAP_FAILED;
    }
    HANDLE mapping = CreateFileMappingA(file, NULL, PAGE_READONLY, 0, 0, NULL);
    CloseHandle(file);
    if (mapping == NULL) {
        return HOST_MAP_FAILED;
    }
    void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(mapping);
    if (view == NULL) {
        return HOST_MAP_FAILED;
    }
    *base = view;
    *size = (size_t) length.QuadPart;
    return HOST_MAP_OK;
}

void host_unmap_file(const uint8_t* base, size_t size)
{
    (void) size;
    UnmapViewOfFile(base);
}

size_t host_cpu_count(void)
{
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwNumberOfProcessors > 0 ? info.dwNumberOfProcessors : 1;
}

char* host_exe_dir(void)
{
    char exe[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe, sizeof(exe));
    if (n == 0 || n >= sizeof(exe)) {
        return NULL;
    }
    for (char* p = exe; *p != '\0'; p++) {
        if (*p == '\\') {
            *p = '/';
        }
    }
    char* slash = strrchr(exe, '/');
    if (slash == NULL) {
        return NULL;
    }
    slash[1] = '\0';
    return _strdup(exe);
}

bool host_mkdir(const char* path)
{
    return CreateDirectoryA(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

void host_setenv_default(const char* name, const char* value)
{
    if (getenv(name) == NULL) {
        _putenv_s(name, value);
    }
}

/* Write watching isn't done on Windows yet: rollback saves whole states */
bool host_pages_protect(void* page, size_t len, bool writable)
{
    (void) page;
    (void) len;
    (void) writable;
    return false;
}

bool host_write_faults_install(bool (*handler)(void* addr))
{
    (void) handler;
    return false;
}

void* host_aligned_alloc(size_t alignment, size_t size)
{
    return _aligned_malloc(size, alignment);
}

void host_aligned_free(void* p)
{
    _aligned_free(p);
}

static void print_stack(CONTEXT ctx)
{
    /* Unwinds with the tables MinGW writes (.pdata), so frames show as
     * module+offset for addr2line */
    for (int frame = 0; frame < 48 && ctx.Rip != 0; frame++) {
        HMODULE module = NULL;
        char path[MAX_PATH] = "?";
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR) ctx.Rip, &module);
        if (module != NULL) {
            GetModuleFileNameA(module, path, sizeof(path));
        }
        const char* name = strrchr(path, '\\');
        fprintf(stderr, "  #%-2d %p  %s+0x%llx\n", frame, (void*) ctx.Rip,
                name != NULL ? name + 1 : path,
                (unsigned long long) (ctx.Rip - (DWORD64) module));
        DWORD64 base = 0;
        PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(ctx.Rip, &base, NULL);
        if (entry == NULL) {
            ctx.Rip = *(DWORD64*) ctx.Rsp;
            ctx.Rsp += 8;
        } else {
            void* handler_data;
            DWORD64 frame_base;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, ctx.Rip, entry, &ctx,
                             &handler_data, &frame_base, NULL);
        }
    }
    fflush(stderr);
}

static void abort_handler(int sig)
{
    (void) sig;
    CONTEXT ctx;
    RtlCaptureContext(&ctx);
    fprintf(stderr, "tgg-melee: abort\n");
    print_stack(ctx);
    _exit(134);
}

static LONG WINAPI crash_filter(EXCEPTION_POINTERS* info)
{
    const EXCEPTION_RECORD* rec = info->ExceptionRecord;
    fprintf(stderr, "tgg-melee: crash: exception %08lx at %p", rec->ExceptionCode,
            rec->ExceptionAddress);
    if ((rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION ||
         rec->ExceptionCode == EXCEPTION_IN_PAGE_ERROR) &&
        rec->NumberParameters >= 2)
    {
        const char* what[] = { "reading", "writing", "executing" };
        fprintf(stderr, " (%s %p)", what[rec->ExceptionInformation[0] % 3],
                (void*) rec->ExceptionInformation[1]);
    }
    fprintf(stderr, "\n");
    print_stack(*info->ContextRecord);
    return EXCEPTION_CONTINUE_SEARCH;
}

void host_install_crash_handler(void)
{
    SetUnhandledExceptionFilter(crash_filter);
    signal(SIGABRT, abort_handler);
}

static volatile LONG g_exit_requested;

/* Runs on a thread of its own. A console close or logoff ends the process when
 * this returns, so it waits for the game thread to leave, and ends the process
 * itself if it doesn't. */
static BOOL WINAPI on_console_event(DWORD event)
{
    switch (event) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        if (InterlockedExchange(&g_exit_requested, 1) != 0) {
            _exit(1); /* asked twice */
        }
        Sleep(3000);
        _exit(1);
    default:
        return FALSE;
    }
}

void host_install_exit_handler(void)
{
    SetConsoleCtrlHandler(on_console_event, TRUE);
}

bool host_exit_requested(void)
{
    return g_exit_requested != 0;
}
