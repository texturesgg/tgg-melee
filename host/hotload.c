/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Offline in-place fighter costume hot-swap (tgg.files.hotload).
 * Reloads matching costume archives and swaps DObj geometry/materials on live
 * fighter JObj trees without resetting the match or camera.
 */
#include <melee/ft/fighter.h>
#include <melee/ft/ftanim.h>
#include <melee/ft/ftdata.h>
#include <melee/ft/ftmetal.h>
#include <melee/ft/ftparts.h>
#include <melee/ft/inlines.h>
#include <melee/ft/types.h>
#include <melee/gm/types.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/id.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mtx.h>

#include <string.h>
#include <strings.h>

#include "host_game.h"
#include "host_mods.h"
#include "host_rollback.h"
#define TGG_RUNTIME 1
#include "tgg/fighter.h"
#include "tgg/game/bridge.h"
#include "tgg/session.h"

static int hotload_same_tree(const HSD_JObj* live, const HSD_Joint* desc)
{
    while (live != NULL && desc != NULL) {
        if (!(live->flags & JOBJ_INSTANCE)) {
            if (!hotload_same_tree(live->child, desc->child)) {
                return 0;
            }
        }
        live = live->next;
        desc = desc->next;
    }
    return live == NULL && desc == NULL;
}

static void hotload_register_ids(HSD_JObj* live, HSD_Joint* desc)
{
    while (live != NULL && desc != NULL) {
        HSD_IDInsertToTable(NULL, (HSD_IDKey) desc, live);
        if (!(live->flags & JOBJ_INSTANCE)) {
            hotload_register_ids(live->child, desc->child);
        }
        live = live->next;
        desc = desc->next;
    }
}

static void hotload_unregister_ids(HSD_JObj* live, HSD_Joint* desc)
{
    while (live != NULL && desc != NULL) {
        HSD_IDRemoveByIDFromTable(NULL, (HSD_IDKey) desc);
        if (!(live->flags & JOBJ_INSTANCE)) {
            hotload_unregister_ids(live->child, desc->child);
        }
        live = live->next;
        desc = desc->next;
    }
}

static void hotload_replace_dobjs(HSD_JObj* live, HSD_Joint* desc)
{
    const u32 vis_mask = JOBJ_LIGHTING | JOBJ_SPECULAR | JOBJ_TEXGEN | JOBJ_HIDDEN;
    while (live != NULL && desc != NULL) {
        if (union_type_dobj(live)) {
            if (live->u.dobj != NULL) {
                HSD_DObjRemoveAll(live->u.dobj);
                live->u.dobj = NULL;
            }
            if (desc->u.dobjdesc != NULL) {
                live->u.dobj = HSD_DObjLoadDesc(desc->u.dobjdesc);
            }
        }
        live->flags = (live->flags & ~vis_mask) | (desc->flags & vis_mask);
        if (desc->mtx != NULL) {
            if (live->envelopemtx == NULL) {
                live->envelopemtx = HSD_MtxAlloc();
            }
            if (live->envelopemtx != NULL) {
                memcpy(live->envelopemtx, desc->mtx, sizeof(Mtx));
            }
        }
        if (!(live->flags & JOBJ_INSTANCE)) {
            hotload_replace_dobjs(live->child, desc->child);
        }
        live = live->next;
        desc = desc->next;
    }
}

static void hotload_resolve_dobj_refs(HSD_JObj* live, HSD_Joint* desc)
{
    while (live != NULL && desc != NULL) {
        if (union_type_dobj(live) && live->u.dobj != NULL && desc->u.dobjdesc != NULL) {
            HSD_DObjResolveRefsAll(live->u.dobj, desc->u.dobjdesc);
        }
        if (!(live->flags & JOBJ_INSTANCE)) {
            hotload_resolve_dobj_refs(live->child, desc->child);
        }
        live = live->next;
        desc = desc->next;
    }
}

int host_hotload_apply_live_fighters(const char* disc_path)
{
    if (!tgg_in_match() || host_rollback_enabled() || tgg_session_players() > 1) {
        return 0;
    }
    const char* target = (disc_path != NULL && disc_path[0] == '/') ? disc_path + 1 : disc_path;

    FighterKind reloaded_kind[12];
    int reloaded_slot[12];
    int n_reloaded = 0;
    int swapped = 0;

    for (int port = 0; port < Gm_Player_NumMax; port++) {
        for (int follower = 0; follower < 2; follower++) {
            HSD_GObj* gobj = tgg_fighter_gobj(tgg_fighter_at(port, follower));
            if (gobj == NULL) {
                continue;
            }
            Fighter* fp = GET_FIGHTER(gobj);
            HSD_JObj* root_jobj = GET_JOBJ(gobj);
            if (fp == NULL || root_jobj == NULL) {
                continue;
            }
            const int cslot = FT_COSTUME_SLOT(fp);
            const char* slot_file = host_costume_disc_file(fp->kind, cslot);
            if (target != NULL && (slot_file == NULL || strcasecmp(slot_file, target) != 0)) {
                continue;
            }

            UnkCostumeStruct* cs = &CostumeListsForeachCharacter[fp->kind].costume_list[cslot];
            int already = 0;
            for (int r = 0; r < n_reloaded; r++) {
                if (reloaded_kind[r] == fp->kind && reloaded_slot[r] == cslot) {
                    already = 1;
                    break;
                }
            }
            if (!already) {
                HSD_Joint* prev_joint = cs->joint;
                HSD_MatAnimJoint* prev_matanim = cs->x4;
                HSD_Archive* prev_arch = cs->x14_archive;
                cs->joint = NULL;
                ftData_80085820(fp->kind, cslot);
                if (cs->joint == NULL) {
                    cs->joint = prev_joint;
                    cs->x4 = prev_matanim;
                    cs->x14_archive = prev_arch;
                    continue;
                }
                if (n_reloaded < 12) {
                    reloaded_kind[n_reloaded] = fp->kind;
                    reloaded_slot[n_reloaded] = cslot;
                    n_reloaded++;
                }
            }
            if (cs->joint == NULL || !hotload_same_tree(root_jobj, cs->joint)) {
                continue;
            }

            bool was_cleared[sizeof(fp->x5AC.cleared) / sizeof(fp->x5AC.cleared[0])];
            for (size_t i = 0; i < sizeof(was_cleared) / sizeof(was_cleared[0]); i++) {
                was_cleared[i] = fp->x5AC.cleared[i];
            }

            hotload_register_ids(root_jobj, cs->joint);
            ftPartsPObjSetDefaultClass();
            hotload_replace_dobjs(root_jobj, cs->joint);
            hotload_resolve_dobj_refs(root_jobj, cs->joint);
            ftPartsPObjClearDefaultClass();
            hotload_unregister_ids(root_jobj, cs->joint);

            fp->x108_costume_joint = cs->joint;
            if (fp->dobj_list.data != NULL && fighter_dobj_list_alloc_data.size != 0) {
                memset(fp->dobj_list.data, 0, fighter_dobj_list_alloc_data.size);
            }
            ftParts_SetupParts(gobj);
            ftAnim_80070308(gobj);
            if (fp->x203C.data != NULL && fp->ft_data != NULL && fp->ft_data->x5C != NULL) {
                if (fighter_x2040_alloc_data.size != 0) {
                    memset(fp->x203C.data, 0, fighter_x2040_alloc_data.size);
                }
                ftPartsPObjSetDefaultClass();
                ft_800C85B8(gobj);
                ftPartsPObjClearDefaultClass();
            }
            /* Re-apply DObj visibility flags without wiping fp->x5F4_arr[i].prev
             * (wiping .prev to -1 caused ftParts_80074A8C to hide the fighter on
             * the next action state transition, e.g. unpausing and walking). */
            ftParts_8007487C(&fp->ft_data->x8->x0, &fp->x5AC, fp->costume_id,
                             &fp->dobj_list, &fp->x203C);
            if (was_cleared[0]) {
                ftParts_80074B6C(fp, &fp->x5AC, 0, &fp->dobj_list);
            }
            if (was_cleared[1]) {
                ftParts_80074B6C(fp, &fp->x5AC, 1, &fp->dobj_list);
            }
            if (was_cleared[2]) {
                ftParts_80074B6C(fp, &fp->x5AC, 2, &fp->x203C);
            }
            if (was_cleared[3]) {
                ftParts_80074B6C(fp, &fp->x5AC, 3, &fp->dobj_list);
            }
            swapped++;
        }
    }
    return swapped;
}
