/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Where the port keeps its pack, mods and cache. */
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"

static char* format(const char* fmt, const char* a, const char* b)
{
    size_t size = strlen(fmt) + strlen(a) + (b != NULL ? strlen(b) : 0) + 1;
    char* out = malloc(size);
    if (out == NULL) {
        abort();
    }
    snprintf(out, size, fmt, a, b != NULL ? b : "");
    return out;
}

static const char* home(void)
{
    const char* home = getenv("HOME");
    return home != NULL ? home : ".";
}

/* $XDG_DATA_HOME/tgg-melee/<name>, else ~/.local/share/tgg-melee/<name> */
static char* data_path(const char* name)
{
    const char* xdg = getenv("XDG_DATA_HOME");
    if (xdg != NULL && xdg[0] != '\0') {
        return format("%s/tgg-melee/%s", xdg, name);
    }
    char* base = format("%s/.local/share/tgg-melee/", home(), NULL);
    char* path = format("%s%s", base, name);
    free(base);
    return path;
}

/* A file beside the executable */
static char* sibling(const char* name)
{
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) {
        return format("%s", name, NULL);
    }
    exe[n] = '\0';
    char* slash = strrchr(exe, '/');
    if (slash != NULL) {
        slash[1] = '\0';
    }
    return format("%s%s", exe, name);
}

static const char* from_env(const char* env, char* (*make)(void))
{
    const char* value = getenv(env);
    if (value != NULL && value[0] != '\0') {
        return value;
    }
    return make();
}

static char* make_types(void)
{
    static char* path;
    if (path == NULL) {
        path = sibling("types.bin");
    }
    return path;
}

static char* make_symbols(void)
{
    static char* path;
    if (path == NULL) {
        path = sibling("dat_symbols.txt");
    }
    return path;
}

static char* make_pack(void)
{
    static char* path;
    if (path == NULL) {
        path = data_path("native.pack");
    }
    return path;
}

static char* make_mods(void)
{
    static char* path;
    if (path == NULL) {
        path = data_path("mods");
    }
    return path;
}

static char* make_cache(void)
{
    static char* path;
    if (path == NULL) {
        const char* xdg = getenv("XDG_CACHE_HOME");
        if (xdg != NULL && xdg[0] != '\0') {
            path = format("%s/tgg-melee", xdg, NULL);
        } else {
            path = format("%s/.cache/tgg-melee", home(), NULL);
        }
    }
    return path;
}

const char* host_types_path(void)
{
    return from_env("TGG_TYPES", make_types);
}

const char* host_symbols_path(void)
{
    return from_env("TGG_SYMBOLS", make_symbols);
}

const char* host_pack_path(void)
{
    return from_env("TGG_NATIVE_PACK", make_pack);
}

const char* host_mods_dir(void)
{
    return from_env("TGG_MODS_DIR", make_mods);
}

const char* host_cache_dir(void)
{
    return from_env("TGG_CACHE_DIR", make_cache);
}

bool host_mkdirs_for(const char* file)
{
    const char* slash = strrchr(file, '/');
    if (slash == NULL || slash == file) {
        return true;
    }
    char* dir = strndup(file, (size_t) (slash - file));
    bool ok = dir != NULL && host_mkdirs(dir);
    free(dir);
    return ok;
}

bool host_mkdirs(const char* path)
{
    char* copy = strdup(path);
    if (copy == NULL) {
        return false;
    }
    for (char* p = copy + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(copy, 0777) != 0 && errno != EEXIST) {
                free(copy);
                return false;
            }
            *p = '/';
        }
    }
    bool ok = mkdir(copy, 0777) == 0 || errno == EEXIST;
    free(copy);
    return ok;
}
