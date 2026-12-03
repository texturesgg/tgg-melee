/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg/account.h: a ticket for a textures.gg service, from `tgg account ticket
 * <service> --machine`. Subprocess streaming and JSON parsing live in host/support.
 */
#include "host.h"
#include "support/tgg_support.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/account.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(tgg_account_status) == sizeof(TggSupportAccountStatus) &&
                   offsetof(tgg_account_status, state) == offsetof(TggSupportAccountStatus, state) &&
                   offsetof(tgg_account_status, code) == offsetof(TggSupportAccountStatus, code) &&
                   offsetof(tgg_account_status, url) == offsetof(TggSupportAccountStatus, url) &&
                   offsetof(tgg_account_status, ticket) == offsetof(TggSupportAccountStatus, ticket) &&
                   offsetof(tgg_account_status, name) == offsetof(TggSupportAccountStatus, name) &&
                   offsetof(tgg_account_status, message) == offsetof(TggSupportAccountStatus, message),
               "TggSupportAccountStatus must match tgg_account_status layout");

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

void host_account_close(void)
{
    tgg_support_account_close();
}

int tgg_account_ticket(const char* service)
{
    if (in_simulation() || service == NULL || service[0] == '\0') {
        return -1;
    }
    static int atexit_added;
    if (!atexit_added) {
        atexit(host_account_close);
        atexit_added = 1;
    }
    return (int) tgg_support_account_start(service);
}

void tgg_account_poll(tgg_account_status* status)
{
    if (in_simulation()) {
        if (status != NULL) {
            memset(status, 0, sizeof *status);
        }
        return;
    }
    tgg_support_account_poll((TggSupportAccountStatus*) status);
}

void tgg_account_cancel(void)
{
    if (in_simulation()) {
        return;
    }
    host_account_close();
}
