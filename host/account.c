/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg/account.h: a ticket for a textures.gg service, from `tgg account ticket
 * <service> --machine` (core's tgg-cli), which prints JSON lines: signin
 * (code, url) while a sign-in waits, then ticket (ticket, name) or error.
 */
#include "host.h"
#include "platform.h"
#include "tgg_cli.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/account.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HostProc* g_proc;
static tgg_account_status g_status;
static char g_line[4096]; /* what tgg has written that isn't a whole line yet */
static size_t g_line_len;

static int in_simulation(void)
{
    static int warned;
    if (!host_in_logic_frame) {
        return 0;
    }
    if (!warned) {
        warned = 1;
        fprintf(stderr, "account: tgg/account.h is for presentation code only\n");
    }
    return 1;
}

static void stop(void)
{
    host_proc_close(g_proc);
    g_proc = NULL;
    g_line_len = 0;
}

void host_account_close(void)
{
    stop();
    memset(&g_status, 0, sizeof g_status);
}

static void fail(const char* message)
{
    stop();
    g_status.state = TGG_ACCOUNT_FAILED;
    snprintf(g_status.message, sizeof g_status.message, "%s", message);
}

int tgg_account_ticket(const char* service)
{
    if (in_simulation() || g_proc != NULL || service == NULL || service[0] == '\0') {
        return -1;
    }
    static int atexit_added;
    if (!atexit_added) {
        atexit(host_account_close);
        atexit_added = 1;
    }
    char* tgg = tgg_path();
    if (tgg == NULL) {
        return -1;
    }
    const char* argv[] = {tgg, "account", "ticket", service, "--machine", NULL};
    g_proc = host_proc_start(argv);
    free(tgg);
    memset(&g_status, 0, sizeof g_status);
    g_line_len = 0;
    if (g_proc == NULL) {
        g_status.state = TGG_ACCOUNT_FAILED;
        snprintf(g_status.message, sizeof g_status.message,
                 "tgg has to be in the game's folder");
        return -1;
    }
    g_status.state = TGG_ACCOUNT_WORKING;
    return 0;
}

static void copy(char* dst, size_t size, const char* src)
{
    snprintf(dst, size, "%s", src != NULL ? src : "");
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
    if (strcmp(event, "signin") == 0) {
        g_status.state = TGG_ACCOUNT_SIGN_IN;
        copy(g_status.code, sizeof g_status.code, jstr(v, "code"));
        copy(g_status.url, sizeof g_status.url, jstr(v, "url"));
    } else if (strcmp(event, "ticket") == 0) {
        const char* ticket = jstr(v, "ticket");
        if (ticket == NULL || strlen(ticket) >= sizeof g_status.ticket) {
            fail("textures.gg sent back something the game can't use");
        } else {
            stop();
            g_status.state = TGG_ACCOUNT_DONE;
            copy(g_status.ticket, sizeof g_status.ticket, ticket);
            copy(g_status.name, sizeof g_status.name, jstr(v, "name"));
        }
    } else if (strcmp(event, "error") == 0) {
        const char* message = jstr(v, "message");
        fail(message != NULL ? message : "tgg couldn't sign you in");
    }
    jfree(v);
}

void tgg_account_poll(tgg_account_status* status)
{
    if (in_simulation()) {
        if (status != NULL) {
            memset(status, 0, sizeof *status);
        }
        return;
    }
    while (g_proc != NULL) {
        const size_t room = sizeof g_line - 1 - g_line_len;
        if (room == 0) {
            fail("tgg sent a line too long to read");
            break;
        }
        const int n = host_proc_read(g_proc, g_line + g_line_len, room);
        if (n == 0) {
            break;
        }
        if (n < 0) {
            if (g_line_len > 0) {
                g_line[g_line_len] = '\0';
                line(g_line);
                g_line_len = 0;
            }
            if (g_proc != NULL) {
                if (g_status.state == TGG_ACCOUNT_WORKING || g_status.state == TGG_ACCOUNT_SIGN_IN) {
                    fail("tgg stopped before it was done");
                } else {
                    stop();
                }
            }
            break;
        }
        g_line_len += (size_t) n;
        g_line[g_line_len] = '\0';
        char* start_of = g_line;
        for (char* nl; g_proc != NULL && (nl = strchr(start_of, '\n')) != NULL;) {
            *nl = '\0';
            line(start_of);
            start_of = nl + 1;
        }
        if (g_proc == NULL) {
            break;
        }
        g_line_len = strlen(start_of);
        memmove(g_line, start_of, g_line_len + 1);
    }
    if (status != NULL) {
        *status = g_status;
    }
}

void tgg_account_cancel(void)
{
    if (in_simulation()) {
        return;
    }
    host_account_close();
}
