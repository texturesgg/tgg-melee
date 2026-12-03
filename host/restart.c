/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg/restart.h: restarting into a mod profile.
 *
 * Subprocess line streaming, JSON parsing, trust lists, and environment
 * save/restore plans live in host/support; this thin C layer owns argv and
 * host_reexec().
 */
#include "host.h"
#include "platform.h"
#include "support/tgg_support.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/restart.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(tgg_restart_status) == sizeof(TggSupportRestartStatus) &&
                   offsetof(tgg_restart_status, state) == offsetof(TggSupportRestartStatus, state) &&
                   offsetof(tgg_restart_status, step) == offsetof(TggSupportRestartStatus, step) &&
                   offsetof(tgg_restart_status, steps) == offsetof(TggSupportRestartStatus, steps) &&
                   offsetof(tgg_restart_status, bytes) == offsetof(TggSupportRestartStatus, bytes) &&
                   offsetof(tgg_restart_status, total) == offsetof(TggSupportRestartStatus, total) &&
                   offsetof(tgg_restart_status, label) == offsetof(TggSupportRestartStatus, label) &&
                   offsetof(tgg_restart_status, trust) == offsetof(TggSupportRestartStatus, trust) &&
                   offsetof(tgg_restart_status, message) == offsetof(TggSupportRestartStatus, message),
               "TggSupportRestartStatus must match tgg_restart_status layout");

static int g_argc;
static char** g_argv;

void host_restart_args(int argc, char** argv)
{
    g_argc = argc;
    g_argv = argv;
}

/* Replace this game with `exe`, given the same arguments */
static void relaunch(const char* exe)
{
    char** argv = calloc((size_t) g_argc + 1, sizeof *argv);
    if (argv == NULL) {
        return;
    }
    argv[0] = (char*) exe;
    for (int i = 1; i < g_argc; i++) {
        argv[i] = g_argv[i];
    }
    fflush(NULL);
    host_companion_restarting();
    host_reexec(exe, argv);
    free(argv);
}

int tgg_restart_with(const char* mod, const char* source, const char* then)
{
    return (int) tgg_support_restart_with(mod, source, then);
}

void tgg_restart_poll(tgg_restart_status* status)
{
    tgg_support_restart_poll((TggSupportRestartStatus*) status, host_setenv, relaunch);
}

int tgg_restart_trust(int yes, int remember)
{
    return (int) tgg_support_restart_trust(yes, remember);
}

void tgg_restart_cancel(void)
{
    tgg_support_restart_cancel();
}

const char* tgg_restarted(const char* mod)
{
    const char* by = getenv("TGG_RESTARTED_BY");
    if (mod == NULL || by == NULL || strcmp(by, mod) != 0) {
        return NULL;
    }
    const char* then = getenv("TGG_RESTARTED_THEN");
    return then != NULL ? then : "";
}

int tgg_restart_back(void)
{
    return (int) tgg_support_restart_back(host_setenv, relaunch);
}
