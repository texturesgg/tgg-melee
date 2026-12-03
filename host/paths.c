/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Where the port keeps its pack, mods and cache. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "convert/tgg_convert.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/files.h"
#include "platform.h"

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
#ifdef _WIN32
    if (home == NULL) {
        home = getenv("USERPROFILE");
    }
#endif
    return home != NULL ? home : ".";
}

/* $XDG_DATA_HOME/tgg-melee/<name>, else ~/.local/share/tgg-melee/<name>
 * (%LOCALAPPDATA%\tgg-melee on Windows, ~/Library/Application Support/tgg-melee
 * on macOS) */
static char* data_path(const char* name)
{
    const char* xdg = getenv("XDG_DATA_HOME");
    if (xdg != NULL && xdg[0] != '\0') {
        return format("%s/tgg-melee/%s", xdg, name);
    }
#ifdef _WIN32
    const char* local = getenv("LOCALAPPDATA");
    if (local != NULL && local[0] != '\0') {
        return format("%s/tgg-melee/%s", local, name);
    }
#endif
#ifdef __APPLE__
    char* base = format("%s/Library/Application Support/tgg-melee/", home(), NULL);
#else
    char* base = format("%s/.local/share/tgg-melee/", home(), NULL);
#endif
    char* path = format("%s%s", base, name);
    free(base);
    return path;
}

/* A file beside the executable */
static char* sibling(const char* name)
{
    char* dir = host_exe_dir();
    if (dir == NULL) {
        return format("%s", name, NULL);
    }
    char* path = format("%s%s", dir, name);
    free(dir);
    return path;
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

/* native-<version>-<fingerprint>.pack */
static char* pack_name(const TggConvert* ctx)
{
    char name[64];
    snprintf(name, sizeof name, "native-%u-%016llx.pack", (unsigned) tgg_convert_version(),
        (unsigned long long) tgg_convert_fingerprint(ctx));
    return data_path(name);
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
#ifdef _WIN32
        } else if (getenv("LOCALAPPDATA") != NULL) {
            path = format("%s/tgg-melee/cache", getenv("LOCALAPPDATA"), NULL);
#endif
#ifdef __APPLE__
        } else if (getenv("HOME") != NULL) {
            path = format("%s/Library/Caches/tgg-melee", home(), NULL);
#endif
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

const char* host_pack_path(const TggConvert* ctx)
{
    const char* value = getenv("TGG_NATIVE_PACK");
    if (value != NULL && value[0] != '\0') {
        return value;
    }
    static char* path;
    if (path == NULL) {
        path = pack_name(ctx);
    }
    return path;
}

bool host_pack_default(void)
{
    const char* value = getenv("TGG_NATIVE_PACK");
    return value == NULL || value[0] == '\0';
}

typedef struct {
    const char* keep; /* the current pack's file name */
} PruneCtx;

static void prune_one(const tgg_dir_entry* e, void* user)
{
    const PruneCtx* p = user;
    const size_t n = strlen(e->name);
    const bool pack = !e->is_dir && n > 5 && strcmp(e->name + n - 5, ".pack") == 0 &&
                      strncmp(e->name, "native", 6) == 0;
    if (!pack || strcmp(e->name, p->keep) == 0) {
        return;
    }
    char* path = data_path(e->name);
    if (remove(path) == 0) {
        printf("archives: removed %s, made by another converter or types\n", e->name);
    }
    free(path);
}

static bool is_sep(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

static const char* last_sep(const char* path)
{
    const char* last = NULL;
    for (const char* p = path; *p != '\0'; p++) {
        if (is_sep(*p)) {
            last = p;
        }
    }
    return last;
}

void host_packs_prune(const TggConvert* ctx)
{
    if (!host_pack_default()) {
        return;
    }
    const char* current = host_pack_path(ctx);
    const char* slash = last_sep(current);
    PruneCtx p = {slash != NULL ? slash + 1 : current};
    tgg_dir_list(host_data_dir(), prune_one, &p);
}

const char* host_mods_dir(void)
{
    return from_env("TGG_MODS_DIR", make_mods);
}

const char* host_cache_dir(void)
{
    return from_env("TGG_CACHE_DIR", make_cache);
}

const char* host_data_dir(void)
{
    static char* path;
    if (path == NULL) {
        path = data_path("");
    }
    return path;
}

bool host_mkdirs_for(const char* file)
{
    if (file == NULL) {
        return false;
    }
    const char* slash = last_sep(file);
    if (slash == NULL || slash == file) {
        return true;
    }
#ifdef _WIN32
    /* Don't try to mkdir a bare drive root like "C:" */
    if (slash - file == 2 && file[1] == ':') {
        return true;
    }
#endif
    char* dir = malloc((size_t) (slash - file) + 1);
    if (dir != NULL) {
        memcpy(dir, file, (size_t) (slash - file));
        dir[slash - file] = '\0';
    }
    bool ok = dir != NULL && host_mkdirs(dir);
    free(dir);
    return ok;
}

bool host_mkdirs(const char* path)
{
    if (path == NULL || path[0] == '\0') {
        return false;
    }
    char* copy = strdup(path);
    if (copy == NULL) {
        return false;
    }
    char* start = copy + 1;
#ifdef _WIN32
    /* Skip drive prefix ("C:\..." or "C:/...") so we never call mkdir("C:") */
    if (copy[0] != '\0' && copy[1] == ':') {
        start = copy + 2;
        if (is_sep(*start)) {
            start++;
        }
    }
#endif
    for (char* p = start; *p != '\0'; p++) {
        if (is_sep(*p)) {
            const char saved = *p;
            *p = '\0';
            if (p > copy && !is_sep(p[-1]) && !host_mkdir(copy)) {
                free(copy);
                return false;
            }
            *p = saved;
        }
    }
    const size_t len = strlen(copy);
    bool ok = true;
    if (len > 0 && !is_sep(copy[len - 1])
#ifdef _WIN32
        && !(len == 2 && copy[1] == ':')
#endif
    ) {
        ok = host_mkdir(copy);
    }
    free(copy);
    return ok;
}

/* tgg/files.h: the data folder, without its trailing '/' */
const char* tgg_data_dir(void)
{
    static char* path;
    if (path == NULL) {
        path = data_path("");
        const size_t n = strlen(path);
        if (n > 1 && is_sep(path[n - 1])) {
            path[n - 1] = '\0';
        }
    }
    return path;
}

static char* make_settings(void)
{
    static char* path;
    if (path == NULL) {
        path = data_path("settings.json");
    }
    return path;
}

const char* host_settings_path(void)
{
    return from_env("TGG_SETTINGS", make_settings);
}

static char* make_prefs(void)
{
    static char* path;
    if (path == NULL) {
        path = data_path("prefs.json");
    }
    return path;
}

const char* host_prefs_path(void)
{
    return from_env("TGG_PREFS", make_prefs);
}
