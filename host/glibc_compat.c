/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Lets a release build run on glibc 2.34 and later (TGG_PORTABLE).
 *
 * The port builds against a current glibc, which gives some functions new
 * symbol versions an older glibc doesn't have. The link wraps each of them
 * (-Wl,--wrap=<name>, CMakeLists.txt), so every call, prebuilt libraries'
 * included, comes here and goes on to the oldest version of the same
 * function. Functions that are new outright are defined here: glibc 2.36's
 * arc4random, 2.38's strlcpy family, and 2.39's pidfd functions, which go to
 * the system's when it has them. mods/include/tgg/internal/glibc.h does the same for
 * mods, by symbol version alone.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/random.h>
#include <wchar.h>

#if defined(__x86_64__)
#define GLIBC_BASE_VER "GLIBC_2.2.5"
#define GLIBC_ISOC99_VER "GLIBC_2.7"
#elif defined(__aarch64__)
#define GLIBC_BASE_VER "GLIBC_2.17"
#define GLIBC_ISOC99_VER "GLIBC_2.17"
#endif

#ifdef GLIBC_BASE_VER
#define PIN(ref, name, version) __asm__(".symver " #ref ", " #name "@" version)

/* libm: new versions in glibc 2.43 and 2.44 */
#define MATH1(type, name)                                                      \
    PIN(old_##name, name, GLIBC_BASE_VER);                                     \
    type old_##name(type);                                                     \
    type __wrap_##name(type);                                                  \
    type __wrap_##name(type x)                                                 \
    {                                                                          \
        return old_##name(x);                                                  \
    }
MATH1(float, acosf)
MATH1(float, acoshf)
MATH1(float, asinf)
MATH1(float, atanhf)
MATH1(float, coshf)
MATH1(float, log10f)
MATH1(float, sinhf)
MATH1(double, cosh)
MATH1(double, sinh)

PIN(old_atan2f, atan2f, GLIBC_BASE_VER);
float old_atan2f(float, float);
float __wrap_atan2f(float, float);
float __wrap_atan2f(float y, float x)
{
    return old_atan2f(y, x);
}

/* libc: glibc 2.38's headers send these to C23 versions (which also take
 * 0b prefixes) whenever _GNU_SOURCE is on */
#define STRTO(type, name, char_type)                                           \
    PIN(old_##name, name, GLIBC_BASE_VER);                                     \
    type old_##name(const char_type*, char_type**, int);                       \
    type __wrap___isoc23_##name(const char_type*, char_type**, int);           \
    type __wrap___isoc23_##name(const char_type* s, char_type** end, int base) \
    {                                                                          \
        return old_##name(s, end, base);                                       \
    }
STRTO(long, strtol, char)
STRTO(long long, strtoll, char)
STRTO(unsigned long, strtoul, char)
STRTO(unsigned long long, strtoull, char)
STRTO(long, wcstol, wchar_t)

PIN(old_vsscanf, __isoc99_vsscanf, GLIBC_ISOC99_VER);
int old_vsscanf(const char*, const char*, va_list);
PIN(old_vfscanf, __isoc99_vfscanf, GLIBC_ISOC99_VER);
int old_vfscanf(FILE*, const char*, va_list);

int __wrap___isoc23_vsscanf(const char*, const char*, va_list);
int __wrap___isoc23_vsscanf(const char* s, const char* format, va_list args)
{
    return old_vsscanf(s, format, args);
}

int __wrap___isoc23_sscanf(const char*, const char*, ...);
int __wrap___isoc23_sscanf(const char* s, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    int n = old_vsscanf(s, format, args);
    va_end(args);
    return n;
}

int __wrap___isoc23_fscanf(FILE*, const char*, ...);
int __wrap___isoc23_fscanf(FILE* f, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    int n = old_vfscanf(f, format, args);
    va_end(args);
    return n;
}
#else
/* Architectures without explicit .symver pinning pass through to __real_*. */
#define MATH1(type, name)                                                      \
    type __real_##name(type);                                                  \
    type __wrap_##name(type);                                                  \
    type __wrap_##name(type x)                                                 \
    {                                                                          \
        return __real_##name(x);                                               \
    }
MATH1(float, acosf)
MATH1(float, acoshf)
MATH1(float, asinf)
MATH1(float, atanhf)
MATH1(float, coshf)
MATH1(float, log10f)
MATH1(float, sinhf)
MATH1(double, cosh)
MATH1(double, sinh)

float __real_atan2f(float, float);
float __wrap_atan2f(float, float);
float __wrap_atan2f(float y, float x)
{
    return __real_atan2f(y, x);
}

#define STRTO(type, name, char_type)                                           \
    type __real___isoc23_##name(const char_type*, char_type**, int);           \
    type __wrap___isoc23_##name(const char_type*, char_type**, int);           \
    type __wrap___isoc23_##name(const char_type* s, char_type** end, int base) \
    {                                                                          \
        return __real___isoc23_##name(s, end, base);                           \
    }
STRTO(long, strtol, char)
STRTO(long long, strtoll, char)
STRTO(unsigned long, strtoul, char)
STRTO(unsigned long long, strtoull, char)
STRTO(long, wcstol, wchar_t)

int __real___isoc23_vsscanf(const char*, const char*, va_list);
int __wrap___isoc23_vsscanf(const char*, const char*, va_list);
int __wrap___isoc23_vsscanf(const char* s, const char* format, va_list args)
{
    return __real___isoc23_vsscanf(s, format, args);
}

int __wrap___isoc23_sscanf(const char*, const char*, ...);
int __wrap___isoc23_sscanf(const char* s, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    int n = __real___isoc23_vsscanf(s, format, args);
    va_end(args);
    return n;
}

int __wrap___isoc23_fscanf(FILE*, const char*, ...);
int __wrap___isoc23_fscanf(FILE* f, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    int n = vfscanf(f, format, args);
    va_end(args);
    return n;
}
#endif

/* glibc 2.38's strlcpy and strlcat, and their wide forms */
#define STRL(name, char_type)                                                  \
    size_t __wrap_##name##lcpy(char_type*, const char_type*, size_t);          \
    size_t __wrap_##name##lcpy(char_type* dst, const char_type* src, size_t n) \
    {                                                                          \
        size_t len = 0;                                                        \
        while (src[len] != 0) {                                                \
            len++;                                                             \
        }                                                                      \
        if (n > 0) {                                                           \
            size_t copy = len < n - 1 ? len : n - 1;                           \
            for (size_t i = 0; i < copy; i++) {                                \
                dst[i] = src[i];                                               \
            }                                                                  \
            dst[copy] = 0;                                                     \
        }                                                                      \
        return len;                                                            \
    }                                                                          \
    size_t __wrap_##name##lcat(char_type*, const char_type*, size_t);          \
    size_t __wrap_##name##lcat(char_type* dst, const char_type* src, size_t n) \
    {                                                                          \
        size_t used = 0;                                                       \
        while (used < n && dst[used] != 0) {                                   \
            used++;                                                            \
        }                                                                      \
        if (used == n) {                                                       \
            size_t len = 0;                                                    \
            while (src[len] != 0) {                                            \
                len++;                                                         \
            }                                                                  \
            return n + len;                                                    \
        }                                                                      \
        return used + __wrap_##name##lcpy(dst + used, src, n - used);          \
    }
STRL(str, char)
STRL(wcs, wchar_t)

/* glibc 2.36's arc4random, which the C++ runtime's std::random_device uses */
uint32_t __wrap_arc4random(void);
uint32_t __wrap_arc4random(void)
{
    uint32_t value = 0;
    size_t got = 0;
    while (got < sizeof value) {
        const ssize_t n = getrandom((uint8_t*) &value + got, sizeof value - got, 0);
        if (n > 0) {
            got += (size_t) n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            FILE* f = fopen("/dev/urandom", "rb");
            if (f != NULL) {
                const size_t r = fread((uint8_t*) &value + got, 1, sizeof value - got, f);
                fclose(f);
                if (r == sizeof value - got) {
                    return value;
                }
            }
            abort();
        }
    }
    return value;
}

/* glibc 2.39's pidfd_spawnp and pidfd_getpid, which Rust's std::process
 * calls when the C library has them: the system's, when it has them. */
int __wrap_pidfd_spawnp(int*, const char*, const void*, const void*, char* const[],
                        char* const[]);
int __wrap_pidfd_spawnp(int* pidfd, const char* file, const void* actions, const void* attr,
                        char* const argv[], char* const envp[])
{
    int (*real)(int*, const char*, const void*, const void*, char* const[], char* const[]) =
        (int (*)(int*, const char*, const void*, const void*, char* const[], char* const[]))
            dlsym(RTLD_DEFAULT, "pidfd_spawnp");
    return real != NULL ? real(pidfd, file, actions, attr, argv, envp) : ENOSYS;
}

int __wrap_pidfd_getpid(int);
int __wrap_pidfd_getpid(int pidfd)
{
    int (*real)(int) = (int (*)(int)) dlsym(RTLD_DEFAULT, "pidfd_getpid");
    if (real == NULL) {
        errno = ENOSYS;
        return -1;
    }
    return real(pidfd);
}
