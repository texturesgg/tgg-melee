/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The curated layer (mods/api/curated.json): the game's state under the API's
 * own names, written once here against the game's fields. When the decomp
 * renames one, this is the file that stops compiling.
 */
#include <melee/ft/forward.h>
#include <melee/ft/inlines.h>
#include <melee/ft/kinds/ftCommon/ftCo_0A01.h>
#include <melee/ft/types.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_16F1.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/gr/stage.h>
#include <melee/if/ifstatus.h>
#include <melee/if/types.h>
#include <melee/pl/forward.h>
#include <melee/pl/player.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>

#include "host.h"
#define TGG_RUNTIME 1
#include "tgg/action.h"
#include "tgg/content.h"
#include "tgg/fighter.h"
#include "tgg/game/bridge.h"
#include "tgg/mode.h"
#include "tgg/player.h"
#include "tgg/save.h"
#include "tgg/stage.h"

#include <string.h>

int tgg_in_match(void);

_Static_assert(TGG_ACTION_CLIFF_CATCH == ftCo_MS_CliffCatch, "the action names are the game's");
_Static_assert(TGG_ACTION_FIGHTER_FIRST == ftCo_MS_Count, "fighters' own states follow");
_Static_assert(TGG_MODE_TRAINING == GM_TRAINING, "the mode names are the game's");
_Static_assert(TGG_MODE_SINGLE_BUTTON_VS == GM_SINGLE_BUTTON_VS, "the mode names are the game's");
_Static_assert(TGG_PLAYER_NONE == Gm_PKind_NA, "the player kinds are the game's");

static Fighter* fighter_of(tgg_fighter fighter)
{
    HSD_GObj* gobj = tgg_fighter_gobj(fighter);
    return gobj != NULL ? GET_FIGHTER(gobj) : NULL;
}

static int is_port(int port)
{
    return port >= 0 && port < Gm_Player_NumMax;
}

/* ---- tgg/mode.h ---------------------------------------------------------- */

int tgg_mode(void)
{
    return gm_GetCurrentGameMode();
}

int tgg_pause_screen(void)
{
    return gm_GetDbPauseFlag(1) != 0;
}

int tgg_mode_single_player(void)
{
    return gm_IsCurrently1PMode_inline() ? 1 : 0;
}

/* ---- tgg/stage.h --------------------------------------------------------- */

/* The stage is loaded: a match is being played, or its players placed */
static int stage_loaded(void)
{
    return tgg_in_match() || host_spawning_players;
}

const char* tgg_stage(void)
{
    return stage_loaded() ? tgg_stage_id(gm_GetStartMeleeRules()->stkind) : NULL;
}

static Vec3 stage_spawn(int index)
{
    Vec3 pos = { 0, 0, 0 };
    if (stage_loaded() && index >= 0 && index < 4) {
        Stage_80224E64(index, &pos);
    }
    return pos;
}

float tgg_stage_spawn_x(int index)
{
    return stage_spawn(index).x;
}

float tgg_stage_spawn_y(int index)
{
    return stage_spawn(index).y;
}

#define CAMERA(name, getter)                                                                     \
    float tgg_stage_camera_##name(void)                                                          \
    {                                                                                            \
        return stage_loaded() ? getter() : 0.0f;                                                 \
    }

CAMERA(left, Stage_GetCamBoundsLeftOffset)
CAMERA(right, Stage_GetCamBoundsRightOffset)
CAMERA(top, Stage_GetCamBoundsTopOffset)
CAMERA(bottom, Stage_GetCamBoundsBottomOffset)

#undef CAMERA

/* ---- tgg/fighter.h ------------------------------------------------------- */

const char* tgg_fighter_character(tgg_fighter fighter)
{
    return fighter_of(fighter) != NULL
               ? tgg_character_id(Player_GetPlayerCharacter(tgg_fighter_port(fighter)))
               : NULL;
}

#define READ(name, type, expr)                                                                   \
    type tgg_fighter_##name(tgg_fighter fighter)                                                \
    {                                                                                            \
        const Fighter* fp = fighter_of(fighter);                                                 \
        return fp != NULL ? (type) (expr) : (type) 0;                                            \
    }

READ(action, int, fp->motion_id)
READ(action_frame, float, fp->cur_anim_frame)
READ(x, float, fp->cur_pos.x)
READ(y, float, fp->cur_pos.y)
READ(facing, float, fp->facing_dir)
READ(grounded, int, fp->ground_or_air == GA_Ground)
READ(speed_x, float, fp->self_vel.x)
READ(speed_y, float, fp->self_vel.y)
READ(knockback_x, float, fp->x8c_kb_vel.x)
READ(knockback_y, float, fp->x8c_kb_vel.y)
READ(ground_speed, float, fp->gr_vel)
READ(percent, float, fp->dmg.x1830_percent)
READ(stocks, int, Player_GetStocks(tgg_fighter_port(fighter)))
READ(shield, float, fp->shield_health)
READ(hitlag, float, fp->dmg.x195c_hitlag_frames)
READ(jumps_used, int, fp->x1968_jumpsUsed)
READ(jumps_max, int, fp->co_attrs.max_jumps)
READ(cancel_press_age, int, fp->x67F)
READ(intangible, int, fp->x1990)
READ(cpu, int, ftCo_IsCpuControlled((Fighter*) fp))
READ(out_of_play, int, fp->x221F_b1)

#undef READ

/* ---- tgg/player.h -------------------------------------------------------- */

int tgg_player_kind(int port)
{
    return is_port(port) ? (int) Player_GetPlayerSlotType(port) : TGG_PLAYER_NONE;
}

int tgg_player_team(int port)
{
    return is_port(port) ? Player_GetTeam(port) : 0;
}

int tgg_player_stocks(int port)
{
    return is_port(port) ? Player_GetStocks(port) : 0;
}

/* The HUD camera to the screen: measured, for the 640 by 480 screen */
#define HUD_CENTER_X 355.0f
#define HUD_SCALE_X 10.8f
#define HUD_SCALE_Y 10.0f

static HSD_JObj* hud_of(int port)
{
    if (port < 0 || port >= 4) {
        return NULL;
    }
    const IfDamageState* hud = &ifStatus_GetHUDInfo()->players[port];
    return hud->HUD_parent_entity != NULL ? HSD_GObjGetHSDObj(hud->HUD_parent_entity) : NULL;
}

float tgg_player_hud_x(int port)
{
    HSD_JObj* jobj = hud_of(port);
    return jobj != NULL ? HUD_CENTER_X + HSD_JObjGetTranslationX(jobj) * HUD_SCALE_X : -1.0f;
}

float tgg_player_hud_y(int port)
{
    HSD_JObj* jobj = hud_of(port);
    return jobj != NULL ? 240.0f - HSD_JObjGetTranslationY(jobj) * HUD_SCALE_Y : -1.0f;
}

/* ---- tgg/save.h ---------------------------------------------------------- */

extern GameRules gmMainLib_DefaultGameRules;
extern struct GamePrefs gmMainLib_DefaultGamePrefs;

/* The rule's byte in `rules`, or the item switch in `prefs` */
static u8* rule_in(GameRules* rules, struct GamePrefs* prefs, int rule)
{
    switch (rule) {
    case TGG_RULE_MODE: return &rules->mode;
    case TGG_RULE_TIME_LIMIT: return &rules->time_limit;
    case TGG_RULE_STOCKS: return &rules->stock_count;
    case TGG_RULE_HANDICAP: return &rules->handicap;
    case TGG_RULE_DAMAGE_RATIO: return &rules->damage_ratio;
    case TGG_RULE_RANDOM_STAGE: return &rules->stage_sel;
    case TGG_RULE_STOCK_TIME_LIMIT: return &rules->stock_time_limit;
    case TGG_RULE_FRIENDLY_FIRE: return &rules->friendly_fire;
    case TGG_RULE_PAUSE: return &rules->pause;
    case TGG_RULE_SCORE_DISPLAY: return &rules->score_display;
    case TGG_RULE_SELF_DESTRUCTS: return &rules->unk_xc;
    case TGG_RULE_ITEM_FREQUENCY: return &prefs->item_freq;
    }
    return NULL;
}

static int rule_value(const u8* at, int rule)
{
    if (at == NULL) {
        return -1;
    }
    return rule == TGG_RULE_ITEM_FREQUENCY ? (int) (s8) *at : (int) *at;
}

int tgg_save_rule(int rule)
{
    return rule_value(rule_in(gmMainLib_GetGameRules(), gmMainLib_GetGamePrefs(), rule), rule);
}

void tgg_save_set_rule(int rule, int value)
{
    u8* at = rule_in(gmMainLib_GetGameRules(), gmMainLib_GetGamePrefs(), rule);
    if (at != NULL) {
        *at = (u8) value;
    }
}

int tgg_save_rule_default(int rule)
{
    return rule_value(rule_in(&gmMainLib_DefaultGameRules, &gmMainLib_DefaultGamePrefs, rule),
                      rule);
}

/* The Random Stage Switch bit for a stage, or -1 for one it doesn't list:
 * the game looks at the first 29 */
#define RANDOM_STAGE_BITS 29

static int random_stage_bit(const char* stage)
{
    const int stkind = stage != NULL ? tgg_stage_kind(stage) : -1;
    for (int bit = 0; stkind >= 0 && bit < RANDOM_STAGE_BITS; bit++) {
        if (gm_801641CC((u8) bit) == stkind) {
            return bit;
        }
    }
    return -1;
}

int tgg_save_random_stage(const char* stage)
{
    const int bit = random_stage_bit(stage);
    return bit >= 0 && (gmMainLib_GetGamePrefs()->stage_mask >> bit & 1) != 0;
}

void tgg_save_set_random_stage(const char* stage, int on)
{
    const int bit = random_stage_bit(stage);
    if (bit >= 0) {
        gm_801641E4((u8) bit, on ? 1 : 0);
    }
}

int tgg_save_random_stages_untouched(void)
{
    return gmMainLib_GetGamePrefs()->stage_mask == gmMainLib_DefaultGamePrefs.stage_mask;
}

int tgg_save_unlock_all(void)
{
    GmSaveData* save = &gmMainLib_GetCardData()->save_data;
    static GmSaveData before;
    memcpy(&before, save, sizeof before);
    save->x186C = 0xFF; /* unlocked features */
    gm_80164F18();      /* characters */
    gm_8016468C();      /* stages */
    gm_8017297C();      /* options */
    gm_801741FC();      /* trophies */
    return memcmp(&before, save, sizeof before) != 0;
}
