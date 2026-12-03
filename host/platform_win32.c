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

bool host_pages_protect(void* page, size_t len, bool writable)
{
    if (len == 0) {
        return true;
    }
    const DWORD prot = writable ? PAGE_READWRITE : PAGE_READONLY;
    DWORD old_prot = 0;
    if (VirtualProtect(page, len, prot, &old_prot)) {
        return true;
    }
    /* If the range crosses a Windows allocation/section boundary, protect
     * each contiguous region separately. */
    uint8_t* p = (uint8_t*) page;
    size_t rem = len;
    while (rem > 0) {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery(p, &mbi, sizeof mbi) == 0) {
            return false;
        }
        const uint8_t* region_end = (const uint8_t*) mbi.BaseAddress + mbi.RegionSize;
        if (region_end <= p) {
            return false;
        }
        size_t chunk = (size_t) (region_end - p);
        if (chunk > rem) {
            chunk = rem;
        }
        if (!VirtualProtect(p, chunk, prot, &old_prot)) {
            return false;
        }
        p += chunk;
        rem -= chunk;
    }
    return true;
}

static bool (*g_write_fault)(void* addr);
static PVOID g_veh_handle;

static LONG WINAPI on_write_fault(EXCEPTION_POINTERS* info)
{
    const EXCEPTION_RECORD* rec = info->ExceptionRecord;
    /* ExceptionInformation[0]: 0 = read, 1 = write, 8 = execute.
     * Handle only write access violations on watched pages. */
    if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2 &&
        rec->ExceptionInformation[0] == 1 && g_write_fault != NULL &&
        g_write_fault((void*) rec->ExceptionInformation[1]))
    {
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

bool host_write_faults_install(bool (*handler)(void* addr))
{
    g_write_fault = handler;
    if (g_veh_handle != NULL) {
        return true;
    }
    /* First = 1 so watched-page write faults are handled before SEH / crash_filter */
    g_veh_handle = AddVectoredExceptionHandler(1, on_write_fault);
    return g_veh_handle != NULL;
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
            MEMORY_BASIC_INFORMATION mbi;
            if (ctx.Rsp == 0 ||
                VirtualQuery((LPCVOID) ctx.Rsp, &mbi, sizeof mbi) == 0 ||
                mbi.State != MEM_COMMIT ||
                (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0 ||
                ctx.Rsp < (DWORD64) mbi.BaseAddress ||
                (DWORD64) mbi.BaseAddress + mbi.RegionSize - ctx.Rsp < sizeof(DWORD64))
            {
                break;
            }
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

void host_setenv(const char* name, const char* value)
{
    _putenv_s(name, value != NULL ? value : "");
}

/* `args` as one command line, each quoted the way the C runtime splits them */
static char* command_line(const char* const* args)
{
    size_t cap = 1;
    for (int i = 0; args[i] != NULL; i++) {
        cap += 2 * strlen(args[i]) + 3;
    }
    char* line = malloc(cap);
    if (line == NULL) {
        return NULL;
    }
    char* out = line;
    for (int i = 0; args[i] != NULL; i++) {
        if (i > 0) {
            *out++ = ' ';
        }
        *out++ = '"';
        size_t slashes = 0;
        for (const char* p = args[i]; *p != '\0'; p++) {
            if (*p == '\\') {
                slashes++;
            } else if (*p == '"') {
                for (size_t s = 0; s < slashes + 1; s++) {
                    *out++ = '\\';
                }
                slashes = 0;
            } else {
                slashes = 0;
            }
            *out++ = *p;
        }
        for (size_t s = 0; s < slashes; s++) {
            *out++ = '\\'; /* backslashes before the closing quote */
        }
        *out++ = '"';
    }
    *out = '\0';
    return line;
}

struct HostProc {
    HANDLE process;
    HANDLE out;
};

HostProc* host_proc_start(const char* const* argv)
{
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    HANDLE read_end, write_end;
    if (!CreatePipe(&read_end, &write_end, &inherit, 0)) {
        return NULL;
    }
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                             OPEN_EXISTING, 0, NULL);
    STARTUPINFOA start = {0};
    start.cb = sizeof start;
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = nul;
    start.hStdOutput = write_end;
    start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION info;
    char* line = command_line(argv);
    const BOOL ok = line != NULL && CreateProcessA(NULL, line, NULL, NULL, TRUE,
                                                   CREATE_NO_WINDOW, NULL, NULL, &start, &info);
    free(line);
    CloseHandle(write_end);
    if (nul != INVALID_HANDLE_VALUE) {
        CloseHandle(nul);
    }
    if (!ok) {
        CloseHandle(read_end);
        return NULL;
    }
    CloseHandle(info.hThread);
    HostProc* proc = malloc(sizeof *proc);
    if (proc == NULL) {
        TerminateProcess(info.hProcess, 1);
        CloseHandle(info.hProcess);
        CloseHandle(read_end);
        return NULL;
    }
    proc->process = info.hProcess;
    proc->out = read_end;
    return proc;
}

int host_proc_read(HostProc* proc, char* buf, size_t cap)
{
    DWORD waiting = 0;
    if (!PeekNamedPipe(proc->out, NULL, 0, NULL, &waiting, NULL)) {
        return -1; /* broken pipe: the program closed its stdout */
    }
    if (waiting == 0) {
        return 0;
    }
    DWORD n = 0;
    if (!ReadFile(proc->out, buf, waiting < cap ? waiting : (DWORD) cap, &n, NULL)) {
        return -1;
    }
    return (int) n;
}

void host_proc_close(HostProc* proc)
{
    if (proc == NULL) {
        return;
    }
    CloseHandle(proc->out);
    if (WaitForSingleObject(proc->process, 0) == WAIT_TIMEOUT) {
        TerminateProcess(proc->process, 1);
    }
    CloseHandle(proc->process);
    free(proc);
}

void host_sleep_ms(unsigned ms)
{
    Sleep((DWORD) ms);
}

/* Windows can't replace a running process: start the new one, then end this */
void host_reexec(const char* exe, char* const* argv)
{
    const char** args = malloc(sizeof *args * 64);
    if (args == NULL) {
        return;
    }
    int n = 0;
    args[n++] = exe;
    for (int i = 1; argv[i] != NULL && n < 63; i++) {
        args[n++] = argv[i];
    }
    args[n] = NULL;
    char* line = command_line(args);
    free(args);
    STARTUPINFOA start = {0};
    start.cb = sizeof start;
    PROCESS_INFORMATION info;
    if (line != NULL && CreateProcessA(exe, line, NULL, NULL, FALSE, 0, NULL, NULL, &start, &info)) {
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
        free(line);
        ExitProcess(0);
    }
    free(line);
}
