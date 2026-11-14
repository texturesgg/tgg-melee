/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Between the stable mod API and the game: fighters as handles (tgg/fighter.h)
 * and matches as tgg_match (tgg/match.h), the calls tgg/game/bridge.h gives
 * game-tier mods, and the emitters of the events that hand mods a fighter or
 * a match, which take the game's types from the game and its subscribers'
 * types to the core (tgg/emit.h).
 */
#include <melee/ft/fighter.h>
#include <melee/ft/forward.h>
#include <melee/ft/inlines.h>
#include <melee/ft/types.h>
#include <melee/gm/gm_1601.h>
#include <melee/gr/forward.h>
#include <melee/it/forward.h>
#include <melee/gm/types.h>
#include <melee/mn/types.h>
#include <melee/pl/forward.h>
#include <melee/pl/player.h>
#include <sysdolphin/baselib/gobj.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/content.h"
#include "tgg/emit.h"
#include "tgg/game/bridge.h"

/* ---- Fighters ------------------------------------------------------------ */

#define FIGHTERS (Gm_Player_NumMax * 2)

/* The fighter whose fighter_spawn is running: the game puts a fighter in its
 * player slot only once it's made, after the event. */
static struct {
    tgg_fighter fighter;
    HSD_GObj* gobj;
} spawning = { TGG_NO_FIGHTER, NULL };

tgg_fighter tgg_fighter_of(HSD_GObj* gobj)
{
    if (gobj == NULL || HSD_GObjGetClassifier(gobj) != HSD_GOBJ_CLASS_FIGHTER) {
        return TGG_NO_FIGHTER;
    }
    const Fighter* fp = GET_FIGHTER(gobj);
    if (fp == NULL || fp->player_idx < 0 || fp->player_idx >= Gm_Player_NumMax) {
        return TGG_NO_FIGHTER;
    }
    return (tgg_fighter) (fp->player_idx * 2 + (fp->is_sub_fighter ? 1 : 0));
}

HSD_GObj* tgg_fighter_gobj(tgg_fighter fighter)
{
    if (fighter < 0 || fighter >= FIGHTERS) {
        return NULL;
    }
    if (fighter == spawning.fighter) {
        return spawning.gobj;
    }
    HSD_GObj* gobj = Player_GetEntityAtIndex(fighter / 2, fighter % 2);
    /* A slot keeps no fighter between matches, or holds one that isn't
     * this (a pair's leader in the follower's place) */
    return tgg_fighter_of(gobj) == fighter ? gobj : NULL;
}

tgg_fighter tgg_fighter_at(int port, int follower)
{
    if (port < 0 || port >= Gm_Player_NumMax) {
        return TGG_NO_FIGHTER;
    }
    const tgg_fighter fighter = (tgg_fighter) (port * 2 + (follower ? 1 : 0));
    return tgg_fighter_gobj(fighter) != NULL ? fighter : TGG_NO_FIGHTER;
}

int tgg_fighter_port(tgg_fighter fighter)
{
    return fighter >= 0 && fighter < FIGHTERS ? fighter / 2 : -1;
}

int tgg_fighter_follower(tgg_fighter fighter)
{
    return fighter >= 0 && fighter < FIGHTERS ? fighter % 2 : 0;
}

void tgg_emit_fighter_spawn(Fighter_GObj* gobj)
{
    spawning.fighter = tgg_fighter_of(gobj);
    spawning.gobj = gobj;
    tgg_run_fighter_spawn(spawning.fighter);
    spawning.fighter = TGG_NO_FIGHTER;
    spawning.gobj = NULL;
}

void tgg_emit_fighter_input(Fighter_GObj* gobj, tgg_input* input)
{
    tgg_run_fighter_input(tgg_fighter_of(gobj), input);
    input->stick_x = host_clamp(input->stick_x, 1);
    input->stick_y = host_clamp(input->stick_y, 1);
    input->cstick_x = host_clamp(input->cstick_x, 1);
    input->cstick_y = host_clamp(input->cstick_y, 1);
}

void tgg_emit_fighter_update(Fighter_GObj* gobj)
{
    tgg_run_fighter_update(tgg_fighter_of(gobj));
}

void tgg_emit_fighter_turn(Fighter_GObj* gobj, tgg_turn* turn)
{
    tgg_run_fighter_turn(tgg_fighter_of(gobj), turn);
    if (!turn->smash || !turn->follower_too) {
        return;
    }
    /* The follower (Nana) replays the leader's input a few frames late, from
     * a queue: the input it will read for this frame turns it the same way,
     * with the stick all the way over */
    const Fighter* fp = GET_FIGHTER(gobj);
    if (fp->is_sub_fighter) {
        return;
    }
    Fighter_GObj* follower = Player_GetEntityAtIndex(fp->player_idx, 1);
    struct Fighter_x1A88_xFC_t* pending = follower != NULL ? GET_FIGHTER(follower)->cpu.x444 : NULL;
    if (pending != NULL) {
        pending->facing_dir = fp->facing_dir;
        pending->lstick.x = fp->facing_dir < 0 ? -128 : 127;
    }
}

void tgg_emit_fighter_check(Fighter_GObj* gobj, tgg_check* check)
{
    tgg_run_fighter_check(tgg_fighter_of(gobj), check);
}

void tgg_emit_fighter_damage(Fighter_GObj* gobj, tgg_damage* dmg)
{
    tgg_run_fighter_damage(tgg_fighter_of(gobj), dmg);
}

void tgg_emit_fighter_damaged(Fighter_GObj* gobj, const tgg_damage* dmg)
{
    tgg_run_fighter_damaged(tgg_fighter_of(gobj), dmg);
}

int host_spawning_players;

tgg_damage tgg_damage_from(HSD_GObj* source, float amount)
{
    tgg_damage dmg = { amount, tgg_fighter_of(source), TGG_SOURCE_NONE, TGG_NO_ITEM };
    if (source != NULL) {
        switch (source->classifier) {
        case HSD_GOBJ_CLASS_FIGHTER:
            dmg.source_kind = TGG_SOURCE_FIGHTER;
            break;
        case HSD_GOBJ_CLASS_ITEM:
            dmg.source_kind = TGG_SOURCE_ITEM;
            dmg.item = host_item_of(source);
            break;
        case HSD_GOBJ_CLASS_STAGE:
            dmg.source_kind = TGG_SOURCE_STAGE;
            break;
        }
    }
    return dmg;
}

void tgg_emit_fighter_land(Fighter_GObj* gobj)
{
    const Fighter* fp = GET_FIGHTER(gobj);
    const tgg_landing land = {
        .action = fp->motion_id,
        .lag_applies = fp->cmd_vars[0] != 0,
        .press_age = fp->x67F,
        .window = (int) p_ftCommonData->xE4,
    };
    tgg_run_fighter_land(tgg_fighter_of(gobj), &land);
}

void tgg_emit_player_spawn(int port, float* pos, int teams)
{
    tgg_spawn spawn = { port, pos[0], pos[1], Player_GetFacingDirection(port), teams };
    host_spawning_players = 1;
    tgg_run_player_spawn(&spawn);
    host_spawning_players = 0;
    spawn.x = host_clamp(spawn.x, HOST_POSITION_LIMIT);
    spawn.y = host_clamp(spawn.y, HOST_POSITION_LIMIT);
    if (spawn.x != pos[0] || spawn.y != pos[1]) {
        pos[0] = spawn.x;
        pos[1] = spawn.y;
        pos[2] = 0;
    }
    if (spawn.facing != Player_GetFacingDirection(port)) {
        Player_SetFacingDirection(port, spawn.facing < 0 ? -1.0f : 1.0f);
    }
}

int tgg_emit_results_enter(void)
{
    tgg_results results = { 0 };
    tgg_run_results_enter(&results);
    return results.skip != 0;
}

/* ---- Matches ------------------------------------------------------------- */

/* Nobody pauses: the pauser check TGG_MATCH_NO_PAUSE puts in the rules, as
 * Slippi online's */
static int no_pauser(void)
{
    return -1;
}

void tgg_match_to_game(const tgg_match* match, StartMeleeData* data)
{
    host_match_from_console(data, match->console);
    if (match->flags & TGG_MATCH_NO_PAUSE) {
        data->rules.disable_pausing = 1;
        data->rules.check_for_pauser_override = no_pauser;
    }
}

void tgg_match_from_game(tgg_match* match, const StartMeleeData* data)
{
    memset(match, 0, sizeof *match);
    host_match_to_console(data, match->console);
    if (data->rules.check_for_pauser_override == no_pauser) {
        match->flags |= TGG_MATCH_NO_PAUSE;
    }
}

void tgg_match_defaults(tgg_match* match)
{
    StartMeleeData data;
    memset(&data, 0, sizeof data);
    gm_SetupRulesDefaults(&data.rules);
    gm_SetupAllPlayerDefaults(data.players);
    tgg_match_from_game(match, &data);
}

/* A player's bytes in the console's setup, NULL for a slot out of range */
static uint8_t* player_bytes(const tgg_match* match, int player)
{
    if (match == NULL || player < 0 || player >= TGG_MATCH_PLAYERS) {
        return NULL;
    }
    return (uint8_t*) match->console + 0x60 + 0x24 * player;
}

int tgg_match_player(const tgg_match* match, int player)
{
    const uint8_t* p = player_bytes(match, player);
    return p != NULL ? p[0x1] : TGG_PLAYER_NONE;
}

void tgg_match_set_player(tgg_match* match, int player, int kind)
{
    uint8_t* p = player_bytes(match, player);
    if (p != NULL && kind >= TGG_PLAYER_HUMAN && kind <= TGG_PLAYER_NONE) {
        p[0x1] = (uint8_t) kind;
    }
}

int tgg_match_character_kind(const tgg_match* match, int player)
{
    const uint8_t* p = player_bytes(match, player);
    return p != NULL ? p[0x0] : -1;
}

const char* tgg_match_character(const tgg_match* match, int player)
{
    const int ckind = tgg_match_character_kind(match, player);
    return ckind >= 0 ? tgg_character_id(ckind) : NULL;
}

int tgg_match_set_character(tgg_match* match, int player, const char* id)
{
    uint8_t* p = player_bytes(match, player);
    const int ckind = id != NULL ? tgg_character_kind(id) : -1;
    if (p == NULL || ckind < 0 || ckind > 0xFF) {
        return -1;
    }
    p[0x0] = (uint8_t) ckind;
    return 0;
}

int tgg_match_costume(const tgg_match* match, int player)
{
    const uint8_t* p = player_bytes(match, player);
    return p != NULL ? p[0x3] : 0;
}

void tgg_match_set_costume(tgg_match* match, int player, int costume)
{
    uint8_t* p = player_bytes(match, player);
    if (p != NULL && costume >= 0 && costume <= 0xFF) {
        p[0x3] = (uint8_t) costume;
    }
}

int tgg_match_stage_kind(const tgg_match* match)
{
    return match != NULL ? (match->console[0xE] << 8 | match->console[0xF]) : -1;
}

const char* tgg_match_stage(const tgg_match* match)
{
    const int stkind = tgg_match_stage_kind(match);
    return stkind >= 0 ? tgg_stage_id(stkind) : NULL;
}

int tgg_match_set_stage(tgg_match* match, const char* id)
{
    const int stkind = id != NULL ? tgg_stage_kind(id) : -1;
    if (match == NULL || stkind < 0 || stkind > 0xFFFF) {
        return -1;
    }
    tgg_match* m = match;
    m->console[0xE] = (uint8_t) (stkind >> 8);
    m->console[0xF] = (uint8_t) stkind;
    return 0;
}

void tgg_emit_match_setup(const StartMeleeData* data)
{
    tgg_match match;
    tgg_match_from_game(&match, data);
    tgg_run_match_setup(&match);
}

void tgg_emit_match_start(const StartMeleeData* data)
{
    tgg_match match;
    tgg_match_from_game(&match, data);
    tgg_run_match_start(&match);
}

/* Under TGG_POISON_ALLOC=1 every object the game allocates starts as 0xA5
 * bytes (HSD_ObjAlloc). A fighter's damage sources are read by the port for
 * every hit it takes (tgg_damage_from), so one the game never set is a crash
 * waiting for the right hit: stop on the frame it's seen instead. */
void host_check_fighters(void)
{
    static int on = -1;
    if (on < 0) {
        const char* env = getenv("TGG_POISON_ALLOC");
        on = env != NULL && env[0] == '1';
    }
    if (!on) {
        return;
    }
    const uintptr_t poison = (uintptr_t) 0xA5A5A5A5A5A5A5A5ULL;
    for (HSD_GObj* gobj = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; gobj != NULL; gobj = gobj->next) {
        const Fighter* fp = GET_FIGHTER(gobj);
        if ((uintptr_t) fp->dmg.x1868_source == poison || (uintptr_t) fp->dmg.x1894 == poison) {
            fprintf(stderr, "host: a fighter (player %d) has a damage source the game never set\n",
                fp->player_idx);
            abort();
        }
    }
}
