/* SPDX-License-Identifier: GPL-3.0-or-later */
/* host/platform.h on Linux, macOS and other POSIX systems. */
#include "platform.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

HostMapStatus host_map_file(const char* path, const uint8_t** base, size_t* size)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0) {
        return HOST_MAP_MISSING;
    }
    if (fstat(fd, &st) != 0 || st.st_size == 0) {
        close(fd);
        return HOST_MAP_FAILED;
    }
    void* map = mmap(NULL, (size_t) st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) {
        return HOST_MAP_FAILED;
    }
    *base = map;
    *size = (size_t) st.st_size;
    return HOST_MAP_OK;
}

void host_unmap_file(const uint8_t* base, size_t size)
{
    munmap((void*) base, size);
}

size_t host_cpu_count(void)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (size_t) n : 1;
}

char* host_exe_dir(void)
{
    char exe[PATH_MAX];
#ifdef __APPLE__
    char link[PATH_MAX];
    uint32_t link_size = sizeof link;
    if (_NSGetExecutablePath(link, &link_size) != 0 || realpath(link, exe) == NULL) {
        return NULL;
    }
#else
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) {
        return NULL;
    }
    exe[n] = '\0';
#endif
    char* slash = strrchr(exe, '/');
    if (slash == NULL) {
        return NULL;
    }
    slash[1] = '\0';
    return strdup(exe);
}

bool host_mkdir(const char* path)
{
    return mkdir(path, 0777) == 0 || errno == EEXIST;
}

void host_setenv_default(const char* name, const char* value)
{
    setenv(name, value, 0);
}

void* host_aligned_alloc(size_t alignment, size_t size)
{
    return aligned_alloc(alignment, (size + alignment - 1) & ~(alignment - 1));
}

void host_aligned_free(void* p)
{
    free(p);
}

bool host_pages_protect(void* page, size_t len, bool writable)
{
    return mprotect(page, len, writable ? PROT_READ | PROT_WRITE : PROT_READ) == 0;
}

static bool (*g_write_fault)(void* addr);

static void on_segv(int sig, siginfo_t* info, void* context)
{
    (void) context;
    if (g_write_fault != NULL && g_write_fault(info->si_addr)) {
        return;
    }
    /* Not a watched page: the fault again, with the default action (a core) */
    signal(sig, SIG_DFL);
}

bool host_write_faults_install(bool (*handler)(void* addr))
{
    g_write_fault = handler;
    struct sigaction action;
    memset(&action, 0, sizeof action);
    sigemptyset(&action.sa_mask);
    action.sa_sigaction = on_segv;
    /* Do not set SA_NODEFER: a secondary fault inside on_segv must terminate
     * with the default action instead of re-entering and deadlocking on tk.lock. */
    action.sa_flags = SA_SIGINFO;
#ifdef __APPLE__
    /* macOS reports a write to a read-only page as SIGBUS */
    sigaddset(&action.sa_mask, SIGSEGV);
    sigaddset(&action.sa_mask, SIGBUS);
    if (sigaction(SIGBUS, &action, NULL) != 0) {
        return false;
    }
#endif
    return sigaction(SIGSEGV, &action, NULL) == 0;
}

void host_install_crash_handler(void)
{
    /* The system's core dump says more than a handler would */
}

static volatile sig_atomic_t g_exit_signal;

static void on_exit_signal(int sig)
{
    if (g_exit_signal != 0) {
        _exit(128 + sig); /* asked twice */
    }
    g_exit_signal = sig;
    /* The game thread leaves at its next frame; if it is somewhere that
     * never gets there, this ends the process. */
    alarm(3);
}

static void on_exit_alarm(int sig)
{
    (void) sig;
    _exit(128 + g_exit_signal);
}

void host_install_exit_handler(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof action);
    sigemptyset(&action.sa_mask);
    action.sa_handler = on_exit_signal;
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    action.sa_handler = on_exit_alarm;
    sigaction(SIGALRM, &action, NULL);
}

bool host_exit_requested(void)
{
    return g_exit_signal != 0;
}

void host_setenv(const char* name, const char* value)
{
    if (value != NULL) {
        setenv(name, value, 1);
    } else {
        unsetenv(name);
    }
}

extern char** environ;

struct HostProc {
    pid_t pid;
    int out;
};

HostProc* host_proc_start(const char* const* argv)
{
    int pipes[2];
    if (pipe(pipes) != 0) {
        return NULL;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, pipes[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions, pipes[0]);
    posix_spawn_file_actions_addclose(&actions, pipes[1]);
    pid_t pid;
    const int failed = posix_spawnp(&pid, argv[0], &actions, NULL, (char* const*) argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(pipes[1]);
    if (failed != 0) {
        close(pipes[0]);
        return NULL;
    }
    fcntl(pipes[0], F_SETFL, fcntl(pipes[0], F_GETFL) | O_NONBLOCK);
    fcntl(pipes[0], F_SETFD, FD_CLOEXEC);
    HostProc* proc = malloc(sizeof *proc);
    if (proc == NULL) {
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);
        close(pipes[0]);
        return NULL;
    }
    proc->pid = pid;
    proc->out = pipes[0];
    return proc;
}

int host_proc_read(HostProc* proc, char* buf, size_t cap)
{
    const ssize_t n = read(proc->out, buf, cap);
    if (n > 0) {
        return (int) n;
    }
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        return 0;
    }
    return -1;
}

void host_proc_close(HostProc* proc)
{
    if (proc == NULL) {
        return;
    }
    close(proc->out);
    if (waitpid(proc->pid, NULL, WNOHANG) == 0) {
        kill(proc->pid, SIGTERM);
        waitpid(proc->pid, NULL, 0);
    }
    free(proc);
}

void host_sleep_ms(unsigned ms)
{
    struct timespec req = {
        .tv_sec = (time_t) (ms / 1000u),
        .tv_nsec = (long) ((ms % 1000u) * 1000000u),
    };
    while (nanosleep(&req, &req) == -1 && errno == EINTR) {
    }
}

void host_reexec(const char* exe, char* const* argv)
{
    execv(exe, argv);
}
