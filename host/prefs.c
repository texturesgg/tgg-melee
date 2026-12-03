/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Port-level user preferences (fullscreen, master volume), stored in
 * prefs.json beside settings.json in the port's data directory. JSON I/O and
 * atomic persistence live in host/support.
 */
#include "host.h"
#include "support/tgg_support.h"

#include <dolphin/vi.h>
#include <stdlib.h>

static int g_fullscreen;
static int g_volume = 100;
static int g_loaded;

static int clamp_volume(int v)
{
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

static void save_prefs(void)
{
    if (host_headless() && getenv("TGG_PREFS") == NULL) {
        return;
    }
    tgg_support_prefs_save(host_prefs_path(), g_fullscreen, g_volume);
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
    int32_t fs = 0;
    int32_t vol = 100;
    if (tgg_support_prefs_load(host_prefs_path(), &fs, &vol)) {
        g_fullscreen = fs != 0 ? 1 : 0;
        g_volume = clamp_volume((int) vol);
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
