/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_GEN_WRITE_EVENTS_H
#define TGG_GEN_WRITE_EVENTS_H

/* The events each sim write may be called from (host/curated.c checks) */
static const char* const tgg_events_for_tgg_fighter_set_x[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_fighter_set_y[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_fighter_set_speed_x[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_fighter_set_speed_y[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_fighter_set_percent[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_fighter_set_facing[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_fighter_set_stocks[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_fighter_enter_action[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_fighter_set_intangible[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_fighter_set_attribute[] = { "tick", "fighter_spawn", "fighter_update", "fighter_damaged", 0 };
static const char* const tgg_events_for_tgg_random[] = { "tick", "tick_end", "match_setup", "match_start", "match_end", "fighter_spawn", "fighter_input", "fighter_update", "fighter_turn", "fighter_check", "stage_check", "fighter_damage", "fighter_damaged", "fighter_land", "fighter_ko", "player_spawn", "results_enter", 0 };
static const char* const tgg_events_for_tgg_random_float[] = { "tick", "tick_end", "match_setup", "match_start", "match_end", "fighter_spawn", "fighter_input", "fighter_update", "fighter_turn", "fighter_check", "stage_check", "fighter_damage", "fighter_damaged", "fighter_land", "fighter_ko", "player_spawn", "results_enter", 0 };

#endif
