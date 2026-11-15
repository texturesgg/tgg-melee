/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The C UCF for Slippi 3.16 and earlier (reference/ucf-legacy.c) built into
 * the test as ucf_c.c builds the other: its records left out, its handlers
 * called directly, and the curated calls answered from g_world (ucf_c.c).
 */
#include "tgg/events.h"
#include "tgg/fighter.h"
#include "tgg/mod.h"
#include "tgg/pad.h"
#include "world.h"

#undef TGG_ON
#undef TGG_STATE
#define TGG_ON(event, fn) typedef int ucf_unused_##fn
#define TGG_STATE(var) typedef int ucf_unused_state

#include "reference/ucf-legacy.c"

void ucf_legacy_c_tick(void) { on_tick(); }
void ucf_legacy_c_turn(int32_t fighter, void* turn) { on_turn(fighter, (tgg_turn*) turn); }
void ucf_legacy_c_check(int32_t fighter, void* check) { on_check(fighter, (tgg_check*) check); }
