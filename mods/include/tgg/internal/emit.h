/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Emitting events, for the port's own code (the SDK doesn't ship this).
 *
 * The core runs each event's subscribers in load order with
 * tgg_run_<event>(...), the event's own parameters (src/events.c). An event
 * nobody subscribes to costs a check of a count; PRESENT events don't run
 * while frames are re-run.
 *
 * The game calls tgg_emit_<event>(...). For most events that's the same
 * call. The events that hand mods a fighter or a match take the game's own
 * types here, and the port turns them into a tgg_fighter or a tgg_match
 * (host/bridge.c), so the game's call sites stay one line each.
 */
#ifndef TGG_EMIT_H
#define TGG_EMIT_H

/* The port's own code includes this, not mods: no records, no layout. */
#ifndef TGG_RUNTIME
#define TGG_RUNTIME 1
#endif
#include "tgg/events.h"
#include "tgg/game/events.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Every event, the stable ones and the game tier's */
#define TGG_ALL_EVENTS(X) TGG_EVENT_LIST(X) TGG_GAME_EVENT_LIST(X)

#define TGG_RUN_DECL_(phase, name, params, args) void tgg_run_##name params;
TGG_ALL_EVENTS(TGG_RUN_DECL_)
#undef TGG_RUN_DECL_

/* As the game declares them (sysdolphin/baselib/forward.h, melee/ft/forward.h,
 * melee/mn/forward.h). */
typedef struct HSD_GObj HSD_GObj;
typedef struct HSD_GObj Fighter_GObj;
typedef struct StartMeleeData StartMeleeData;

/* The events with a fighter or a match, from the game's types (host/bridge.c) */
void tgg_emit_match_setup(const StartMeleeData* data);
void tgg_emit_match_start(const StartMeleeData* data);
void tgg_emit_fighter_spawn(Fighter_GObj* gobj);
void tgg_emit_fighter_input(Fighter_GObj* gobj, tgg_input* input);
void tgg_emit_fighter_update(Fighter_GObj* gobj);
void tgg_emit_fighter_turn(Fighter_GObj* gobj, tgg_turn* turn);
void tgg_emit_fighter_check(Fighter_GObj* gobj, tgg_check* check);
void tgg_emit_stage_check(tgg_check* check);
void tgg_emit_fighter_damage(Fighter_GObj* gobj, tgg_damage* dmg);
void tgg_emit_fighter_damaged(Fighter_GObj* gobj, const tgg_damage* dmg);
void tgg_emit_fighter_land(Fighter_GObj* gobj);
/* `by`: the player slot credited with the KO, 6 for none */
void tgg_emit_fighter_ko(Fighter_GObj* gobj, int by);

/* The damage a hit from `source` deals: its fighter and what it is */
tgg_damage tgg_damage_from(HSD_GObj* source, float amount, float knockback);

/* A player's starting point, `pos` as the game's Vec3 (x, y, z): moved, and
 * the player turned, as subscribers say (host/bridge.c) */
void tgg_emit_player_spawn(int port, float* pos, int teams);

/* Whether the results screen is skipped */
int tgg_emit_results_enter(void);

/* The event whose subscribers are running now, by name, or NULL outside one:
 * what the curated layer's writes check they're called from */
const char* tgg_event_running(void);

/* The fighter `gobj` is, TGG_NO_FIGHTER for NULL or any other object
 * (host/bridge.c, and tgg/game/bridge.h for mods) */
tgg_fighter tgg_fighter_of(HSD_GObj* gobj);

/* The rest take what their subscribers take */
#define tgg_emit_tick tgg_run_tick
#define tgg_emit_tick_end tgg_run_tick_end
#define tgg_emit_frame tgg_run_frame
#define tgg_emit_advance tgg_run_advance
#define tgg_emit_quit tgg_run_quit
#define tgg_emit_hud_draw tgg_run_hud_draw
#define tgg_emit_character_select_panel_draw tgg_run_character_select_panel_draw
#define tgg_emit_snapshot_loaded tgg_run_snapshot_loaded
#define tgg_emit_match_end tgg_run_match_end
#define tgg_emit_costume_file tgg_run_costume_file
#define tgg_emit_stage_offered tgg_run_stage_offered
#define tgg_emit_pad_read tgg_run_pad_read
#define tgg_emit_save_loaded tgg_run_save_loaded
#define tgg_emit_rules_reset tgg_run_rules_reset

#ifdef __cplusplus
}
#endif

#endif
