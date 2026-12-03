/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg/restart.h: restarting into a mod profile.
 *
 * tgg_restart_with runs `tgg profile prepare <source> --machine` (core's
 * docs/mod-profiles.md), which prints JSON lines: plan, needs-trust,
 * progress, then done or error. A done line that needs a profile names the
 * game to start and the environment to start it with; the game sets that
 * environment and replaces itself with that game. It also leaves what it
 * changed in TGG_RETURN_*, so tgg_restart_back can start the player's own
 * game again with what it had, and with TGG_RESTARTED_* saying who asked.
 */
#include "host.h"
#include "platform.h"
#include "tgg_cli.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/restart.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define EXE_SUFFIX ".exe"
#else
#define EXE_SUFFIX ""
#endif

/* Between the TGG_RETURN_ENV entries: KEY=VALUE, or KEY for one that was unset */
#define SEP '\x1e'

static int g_argc;
static char** g_argv;

static HostProc* g_proc;
static tgg_restart_status g_status;
static char* g_line; /* what tgg has written that isn't a whole line yet */
static size_t g_line_len, g_line_cap;
static char g_source[1024];
static char g_mod[128];
static char g_then[256];
/* NEEDS_TRUST: the publishers' account ids, ", " between, in the order of
 * g_status.trust's names; what `tgg --trust` takes back on a yes */
static char g_trust_ids[sizeof ((tgg_restart_status*) 0)->trust];

void host_restart_args(int argc, char** argv)
{
    g_argc = argc;
    g_argv = argv;
}

static void fail(const char* message)
{
    host_proc_close(g_proc);
    g_proc = NULL;
    g_status.state = TGG_RESTART_FAILED;
    snprintf(g_status.message, sizeof g_status.message, "%s", message);
}

/* Start tgg on g_source, trusting each of the publisher account ids `publishers`
 * (", " between) */
static int start(const char* publishers, int remember)
{
    char* tgg = tgg_path();
    if (tgg == NULL) {
        return -1;
    }
    const char* argv[40] = {tgg, "profile", "prepare", g_source, "--machine"};
    int n = 5;
    char names[sizeof g_trust_ids];
    snprintf(names, sizeof names, "%s", publishers != NULL ? publishers : "");
    for (char* name = names; *name != '\0' && n < 36;) {
        char* sep = strstr(name, ", ");
        if (sep != NULL) {
            *sep = '\0';
        }
        argv[n++] = "--trust";
        argv[n++] = name;
        name = sep != NULL ? sep + 2 : name + strlen(name);
    }
    if (remember && publishers != NULL && publishers[0] != '\0') {
        argv[n++] = "--remember";
    }
    argv[n] = NULL;
    g_proc = host_proc_start(argv);
    free(tgg);
    g_line_len = 0;
    memset(&g_status, 0, sizeof g_status);
    if (g_proc == NULL) {
        g_status.state = TGG_RESTART_FAILED;
        snprintf(g_status.message, sizeof g_status.message,
                 "tgg has to be in the game's folder");
        return -1;
    }
    g_status.state = TGG_RESTART_WORKING;
    snprintf(g_status.label, sizeof g_status.label, "Checking the mods");
    return 0;
}

int tgg_restart_with(const char* mod, const char* source, const char* then)
{
    if (g_proc != NULL || mod == NULL || source == NULL) {
        return -1;
    }
    snprintf(g_mod, sizeof g_mod, "%s", mod);
    snprintf(g_source, sizeof g_source, "%s", source);
    snprintf(g_then, sizeof g_then, "%s", then != NULL ? then : "");
    return start(NULL, 0);
}

/* ---- Restarting ----------------------------------------------------------------- */

typedef struct text {
    char* s;
    size_t len, cap;
} text;

static void add(text* t, const char* s, size_t n)
{
    if (n > SIZE_MAX / 2 - t->len - 1) {
        return;
    }
    if (t->len + n + 1 > t->cap) {
        const size_t new_cap = (t->len + n + 1) * 2;
        char* grown = realloc(t->s, new_cap);
        if (grown == NULL) {
            return;
        }
        t->s = grown;
        t->cap = new_cap;
    }
    memcpy(t->s + t->len, s, n);
    t->len += n;
    t->s[t->len] = '\0';
}

/* Set `name` to `value` (NULL unsets), keeping what it was in `saved` */
static void change(text* saved, const char* name, const char* value)
{
    const char* was = getenv(name);
    if (saved->len > 0) {
        add(saved, (char[]) {SEP}, 1);
    }
    add(saved, name, strlen(name));
    if (was != NULL) {
        add(saved, "=", 1);
        add(saved, was, strlen(was));
    }
    host_setenv(name, value);
}

/* This game's own executable */
static char* own_exe(void)
{
    char* dir = host_exe_dir();
    if (dir == NULL) {
        return NULL;
    }
    const size_t n = strlen(dir) + sizeof "tgg-melee" EXE_SUFFIX;
    char* path = malloc(n);
    if (path != NULL) {
        snprintf(path, n, "%stgg-melee" EXE_SUFFIX, dir);
    }
    free(dir);
    return path;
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

static void restart_into(const jval* done)
{
    const char* exe = jstr(jget(done, "port"), "executable");
    char* back = own_exe();
    if (exe == NULL || back == NULL) {
        free(back);
        fail("tgg didn't say which game to start");
        return;
    }
    text saved = {0};
    const jval* env = jget(done, "env");
    for (const jval* m = env != NULL ? env->child : NULL; m != NULL; m = m->next) {
        if (m->type == J_STR) {
            change(&saved, m->key, m->str);
        }
    }
    const size_t n = strlen(g_source);
    const int replay = n > 4 && strcmp(g_source + n - 4, ".slp") == 0;
    change(&saved, "TGG_REPLAY_PLAYER_FILE", replay ? g_source : NULL);
    change(&saved, "TGG_SKIP_INTRO", "1");
    host_setenv("TGG_RESTARTED_BY", NULL);
    host_setenv("TGG_RESTARTED_THEN", NULL);
    host_setenv("TGG_RETURN_EXE", back);
    host_setenv("TGG_RETURN_BY", g_mod);
    host_setenv("TGG_RETURN_THEN", g_then);
    host_setenv("TGG_RETURN_ENV", saved.s != NULL ? saved.s : "");
    free(saved.s);
    free(back);
    host_proc_close(g_proc);
    g_proc = NULL;
    relaunch(exe);
    fail("couldn't start the game tgg prepared");
}

/* One line tgg wrote */
static void line(const char* s)
{
    const char* p = s;
    jval* v = jparse(&p, 0);
    const char* event = jstr(v, "event");
    if (event == NULL) {
        jfree(v);
        return;
    }
    if (strcmp(event, "progress") == 0) {
        g_status.step = (int) jnum(v, "step");
        g_status.steps = (int) jnum(v, "steps");
        g_status.bytes = jnum(v, "bytes");
        g_status.total = jnum(v, "total");
        const char* label = jstr(v, "label");
        snprintf(g_status.label, sizeof g_status.label, "%s", label != NULL ? label : "");
    } else if (strcmp(event, "needs-trust") == 0) {
        g_status.state = TGG_RESTART_NEEDS_TRUST;
        g_status.trust[0] = '\0';
        g_trust_ids[0] = '\0';
        const jval* list = jget(v, "publishers");
        for (const jval* m = list != NULL ? list->child : NULL; m != NULL; m = m->next) {
            const char* name = jstr(m, "name");
            /* A tgg from before account ids names publishers alone */
            const char* id = jstr(m, "id") != NULL ? jstr(m, "id") : name;
            if (name == NULL || id == NULL) {
                continue;
            }
            const size_t used = strlen(g_status.trust);
            snprintf(g_status.trust + used, sizeof g_status.trust - used, "%s%s",
                     used > 0 ? ", " : "", name);
            const size_t used_ids = strlen(g_trust_ids);
            snprintf(g_trust_ids + used_ids, sizeof g_trust_ids - used_ids, "%s%s",
                     used_ids > 0 ? ", " : "", id);
        }
    } else if (strcmp(event, "error") == 0) {
        const char* message = jstr(v, "message");
        fail(message != NULL ? message : "tgg couldn't download it");
    } else if (strcmp(event, "done") == 0) {
        const char* fit = jstr(v, "fit");
        if (fit != NULL && strcmp(fit, "as-installed") == 0) {
            host_proc_close(g_proc);
            g_proc = NULL;
            g_status.state = TGG_RESTART_NOT_NEEDED;
        } else {
            restart_into(v);
        }
    }
    jfree(v);
}

void tgg_restart_poll(tgg_restart_status* status)
{
    while (g_proc != NULL) {
        char buf[4096];
        const int n = host_proc_read(g_proc, buf, sizeof buf);
        if (n == 0) {
            break;
        }
        if (n < 0) {
            if (g_status.state == TGG_RESTART_WORKING) {
                fail("tgg stopped before it was done");
            } else {
                host_proc_close(g_proc); /* after needs-trust */
                g_proc = NULL;
            }
            break;
        }
        if ((size_t) n > SIZE_MAX / 2 - g_line_len - 1) {
            fail("out of memory");
            break;
        }
        if (g_line_len + (size_t) n + 1 > g_line_cap) {
            const size_t new_cap = (g_line_len + (size_t) n + 1) * 2;
            char* grown = realloc(g_line, new_cap);
            if (grown == NULL) {
                fail("out of memory");
                break;
            }
            g_line = grown;
            g_line_cap = new_cap;
        }
        memcpy(g_line + g_line_len, buf, (size_t) n);
        g_line_len += (size_t) n;
        g_line[g_line_len] = '\0';
        char* start_of = g_line;
        for (char* nl; g_proc != NULL && (nl = strchr(start_of, '\n')) != NULL;) {
            *nl = '\0';
            line(start_of);
            start_of = nl + 1;
        }
        if (g_proc == NULL) {
            g_line_len = 0;
            break;
        }
        g_line_len = strlen(start_of);
        memmove(g_line, start_of, g_line_len + 1);
    }
    if (status != NULL) {
        *status = g_status;
    }
}

int tgg_restart_trust(int yes, int remember)
{
    if (g_status.state != TGG_RESTART_NEEDS_TRUST) {
        return -1;
    }
    host_proc_close(g_proc);
    g_proc = NULL;
    if (!yes) {
        memset(&g_status, 0, sizeof g_status);
        return 0;
    }
    char publishers[sizeof g_trust_ids];
    snprintf(publishers, sizeof publishers, "%s", g_trust_ids);
    return start(publishers, remember);
}

void tgg_restart_cancel(void)
{
    host_proc_close(g_proc);
    g_proc = NULL;
    memset(&g_status, 0, sizeof g_status);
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
    const char* exe_env = getenv("TGG_RETURN_EXE");
    if (exe_env == NULL || exe_env[0] == '\0') {
        return -1;
    }
    char* exe = strdup(exe_env);
    char* by = strdup(getenv("TGG_RETURN_BY") != NULL ? getenv("TGG_RETURN_BY") : "");
    char* then = strdup(getenv("TGG_RETURN_THEN") != NULL ? getenv("TGG_RETURN_THEN") : "");
    char* saved = strdup(getenv("TGG_RETURN_ENV") != NULL ? getenv("TGG_RETURN_ENV") : "");
    if (exe == NULL || by == NULL || then == NULL || saved == NULL) {
        free(exe);
        free(by);
        free(then);
        free(saved);
        return -1;
    }
    /* What the profile game changed goes back to what it was */
    for (char* entry = saved; *entry != '\0';) {
        char* end = strchr(entry, SEP);
        if (end != NULL) {
            *end = '\0';
        }
        char* eq = strchr(entry, '=');
        if (eq != NULL) {
            *eq = '\0';
            host_setenv(entry, eq + 1);
        } else {
            host_setenv(entry, NULL);
        }
        entry = end != NULL ? end + 1 : entry + strlen(entry);
    }
    host_setenv("TGG_RETURN_EXE", NULL);
    host_setenv("TGG_RETURN_BY", NULL);
    host_setenv("TGG_RETURN_THEN", NULL);
    host_setenv("TGG_RETURN_ENV", NULL);
    host_setenv("TGG_RESTARTED_BY", by);
    host_setenv("TGG_RESTARTED_THEN", then);
    /* Straight back to where the player was, as the way there was */
    host_setenv("TGG_SKIP_INTRO", "1");
    relaunch(exe);
    free(exe);
    free(by);
    free(then);
    free(saved);
    return -1;
}
