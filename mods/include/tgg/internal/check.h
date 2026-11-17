/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The game's checks that mods may overrule (the fighter_check and
 * stage_check events), for the port's own code: TGG_CHECK(gobj, kind,
 * vanilla) and TGG_STAGE_CHECK(kind, vanilla) are the game's own decision,
 * which subscribers may change.
 */
#ifndef TGG_CHECK_H
#define TGG_CHECK_H

#ifdef TARGET_PC
#include "tgg/internal/emit.h"

static inline int tgg_check_pass(Fighter_GObj* gobj, int kind, int vanilla)
{
    tgg_check check = { kind, vanilla != 0 };
    tgg_emit_fighter_check(gobj, &check);
    return check.pass;
}
static inline int tgg_stage_check_pass(int kind, int vanilla)
{
    tgg_check check = { kind, vanilla != 0 };
    tgg_emit_stage_check(&check);
    return check.pass;
}
#define TGG_CHECK(gobj, kind, vanilla) tgg_check_pass((gobj), (kind), (vanilla))
#define TGG_STAGE_CHECK(kind, vanilla) tgg_stage_check_pass((kind), (vanilla))
#else
#define TGG_CHECK(gobj, kind, vanilla) (vanilla)
#define TGG_STAGE_CHECK(kind, vanilla) (vanilla)
#endif

#endif
