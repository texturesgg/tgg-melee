/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Snapshots (tgg/snapshot.h): the simulation saved and loaded on demand,
 * offline, for save states and replays.
 *
 * A mod asks from presentation code; the port does it at the next boundary
 * between logic frames (host_snapshots_boundary: rollback.c before each
 * logic frame, control.c each displayed frame while paused), after finishing
 * the disc, ARAM and memory card work in flight, so nothing lands half in
 * one state and half in another. The saves come first, then the load.
 *
 * The state is state.c's host_snapshot_*: rollback's state and ARAM, in
 * pages shared with the newest live snapshot. After a load, rollback can't
 * go back past it and ARAM's undo log is dropped (its entries are of the
 * timeline before), and the snapshot_loaded event tells presentation code.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"

/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/internal/emit.h"
#include "tgg/snapshot.h"

int tgg_in_match(void);

struct tgg_snapshot {
    HostSnapshot* state;  /* NULL until saved */
    unsigned match;       /* the match it was saved in */
    bool pending;         /* asked for, not saved yet */
};

#define PENDING_MAX 16

static struct {
    unsigned match;                     /* counts matches' setups */
    tgg_snapshot* pending[PENDING_MAX]; /* to save at the boundary */
    int n_pending;
    const tgg_snapshot* load;           /* to load at the boundary */
    tgg_snapshot* newest;               /* the newest saved and alive: pages are shared with it */
    bool told_size;
} sn;

void host_snapshots_match_setup(void)
{
    sn.match++;
    sn.load = NULL;
}

tgg_snapshot* tgg_snapshot_save(void)
{
    if (host_online()) {
        printf("snapshots: no save during a netplay session\n");
        return NULL;
    }
    if (!tgg_in_match()) {
        printf("snapshots: no save outside a match\n");
        return NULL;
    }
    if (sn.n_pending == PENDING_MAX) {
        printf("snapshots: no save, %d are already waiting for the next frame\n", PENDING_MAX);
        return NULL;
    }
    tgg_snapshot* s = calloc(1, sizeof *s);
    if (s == NULL) {
        return NULL;
    }
    s->match = sn.match;
    s->pending = true;
    sn.pending[sn.n_pending++] = s;
    return s;
}

int tgg_snapshot_load(const tgg_snapshot* s)
{
    if (host_online()) {
        return TGG_SNAPSHOT_ONLINE;
    }
    if (s == NULL || (s->state == NULL && !s->pending)) {
        return TGG_SNAPSHOT_INVALID;
    }
    if (s->match != sn.match || !tgg_in_match()) {
        return TGG_SNAPSHOT_OTHER_MATCH;
    }
    sn.load = s;
    return TGG_SNAPSHOT_OK;
}

void tgg_snapshot_free(tgg_snapshot* s)
{
    if (s == NULL) {
        return;
    }
    for (int i = 0; i < sn.n_pending; i++) {
        if (sn.pending[i] == s) {
            sn.pending[i] = sn.pending[--sn.n_pending];
            break;
        }
    }
    if (sn.load == s) {
        sn.load = NULL;
    }
    if (sn.newest == s) {
        sn.newest = NULL;
    }
    host_snapshot_drop(s->state);
    free(s);
}

size_t tgg_snapshot_bytes(void)
{
    return host_snapshot_alive_bytes();
}

void host_snapshots_boundary(void)
{
    if (sn.n_pending == 0 && sn.load == NULL) {
        return;
    }
    if (host_online() || !tgg_in_match()) {
        /* A session started or the match ended since they were asked for */
        for (int i = 0; i < sn.n_pending; i++) {
            sn.pending[i]->pending = false;
        }
        sn.n_pending = 0;
        sn.load = NULL;
        return;
    }
    host_io_drain();
    for (int i = 0; i < sn.n_pending; i++) {
        tgg_snapshot* s = sn.pending[i];
        s->state = host_snapshot_take(sn.newest != NULL ? sn.newest->state : NULL);
        s->pending = false;
        sn.newest = s;
        if (!sn.told_size) {
            sn.told_size = true;
            printf("snapshots: the first took %zu KB, and each one after takes only what changed\n",
                   host_snapshot_new_bytes(s->state) / 1024);
        }
    }
    sn.n_pending = 0;
    if (sn.load != NULL) {
        const tgg_snapshot* s = sn.load;
        sn.load = NULL;
        if (s->state != NULL) {
            /* As rollback restores: interrupts held (aurora's GX callbacks write
             * the state), the controllers' queue, alarms and VI kept. Bypass
             * page tracking across the load + live restore so loading a
             * snapshot doesn't fault ~8,700 pages into the rollback log. */
            host_hold_interrupts(true);
            host_live_keep(true);
            host_track_bypass(true);
            host_snapshot_put(s->state);
            host_live_keep(false);
            host_hold_interrupts(false);
            host_aram_forget(host_aram_mark());
            host_rollback_loaded();
            host_track_bypass(false);
            tgg_emit_snapshot_loaded();
        }
    }
}
