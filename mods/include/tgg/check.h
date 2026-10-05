/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The game's input checks that mods may overrule (the fighter_check event), for
 * the port's own code: TGG_CHECK(gobj, kind, vanilla) is the game's own
 * decision, which subscribers may change.
 */
#ifndef TGG_CHECK_H
#define TGG_CHECK_H

#ifdef TARGET_PC
#include "tgg/emit.h"

static inline int tgg_check_pass(Fighter_GObj* gobj, tgg_check_kind kind, int vanilla)
{
    tgg_check check = { kind, vanilla != 0 };
    tgg_emit_fighter_check(gobj, &check);
    return check.pass;
}
#define TGG_CHECK(gobj, kind, vanilla) tgg_check_pass((gobj), (kind), (vanilla))
#else
#define TGG_CHECK(gobj, kind, vanilla) (vanilla)
#endif

#endif
