/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_SAVE_H
#define TGG_TGG_SAVE_H

#include "tgg/version.h"

/**
 * A rule for `tgg_save_rule` and `tgg_save_set_rule`, with the numbers the
 * game keeps for it.
 */
#define TGG_RULE_MODE             0
#define TGG_RULE_TIME_LIMIT       1
#define TGG_RULE_STOCKS           2
#define TGG_RULE_HANDICAP         3
#define TGG_RULE_DAMAGE_RATIO     4
#define TGG_RULE_RANDOM_STAGE     5
#define TGG_RULE_STOCK_TIME_LIMIT 6
#define TGG_RULE_FRIENDLY_FIRE    7
#define TGG_RULE_PAUSE            8
#define TGG_RULE_SCORE_DISPLAY    9
#define TGG_RULE_SELF_DESTRUCTS   10
#define TGG_RULE_ITEM_FREQUENCY   11

/** `TGG_RULE_MODE`'s values. */
#define TGG_RULE_MODE_TIME  0
#define TGG_RULE_MODE_STOCK 1
#define TGG_RULE_MODE_COIN  2
#define TGG_RULE_MODE_BONUS 3

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A rule's value in the save, a `TGG_RULE_*`: `TGG_RULE_STOCKS` is the stock
 * count, `TGG_RULE_DAMAGE_RATIO` tenths (10 is 1.0), `TGG_RULE_ITEM_FREQUENCY`
 * -1 for items off and 0 to 4 from very low to very high. -1 for an unknown
 * rule.
 * (read, present, since 1.0)
 */
int tgg_save_rule(int rule);

/**
 * Sets a rule in the save, as the rules screen would.
 * (write, present, never reaches a match, since 1.0)
 */
void tgg_save_set_rule(int rule, int value);

/**
 * A rule's value in a new save: a save whose value is still this one most
 * likely never had it changed.
 * (read, present, since 1.0)
 */
int tgg_save_rule_default(int rule);

/**
 * Nonzero when the Random Stage Switch list has the stage on: random picks
 * choose among those.
 * (read, present, since 1.0)
 */
int tgg_save_random_stage(const char* stage);

/**
 * Turns a stage on or off in the Random Stage Switch list.
 * (write, present, never reaches a match, since 1.0)
 */
void tgg_save_set_random_stage(const char* stage, int on);

/**
 * Nonzero while the Random Stage Switch list is a new save's, every stage on.
 * (read, present, since 1.0)
 */
int tgg_save_random_stages_untouched(void);

/**
 * Unlocks every character, stage, option and trophy, as the game's debug build
 * does. Nonzero when the save had something still locked.
 * (write, present, never reaches a match, since 1.0)
 */
int tgg_save_unlock_all(void);

#ifdef __cplusplus
}
#endif

#endif
