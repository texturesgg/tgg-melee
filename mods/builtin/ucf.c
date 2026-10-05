/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg.ucf: the Universal Controller Fix, version 0.84 (the dashback and
 * shield drop fixes), a built-in module on by default. TGG_UCF=0 turns it off.
 *
 * Both fixes make the game read what a player meant from a stick that
 * different controllers report differently:
 *
 * - Dashback. A smash input is a stick that crosses the smash threshold in
 *   one frame, and a controller that reports a fast flick across two polls
 *   enters a tilt turn instead. On the second frame of a tilt turn, a stick
 *   that moved more than 75 raw units in two frames while meeting the
 *   game's own smash conditions makes it a smash turn. Nana's pending
 *   input is rewritten so she dashes back as well.
 * - Shield drop. Rolling the stick down the rim to straight down (the Axe
 *   method) passes through the spot dodge zone first, so on a platform, with
 *   the stick held sideways past the roll window and pressed against the rim,
 *   the spot dodge threshold is -0.8 instead.
 * - Cardinals. A stick within 6 raw units of a cardinal, at the rim, reads as
 *   exactly 1.0 on that axis and 0 on the other (Zelda's Farore's Wind start
 *   excepted).
 *
 * The rules are those of github.com/AltimorTASDK/ucf (src/dashback,
 * src/shielddrop, src/pad_buffer), which implements the Gecko codes; its
 * other codes (SDI, shield SDI, tumble wiggle, dbooc, extended shield drop)
 * aren't part of 0.84 and aren't here.
 *
 * Everything it reads is the raw stick history of the controller port, which
 * it keeps in TGG_STATE, and fighter fields: it is deterministic and rolls
 * back. It uses only the public API: two events and two replacements. On, it
 * is a gameplay module, so its id and version are part of the mod-set id
 * peers compare; off, it isn't loaded and isn't part of it.
 */
#define TGG_BUILTIN_MODULE ucf
#include "tgg/builtin.h"
#include "tgg/events.h"

#include <melee/ft/fighter.h>
#include <melee/ft/ft_0DF1.h>
#include <melee/ft/ftcommon.h>
#include <melee/ft/kinds/ftCommon/ftCo_0A01.h>
#include <melee/ft/kinds/ftCommon/ftCo_Escape.h>
#include <melee/ft/kinds/ftZelda/forward.h>
#include <melee/ft/types.h>
#include <melee/mp/forward.h>
#include <melee/pl/player.h>
#include <sysdolphin/baselib/controller.h>

#include <math.h>

/* The last four raw main stick values of each controller port, newest at
 * index: UCF's pad buffer. */
#define UCF_BUFFER 4
static struct {
    s8 x[UCF_BUFFER];
    s8 y[UCF_BUFFER];
    u8 index;
} s_pad[4];
TGG_STATE(s_pad);

/* The raw stick value `back` entries before the newest. */
static s8 raw_x(int port, int back)
{
    return s_pad[port].x[(s_pad[port].index - back) & (UCF_BUFFER - 1)];
}

/* A stick flicked the length of the gate in two frames, which the game's
 * own smash check read as slow. */
static bool flicked(int port)
{
    const int delta = raw_x(port, 0) - raw_x(port, 2);
    return delta * delta > 75 * 75;
}

/* A cardinal: one axis at the rim and the other within 6 of center. */
static void snap_cardinal(s8 raw_x, s8 raw_y, float* x, float* y)
{
    const int snap = 6;
    if ((raw_x <= -80 || raw_x >= 80) && raw_y >= -snap && raw_y <= snap) {
        *x = raw_x < 0 ? -1.0f : 1.0f;
        *y = 0.0f;
    } else if ((raw_y <= -80 || raw_y >= 80) && raw_x >= -snap && raw_x <= snap) {
        *x = 0.0f;
        *y = raw_y < 0 ? -1.0f : 1.0f;
    }
}

/* Records the raw stick the fighter's input was read from and snaps its
 * cardinals, as the input is read each frame, before the fighter acts on it.
 * A computer-controlled fighter (Nana) has no controller. */
static void on_input(Fighter_GObj* gobj, tgg_input* input)
{
    Fighter* fp = GET_FIGHTER(gobj);
    if (ftCo_IsCpuControlled(fp) || fp->pad_port >= 4) {
        return;
    }
    const int port = fp->pad_port;
    const PadLibData* lib = &HSD_PadLibData;
    const int newest = (lib->qread + lib->qnum - 1) % lib->qnum;
    const PADStatus* raw = &lib->queue[newest].stat[port];

    s_pad[port].index = (s_pad[port].index + 1) & (UCF_BUFFER - 1);
    s_pad[port].x[s_pad[port].index] = raw->stickX;
    s_pad[port].y[s_pad[port].index] = raw->stickY;

    /* Farore's Wind aims with the stick's exact value */
    _Static_assert(ftZd_MS_SpecialHiStart_0 == 349, "UCF's Farore's Wind start state");
    if (fp->kind == Ft_Kind_Zelda && fp->motion_id == ftZd_MS_SpecialHiStart_0) {
        return;
    }
    snap_cardinal(raw->stickX, raw->stickY, &input->stick_x, &input->stick_y);
    snap_cardinal(raw->substickX, raw->substickY, &input->cstick_x, &input->cstick_y);
}
TGG_ON(fighter_input, on_input);

/* The second frame of a tilt turn, where the game checks for a smash turn
 * once more. */
static void on_turn(Fighter_GObj* gobj, tgg_turn* turn)
{
    Fighter* fp = GET_FIGHTER(gobj);
    if (fp->is_sub_fighter || fp->cur_anim_frame != 2.0f || fp->pad_port >= 4) {
        return;
    }
    /* The game's smash conditions, as its own check reads them */
    if (fp->input.lstick[0].x * fp->facing_dir < p_ftCommonData->dash_smash_stick_threshold ||
        fp->active_timer.lstick.x >= 2 || !flicked(fp->pad_port))
    {
        return;
    }
    turn->smash = 1;

    /* Nana replays Popo's input a few frames late: make her dash back too */
    Fighter_GObj* nana = Player_GetEntityAtIndex(fp->player_idx, 1);
    struct Fighter_x1A88_xFC_t* pending = nana != NULL ? GET_FIGHTER(nana)->cpu.x444 : NULL;
    if (pending != NULL) {
        pending->facing_dir = fp->facing_dir;
        pending->lstick.x = fp->facing_dir < 0 ? -128 : 127;
    }
}
TGG_ON(fighter_turn, on_turn);

/* Whether a spot dodge is held off for a shield drop. The stick, rolled
 * down the rim, is past the spot dodge threshold but not yet at -0.8. */
static bool blocks_spot_dodge(Fighter* fp)
{
    /* The C-stick spot dodge wins, and a roll is still possible until the
     * stick has been held sideways for the roll window */
    if (fp->input.cstick[0].y <= p_ftCommonData->x314 ||
        fp->active_timer.lstick.x < p_ftCommonData->x320)
    {
        return false;
    }
    if (fp->input.lstick[0].y <= -0.8f) {
        return false;
    }
    if (fp->coll_data.floor.index == -1 || !(fp->coll_data.floor.flags & LINE_FLAG_PLATFORM)) {
        return false;
    }
    /* On the rim: (|x| + 1)^2 + (|y| + 1)^2 > 80^2, in raw units, rounded
     * down the way the Gecko code does, so Nana's coordinates match Popo's */
    const int x = (int) fmaf(fabsf(fp->input.lstick[0].x), 80.0f, -0.0001f) + 2;
    const int y = (int) fmaf(fabsf(fp->input.lstick[0].y), 80.0f, -0.0001f) + 2;
    return x * x + y * y > 80 * 80;
}

/* The two checks that start a spot dodge: from a standing state with the
 * shield button down, and from the shield. The Gecko code holds the spot dodge
 * off at the one entry both reach; here each check returns false instead. */
static bool spot_dodge_from_state(Fighter_GObj* gobj)
{
    return !blocks_spot_dodge(GET_FIGHTER(gobj)) && TGG_ORIGINAL(ftCo_80099794)(gobj);
}
TGG_REPLACE(ftCo_80099794, spot_dodge_from_state);

static bool spot_dodge_from_shield(Fighter_GObj* gobj)
{
    return !blocks_spot_dodge(GET_FIGHTER(gobj)) && TGG_ORIGINAL(ftCo_8009980C)(gobj);
}
TGG_REPLACE(ftCo_8009980C, spot_dodge_from_shield);

TGG_BUILTIN("tgg.ucf", "0.84.0", TGG_GAMEPLAY, "TGG_UCF");
