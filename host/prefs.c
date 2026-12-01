/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Port-level user preferences (fullscreen, master volume), stored in
 * prefs.json beside settings.json in the port's data directory. Kept separate
 * from mods' settings.json so mod-set changes and 0-mod runs preserve them.
 */
#include "host.h"

#include <ctype.h>
#include <dolphin/vi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fullscreen;
static int g_volume = 100;
static int g_loaded;

static int clamp_volume(int v)
{
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

static const char* skip_ws(const char* p)
{
    while (*p != '\0' && isspace((unsigned char) *p)) {
        p++;
    }
    return p;
}

/* Finds a top-level JSON key ("key": <value>) and returns a pointer to the
 * value, or NULL if absent. */
static const char* find_json_value(const char* buf, const char* key)
{
    const size_t klen = strlen(key);
    const char* p = buf;
    while (*p != '\0') {
        if (*p == '"') {
            p++;
            const char* start = p;
            while (*p != '\0' && *p != '"') {
                if (*p == '\\' && p[1] != '\0') {
                    p++;
                }
                p++;
            }
            const size_t len = (size_t) (p - start);
            if (*p == '"') {
                p++;
            }
            const char* after = skip_ws(p);
            if (len == klen && memcmp(start, key, klen) == 0 && *after == ':') {
                return skip_ws(after + 1);
            }
            continue;
        }
        p++;
    }
    return NULL;
}

static void save_prefs(void)
{
    if (host_headless() && getenv("TGG_PREFS") == NULL) {
        return;
    }
    const char* path = host_prefs_path();
    if (path == NULL || path[0] == '\0') {
        return;
    }
    host_mkdirs_for(path);
    const size_t n = strlen(path) + 5;
    char* tmp = malloc(n);
    if (tmp == NULL) {
        return;
    }
    snprintf(tmp, n, "%s.tmp", path);
    FILE* f = fopen(tmp, "w");
    if (f == NULL) {
        free(tmp);
        return;
    }
    fprintf(f, "{\n  \"fullscreen\": %s,\n  \"volume\": %d\n}\n",
            g_fullscreen ? "true" : "false", g_volume);
    const int failed = fclose(f) != 0;
#ifdef _WIN32
    remove(path);
#endif
    if (failed || rename(tmp, path) != 0) {
        remove(tmp);
    }
    free(tmp);
}

void host_prefs_load(void)
{
    g_loaded = 1;
    g_fullscreen = 0;
    g_volume = 100;

    if (host_headless() && getenv("TGG_PREFS") == NULL) {
        host_audio_set_volume(1.0f);
        return;
    }
    const char* path = host_prefs_path();
    FILE* f = path != NULL ? fopen(path, "rb") : NULL;
    if (f != NULL) {
        char buf[4096];
        const size_t got = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[got] = '\0';

        const char* fs = find_json_value(buf, "fullscreen");
        if (fs != NULL) {
            if (strncmp(fs, "true", 4) == 0) {
                g_fullscreen = 1;
            } else if (strncmp(fs, "false", 5) == 0) {
                g_fullscreen = 0;
            }
        }
        const char* vol = find_json_value(buf, "volume");
        if (vol != NULL && (isdigit((unsigned char) *vol) || *vol == '-')) {
            g_volume = clamp_volume((int) strtol(vol, NULL, 10));
        }
    }
    host_audio_set_volume((float) g_volume / 100.0f);
}

int host_prefs_fullscreen(void)
{
    if (!g_loaded) {
        host_prefs_load();
    }
    return g_fullscreen;
}

void host_prefs_set_fullscreen(int on)
{
    if (!g_loaded) {
        host_prefs_load();
    }
    g_fullscreen = on ? 1 : 0;
    if (!host_headless()) {
        VISetWindowFullscreen(g_fullscreen != 0);
    }
    save_prefs();
}

int host_prefs_volume(void)
{
    if (!g_loaded) {
        host_prefs_load();
    }
    return g_volume;
}

void host_prefs_set_volume(int percent)
{
    if (!g_loaded) {
        host_prefs_load();
    }
    g_volume = clamp_volume(percent);
    host_audio_set_volume((float) g_volume / 100.0f);
    save_prefs();
}
