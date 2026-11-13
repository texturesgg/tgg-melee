/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Item handles (tgg_item): the game names an item only by where it is in
 * memory, which differs between machines, so the port numbers each item as
 * the game makes it, from 1 at the start of each match. The numbers follow
 * the simulation, so they're the same on every machine, and the table is
 * saved and restored with the match (host_state_add_extra), so a rollback
 * gives back the numbers it had.
 *
 * An entry stays after its item is gone; a lookup checks the item is still in
 * the game's list, and an item made where an old one was takes its entry.
 */
#include <melee/it/forward.h>
#include <sysdolphin/baselib/gobj.h>

#include "host.h"
#include "tgg/gen/handles.h"

#include <stddef.h>
#include <string.h>

#define SLOTS 256

static struct {
    int32_t next;
    struct {
        HSD_GObj* gobj;
        int32_t id;
    } slot[SLOTS];
} it;

static int live(const HSD_GObj* gobj)
{
    for (HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_ITEM]; g != NULL; g = g->next) {
        if (g == gobj) {
            return 1;
        }
    }
    return 0;
}

void host_items_match_setup(void)
{
    static int added;
    if (!added) {
        added = 1;
        host_state_add_extra(&it, sizeof it);
    }
    memset(&it, 0, sizeof it);
    it.next = 1;
}

void host_item_made(HSD_GObj* gobj)
{
    int at = -1;
    for (int i = 0; i < SLOTS; i++) {
        if (it.slot[i].gobj == gobj) {
            at = i;
            break;
        }
        if (at < 0 && (it.slot[i].gobj == NULL || !live(it.slot[i].gobj))) {
            at = i;
        }
    }
    if (at < 0) {
        /* More items at once than the game can hold: the oldest number goes */
        at = (int) ((uint32_t) it.next % SLOTS);
    }
    it.slot[at].gobj = gobj;
    it.slot[at].id = it.next++;
}

tgg_item host_item_of(HSD_GObj* gobj)
{
    if (gobj == NULL) {
        return TGG_NO_ITEM;
    }
    for (int i = 0; i < SLOTS; i++) {
        if (it.slot[i].gobj == gobj) {
            return live(gobj) ? it.slot[i].id : TGG_NO_ITEM;
        }
    }
    return TGG_NO_ITEM;
}

HSD_GObj* host_item_gobj(tgg_item item)
{
    if (item <= 0) {
        return NULL;
    }
    for (int i = 0; i < SLOTS; i++) {
        if (it.slot[i].id == item && it.slot[i].gobj != NULL) {
            return live(it.slot[i].gobj) ? it.slot[i].gobj : NULL;
        }
    }
    return NULL;
}
