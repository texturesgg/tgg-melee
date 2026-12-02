/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The curated layer (mods/api/curated.json): the game's state under the API's
 * own names, written once here against the game's fields. When the decomp
 * renames one, this is the file that stops compiling.
 */
#include <melee/ft/forward.h>
#include <melee/ft/inlines.h>
#include <melee/ft/kinds/ftCommon/ftCo_0A01.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ft_0892.h>
#include <melee/ft/ftanim.h>
#include <melee/ft/ftcoll.h>
#include <melee/ft/ftchangeparam.h>
#include <melee/ft/ftcommon.h>
#include <melee/ft/ftdata.h>
#include <melee/ft/ftmetal.h>
#include <melee/ft/ftparts.h>
#include <melee/ft/kinds/ftCommon/ftCo_Fall.h>
#include <melee/ft/types.h>
#include <melee/it/types.h>
#include <melee/kind_table.h>
#include <melee/mp/forward.h>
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
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/id.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mtx.h>
#include <sysdolphin/baselib/random.h>

#include "host.h"
#define TGG_RUNTIME 1
#include "tgg/action.h"
#include "tgg/content.h"
#include "tgg/draw.h"
#include "tgg/fighter.h"
#include "tgg/internal/emit.h"
#include "tgg/game/bridge.h"
#include "tgg/gen/write-events.h"
#include "tgg/item.h"
#include "tgg/mode.h"
#include "tgg/pad.h"
#include "tgg/player.h"
#include "tgg/save.h"
#include "tgg/random.h"
#include "tgg/session.h"
#include "tgg/stage.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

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

/*
 * A sim write runs only from the events the table lists for it
 * (tgg/gen/write-events.h): anywhere else it changes nothing and the log says
 * so, once per call.
 */
static int may_write(const char* name, const char* const* events, int* told)
{
    const char* running = tgg_event_running();
    for (int i = 0; running != NULL && events[i] != NULL; i++) {
        if (strcmp(events[i], running) == 0) {
            return 1;
        }
    }
    if (!*told) {
        *told = 1;
        char list[256] = "";
        for (int i = 0; events[i] != NULL; i++) {
            if (strlen(list) + strlen(events[i]) + 3 < sizeof list) {
                strcat(list, i == 0 ? "" : ", ");
                strcat(list, events[i]);
            }
        }
        fprintf(stderr, "mods: %s does nothing when called from %s. It only works from %s\n", name,
                running != NULL ? running : "outside an event", list);
    }
    return 0;
}

#define MAY_WRITE(name)                                                                          \
    static int told_;                                                                            \
    if (!may_write(#name, tgg_events_for_##name, &told_)) {                                      \
        return;                                                                                  \
    }

/* ---- tgg/mode.h ---------------------------------------------------------- */

int tgg_mode(void)
{
    return gm_GetCurrentGameMode();
}

int tgg_mode_pause_screen(void)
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
    return stage_loaded() ? tgg_content_stage_id(gm_GetStartMeleeRules()->stkind) : NULL;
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

#define BLAST_ZONE(name, getter)                                                                 \
    float tgg_stage_blast_zone_##name(void)                                                      \
    {                                                                                            \
        return stage_loaded() ? getter() : 0.0f;                                                 \
    }

BLAST_ZONE(left, Stage_GetBlastZoneLeftOffset)
BLAST_ZONE(right, Stage_GetBlastZoneRightOffset)
BLAST_ZONE(top, Stage_GetBlastZoneTopOffset)
BLAST_ZONE(bottom, Stage_GetBlastZoneBottomOffset)

#undef BLAST_ZONE

#undef CAMERA

/* ---- tgg/fighter.h ------------------------------------------------------- */

const char* tgg_fighter_character(tgg_fighter fighter)
{
    return fighter_of(fighter) != NULL
               ? tgg_content_character_id(Player_GetPlayerCharacter(tgg_fighter_port(fighter)))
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

READ(controller, int, fp->pad_port < 4 ? fp->pad_port : -1)
READ(stick_x, float, fp->input.lstick[0].x)
READ(stick_y, float, fp->input.lstick[0].y)
READ(stick_prev_x, float, fp->input.lstick[1].x)
READ(stick_prev_y, float, fp->input.lstick[1].y)
READ(cstick_x, float, fp->input.cstick[0].x)
READ(cstick_y, float, fp->input.cstick[0].y)
/* The buttons a controller has (TGG_BUTTON_*): not the game's own shield bit */
READ(buttons, int, fp->input.held_buttons[0] & 0x1F7Fu)
READ(buttons_pressed, int, fp->input.pressed_buttons & 0x1F7Fu)
READ(trigger, float, fp->input.triggers[0])
READ(stick_x_age, int, fp->active_timer.lstick.x)
READ(stick_y_age, int, fp->active_timer.lstick.y)
READ(stick_x_age_kept, int, fp->active_sticky.lstick.x)
READ(stick_y_age_kept, int, fp->active_sticky.lstick.y)
READ(on_platform, int, fp->coll_data.floor.index != -1 && (fp->coll_data.floor.flags & LINE_FLAG_PLATFORM))

#undef READ

const char* tgg_fighter_behaves_as(tgg_fighter fighter)
{
    const Fighter* fp = fighter_of(fighter);
    return fp != NULL ? tgg_content_character_id(host_registry_character_of(FT_CODE(fp->kind))) : NULL;
}

/* ---- Fighter writes ------------------------------------------------------ */

static Fighter_GObj* writable(tgg_fighter fighter)
{
    return tgg_fighter_gobj(fighter);
}

void tgg_fighter_set_x(tgg_fighter fighter, float x)
{
    MAY_WRITE(tgg_fighter_set_x);
    Fighter_GObj* gobj = writable(fighter);
    if (gobj != NULL) {
        GET_FIGHTER(gobj)->cur_pos.x = host_clamp(x, HOST_POSITION_LIMIT);
    }
}

void tgg_fighter_set_y(tgg_fighter fighter, float y)
{
    MAY_WRITE(tgg_fighter_set_y);
    Fighter_GObj* gobj = writable(fighter);
    if (gobj != NULL) {
        GET_FIGHTER(gobj)->cur_pos.y = host_clamp(y, HOST_POSITION_LIMIT);
    }
}

void tgg_fighter_set_speed_x(tgg_fighter fighter, float speed)
{
    MAY_WRITE(tgg_fighter_set_speed_x);
    Fighter_GObj* gobj = writable(fighter);
    if (gobj != NULL) {
        GET_FIGHTER(gobj)->self_vel.x = host_clamp(speed, HOST_SPEED_LIMIT);
    }
}

void tgg_fighter_set_speed_y(tgg_fighter fighter, float speed)
{
    MAY_WRITE(tgg_fighter_set_speed_y);
    Fighter_GObj* gobj = writable(fighter);
    if (gobj != NULL) {
        GET_FIGHTER(gobj)->self_vel.y = host_clamp(speed, HOST_SPEED_LIMIT);
    }
}

void tgg_fighter_set_percent(tgg_fighter fighter, float percent)
{
    MAY_WRITE(tgg_fighter_set_percent);
    Fighter_GObj* gobj = writable(fighter);
    if (gobj == NULL || percent != percent) {
        return;
    }
    Fighter* fp = GET_FIGHTER(gobj);
    fp->dmg.x1830_percent = percent < 0 ? 0 : percent > 999 ? 999 : percent;
    Player_SetHPByIndex(fp->player_idx, fp->is_sub_fighter, fp->dmg.x1830_percent);
}

void tgg_fighter_set_facing(tgg_fighter fighter, float facing)
{
    MAY_WRITE(tgg_fighter_set_facing);
    Fighter_GObj* gobj = writable(fighter);
    if (gobj != NULL && facing != 0) {
        GET_FIGHTER(gobj)->facing_dir = facing < 0 ? -1.0f : 1.0f;
    }
}

void tgg_fighter_set_stocks(tgg_fighter fighter, int stocks)
{
    MAY_WRITE(tgg_fighter_set_stocks);
    if (writable(fighter) != NULL) {
        Player_SetStocks(tgg_fighter_port(fighter), stocks < 0 ? 0 : stocks > 99 ? 99 : stocks);
    }
}

int tgg_fighter_enter_action(tgg_fighter fighter, int action)
{
    static int told;
    if (!may_write("tgg_fighter_enter_action", tgg_events_for_tgg_fighter_enter_action, &told)) {
        return 0;
    }
    Fighter_GObj* gobj = writable(fighter);
    if (gobj == NULL) {
        return 0;
    }
    const int grounded = GET_FIGHTER(gobj)->ground_or_air == GA_Ground;
    if (action == TGG_ACTION_WAIT && grounded) {
        ft_8008A2BC(gobj);
        return 1;
    }
    if (action == TGG_ACTION_FALL && !grounded) {
        ftCo_Fall_Enter(gobj);
        return 1;
    }
    return 0;
}

void tgg_fighter_set_intangible(tgg_fighter fighter, int frames)
{
    MAY_WRITE(tgg_fighter_set_intangible);
    Fighter_GObj* gobj = writable(fighter);
    if (gobj != NULL && frames > 0) {
        ftColl_8007B760(gobj, frames);
    }
}

float tgg_fighter_attribute(tgg_fighter fighter, int attribute)
{
    Fighter* fp = fighter_of(fighter);
    float value;
    return fp != NULL && pc_attribute_get(fp, attribute, &value) ? value : 0;
}

void tgg_fighter_set_attribute(tgg_fighter fighter, int attribute, float value)
{
    MAY_WRITE(tgg_fighter_set_attribute);
    Fighter_GObj* gobj = writable(fighter);
    if (gobj != NULL) {
        pc_attribute_set(gobj, attribute, value);
    }
}

/* ---- tgg/random.h -------------------------------------------------------- */

int tgg_random(int n)
{
    static int told;
    if (n < 1 || !may_write("tgg_random", tgg_events_for_tgg_random, &told)) {
        return 0;
    }
    return HSD_Randi(n);
}

float tgg_random_float(void)
{
    static int told;
    if (!may_write("tgg_random_float", tgg_events_for_tgg_random_float, &told)) {
        return 0;
    }
    return HSD_Randf();
}

/* ---- tgg/item.h ---------------------------------------------------------- */

static Item* item_of(tgg_item item)
{
    HSD_GObj* gobj = host_item_gobj(item);
    return gobj != NULL ? gobj->user_data : NULL;
}

int tgg_item_kind(tgg_item item)
{
    const Item* ip = item_of(item);
    return ip != NULL ? (int) ip->kind : -1;
}

float tgg_item_x(tgg_item item)
{
    const Item* ip = item_of(item);
    return ip != NULL ? ip->pos.x : 0.0f;
}

float tgg_item_y(tgg_item item)
{
    const Item* ip = item_of(item);
    return ip != NULL ? ip->pos.y : 0.0f;
}

tgg_fighter tgg_item_owner(tgg_item item)
{
    const Item* ip = item_of(item);
    return ip != NULL ? tgg_fighter_of(ip->owner) : TGG_NO_FIGHTER;
}

/* ---- tgg/pad.h ----------------------------------------------------------- */

/* The newest entry of the controller queue: this frame's input */
static const PADStatus* pad_now(int port)
{
    if (port < 0 || port >= 4) {
        return NULL;
    }
    const PadLibData* lib = &HSD_PadLibData;
    if (lib->queue == NULL || lib->qnum == 0) {
        return NULL;
    }
    return &lib->queue[lib->qread == 0 ? lib->qnum - 1 : lib->qread - 1].stat[port];
}

#define PAD(name, field)                                                                         \
    int tgg_pad_##name(int port)                                                                 \
    {                                                                                            \
        const PADStatus* pad = pad_now(port);                                                    \
        return pad != NULL ? pad->field : 0;                                                     \
    }

PAD(stick_x, stickX)
PAD(stick_y, stickY)
PAD(cstick_x, substickX)
PAD(cstick_y, substickY)

#undef PAD

float tgg_pad_dash_threshold(void)
{
    return p_ftCommonData != NULL ? p_ftCommonData->dash_smash_stick_threshold : 0;
}

float tgg_pad_sdi_threshold(void)
{
    return p_ftCommonData != NULL ? p_ftCommonData->sdi_min_stick_mag : 0;
}

float tgg_pad_tumble_threshold(void)
{
    return p_ftCommonData != NULL ? p_ftCommonData->x210 : 0;
}

float tgg_pad_spot_dodge_threshold(void)
{
    return p_ftCommonData != NULL ? p_ftCommonData->x314 : 0;
}

int tgg_pad_roll_frames(void)
{
    return p_ftCommonData != NULL ? p_ftCommonData->x320 : 0;
}

/* ---- tgg/player.h -------------------------------------------------------- */

int tgg_player_kind(tgg_player port)
{
    return is_port(port) ? (int) Player_GetPlayerSlotType(port) : TGG_PLAYER_NONE;
}

int tgg_player_team(tgg_player port)
{
    return is_port(port) ? Player_GetTeam(port) : 0;
}

int tgg_player_stocks(tgg_player port)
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
    if (HSD_GObjPLinkHead == NULL) {
        return NULL; /* before the game has made its lists */
    }
    /* The game doesn't clear the pointer when the scene ends and frees the
     * HUD, so only one still in the HUD's list (ifstatus.c, link 15) is read */
    for (HSD_GObj* g = HSD_GObjPLinkHead[0xF]; g != NULL && hud->HUD_parent_entity != NULL;
         g = g->next) {
        if (g == hud->HUD_parent_entity) {
            return HSD_GObjGetHSDObj(g);
        }
    }
    return NULL;
}

float tgg_player_hud_x(tgg_player port)
{
    HSD_JObj* jobj = hud_of(port);
    if (jobj == NULL) {
        return -1.0f;
    }
    /* The game's 640 columns fill the window, which drawing widens past 640
     * when it's wider than 4:3 (same mapping as tgg_draw_world_to_screen). */
    const float x = HUD_CENTER_X + HSD_JObjGetTranslationX(jobj) * HUD_SCALE_X;
    const tgg_rect b = tgg_draw_bounds();
    return b.x + x * b.w / 640.0f;
}

float tgg_player_hud_y(tgg_player port)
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
    const int stkind = stage != NULL ? tgg_content_stage_number(stage) : -1;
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
    /* gm_8017297C only clears pending notice bits for entries that were still
     * locked; a fresh save that rolls Birdo as its starter trophy already has
     * Mushroom Kingdom II unlocked with its notice bit set in x1B40. */
    memset(save->x1B40, 0, sizeof save->x1B40);
    gm_801741FC();      /* trophies */
    return memcmp(&before, save, sizeof before) != 0;
}

/* ---- Offline in-place fighter costume hot-swap ---------------------------------- */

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

    int reloaded_kind[12];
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

            bool was_cleared[5];
            for (int i = 0; i < 5; i++) {
                was_cleared[i] = fp->x5AC.cleared[i];
            }

            hotload_register_ids(root_jobj, cs->joint);
            ftPartsPObjSetDefaultClass();
            hotload_replace_dobjs(root_jobj, cs->joint);
            hotload_resolve_dobj_refs(root_jobj, cs->joint);
            ftPartsPObjClearDefaultClass();
            hotload_unregister_ids(root_jobj, cs->joint);

            fp->x108_costume_joint = cs->joint;
            if (fp->dobj_list.data != NULL) {
                memset(fp->dobj_list.data, 0, sizeof(HSD_DObj*) * 124);
            }
            ftParts_SetupParts(gobj);
            ftAnim_80070308(gobj);
            if (fp->x203C.data != NULL && fp->ft_data != NULL && fp->ft_data->x5C != NULL) {
                memset(fp->x203C.data, 0, sizeof(HSD_DObj*) * 32);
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
