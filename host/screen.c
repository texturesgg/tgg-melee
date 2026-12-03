/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Mods' screens (tgg/screen.h) runtime.
 *
 * Screens run in a mode of the port's own, GM_TGG_SCREEN (gmscdata.c), of
 * two states: the screen scene, which shows the main menu's background and
 * runs no logic of its own, and a VS match. The shown screen's functions are
 * called from here, once per displayed frame, and draw over the scene with
 * tgg/draw.h. Starting a match loads it as the character and stage selects
 * would (gmVsMelee_PreloadMatch) and ends the screen scene; the mode's
 * states then run the match and come back to the screen.
 *
 * The port's built-in Mods page lives in host/mods_page.c.
 */
#include <melee/gm/forward.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/gmvsmelee.h>
#include <melee/gm/types.h>
#include <melee/lb/lbarchive.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/types.h>
#include <melee/sc/types.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/fog.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjobject.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>

#include <dolphin/vi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "tgg_mods.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/content.h"
#include "tgg/draw.h"
#include "tgg/events.h"
#include "tgg/game/bridge.h"
#include "tgg/screen.h"
#include "ui.h"

StartMeleeData host_screen_start;
MatchExitInfo host_screen_exit;

/* Every declared screen, in load order */
typedef struct Screen {
    int mod;
    const char* id;
    char* full_id; /* "<mod id>/<id>" */
    const tgg_screen* screen;
} Screen;

static Screen* g_screens;
static int g_n_screens = -1;

static struct {
    int in_scene;               /* the screen scene is running */
    const tgg_screen* shown;    /* in it */
    int entered;                /* shown's enter ran */
    int from_match;             /* back from a match it started */
    const tgg_screen* next;     /* to show at the end of the frame */
    int close;                  /* tgg_screen_close was called */
    int play;                   /* tgg_screen_play_match was called */
    int entering_match;         /* host_screen_match_enter is entering its match */
    int match_rules;            /* host_screen_match_rules has a match to put in */
    int from_page;              /* shown was opened from the Mods page */
    int leave_to;               /* a mode to close to, other than the menu (0: the menu) */
    unsigned menu_top_frame;    /* the main menu's top level last showed */
} sc;

static void collect(int mod, const char* symbol, const void* fn, void* user)
{
    (void) user;
    if (strncmp(symbol, "screen:", 7) != 0) {
        return;
    }
    g_screens = realloc(g_screens, (size_t) (g_n_screens + 1) * sizeof *g_screens);
    const size_t len = strlen(tgg_mods_id(mod)) + 1 + strlen(symbol + 7) + 1;
    char* full_id = malloc(len);
    if (g_screens == NULL || full_id == NULL) {
        abort();
    }
    snprintf(full_id, len, "%s/%s", tgg_mods_id(mod), symbol + 7);
    g_screens[g_n_screens++] = (Screen) { mod, symbol + 7, full_id, fn };
}

static void screens_init(void)
{
    if (g_n_screens >= 0) {
        return;
    }
    g_n_screens = 0;
    tgg_mods_each_record(TGG_KIND_CONTENT, collect, NULL);
}

int host_screens_count(void)
{
    screens_init();
    return g_n_screens;
}

const tgg_screen* host_screens_get(int index, int* mod_out)
{
    screens_init();
    if (index < 0 || index >= g_n_screens) {
        return NULL;
    }
    if (mod_out != NULL) {
        *mod_out = g_screens[index].mod;
    }
    return g_screens[index].screen;
}

static int declared(const tgg_screen* s)
{
    screens_init();
    if (s == host_mods_screen()) {
        return 1;
    }
    for (int i = 0; i < g_n_screens; i++) {
        if (g_screens[i].screen == s) {
            return 1;
        }
    }
    return 0;
}

/* The mod that declared screen `s`, or -1 (the Mods page, an unknown one) */
static int screen_mod(const tgg_screen* s)
{
    for (int i = 0; i < g_n_screens; i++) {
        if (g_screens[i].screen == s) {
            return g_screens[i].mod;
        }
    }
    return -1;
}

/* ---- The API ---------------------------------------------------------------- */

/* "<mod id>/<id>" of a declared screen, or NULL */
static const char* full_id_of(const tgg_screen* s)
{
    for (int i = 0; i < g_n_screens; i++) {
        if (g_screens[i].screen == s) {
            return g_screens[i].full_id;
        }
    }
    return NULL;
}

const tgg_screen* host_screen_by_id(const char* id)
{
    screens_init();
    for (int i = 0; i < g_n_screens; i++) {
        if (strcmp(g_screens[i].full_id, id) == 0) {
            return g_screens[i].screen;
        }
    }
    return NULL;
}

int tgg_screen_open(const tgg_screen* screen)
{
    if (screen == NULL || !declared(screen)) {
        return -1;
    }
    if (tgg_mods_is_off(screen_mod(screen))) {
        return -1; /* an offline mod's, during a netplay session */
    }
    /* In a session a shared screen is the host's to open, on every game */
    const int online = screen->shared && host_online();
    if (online && host_online_me() != 0 && !host_online_following()) {
        return -1;
    }
    int r = -1;
    if (sc.in_scene) {
        sc.next = screen;
        r = 0;
    } else if (gm_GetCurrentGameMode() == GM_MENU && !tgg_in_match()) {
        /* The menu leaves for the screen mode, which shows it */
        sc.next = screen;
        mn_80229860(GM_TGG_SCREEN);
        r = 0;
    }
    if (r == 0 && online && host_online_me() == 0) {
        host_online_open(full_id_of(screen));
    }
    return r;
}

const tgg_screen* tgg_screen_shown(void)
{
    return sc.in_scene && sc.shown != host_mods_screen() ? sc.shown : NULL;
}

/* The mode's states (gmscdata.c host_screen_states) */
enum { STATE_SCREEN = 0, STATE_MATCH = 1, STATE_CSS = 2, STATE_SSS = 3 };

/* tgg_match_choose: the character and stage selects, then the screen again */
static struct {
    int asked;                          /* the selects open next frame */
    int stage;                          /* the stage every match plays on, or -1 */
    int shared;                         /* opened from a shared screen while online */
    VsModeData vs;                      /* what the selects start from and leave */
    void (*done)(const tgg_match*); /* waiting for the choice */
    int have;                           /* the choice is made: `done` gets it */
    int backed_out;
    tgg_match result;
} ch;

CSSData host_choose_css;
SSSData host_choose_sss;

int host_screen_choosing(void)
{
    return ch.done != NULL && !ch.have;
}

int host_screen_choosing_shared(void)
{
    return host_screen_choosing() && ch.shared;
}

void host_screen_leave_to_menu(void)
{
    ch.asked = 0;
    ch.done = NULL;
    ch.have = 0;
    sc.play = 0;
    sc.next = NULL;
    sc.close = 0;
    sc.from_page = 0;
    sc.shown = NULL;
    sc.in_scene = 0;
    gm_ChangeGameModeAfterCurrentScene(GM_MENU);
    gm_801A4B60();
}

void tgg_screen_close(void)
{
    if (sc.in_scene && sc.shown != NULL) {
        sc.close = 1;
    } else if (!sc.in_scene && ch.done != NULL && !ch.have) {
        host_screen_leave_to_menu();
    }
}

int tgg_match_choose(const tgg_match_choose_how* how, void (*done)(const tgg_match* match))
{
    if (!sc.in_scene || sc.shown == NULL || how == NULL || done == NULL || ch.done != NULL) {
        return -1;
    }
    ch.vs = *gmVsMelee_GetVsData();
    ch.shared = host_online() && sc.shown->shared != 0;
    if (how->start != NULL) {
        tgg_match_to_game(how->start, &ch.vs.start);
    } else if (!ch.shared) {
        /* Solo character select without preset slots (e.g. picking before or
         * between matchmaking games): open only port 1 so doors 2-4 stay
         * closed unless the player opens them, and clear Teams so a solo pick
         * can start. */
        ch.vs.start.players[0].slot_type = Gm_PKind_Human;
        for (int i = 1; i < 4; i++) {
            ch.vs.start.players[i].slot_type = Gm_PKind_NA;
        }
        ch.vs.start.rules.is_teams = 0;
    }
    ch.stage = how->stage != NULL ? tgg_content_stage_number(how->stage) : -1;
    ch.done = done;
    ch.have = 0;
    ch.asked = 1;
    return 0;
}

void host_screen_stop(void)
{
    if (sc.in_scene && sc.shown != NULL) {
        sc.close = 1;
        sc.play = 0;
        sc.next = NULL;
        ch.asked = 0;
        ch.done = NULL;
    }
}

int tgg_screen_play_match(const tgg_match* match)
{
    if (!sc.in_scene || sc.shown == NULL || match == NULL) {
        return -1;
    }
    tgg_match_to_game(match, &host_screen_start);
    sc.play = 1;
    return 0;
}

int tgg_match_finish(void)
{
    if (!tgg_in_match()) {
        return -1;
    }
    gm_801A4B60();
    return 0;
}

void host_screen_match_rules(StartMeleeData* start)
{
    if (sc.match_rules) {
        sc.match_rules = 0;
        *start = host_screen_start;
    }
}

/* ---- The mode's states ------------------------------------------------------- */

void host_screen_match_enter(GameModeState* state)
{
    static VsModeData vs;
    memset(&vs, 0, sizeof vs);
    vs.start = host_screen_start;
    sc.match_rules = 1;
    sc.entering_match = 1;
    gmVsMelee_EnterVs(state, &vs, NULL, NULL);
    sc.entering_match = 0;
}

int host_screen_match_entering(void)
{
    return sc.entering_match;
}

void host_screen_match_exit(GameModeState* state)
{
    (void) state;
    sc.from_match = 1;
    gm_SetNextGameModeStateId(STATE_SCREEN);
}

/* The choice is made (or the players backed out): the screen comes back and
 * gets it. Online, the host tells the other games. */
static void chosen(const StartMeleeData* start)
{
    ch.backed_out = start == NULL;
    if (start != NULL) {
        tgg_match_from_game(&ch.result, start);
    }
    ch.have = 1;
    gm_SetNextGameModeStateId(STATE_SCREEN);
    if (ch.shared && host_online() && host_online_me() == 0) {
        host_online_post_choice(start);
    }
}

void host_choose_css_enter(GameModeState* state)
{
    gmVsMelee_EnterCss(state, &ch.vs, VS_MELEE);
}

void host_choose_css_exit(GameModeState* state)
{
    CSSData* css = gm_GetGameModeStateExitData(state);
    if (css->pending_scene_change == CSSPendingSceneChange_2) {
        chosen(NULL);
        return;
    }
    ch.vs = css->vs;
    if (ch.shared && host_online() && host_online_me() != 0) {
        /* Another game hosts: it chose the rules and stage, and this select
         * left when it said so */
        const int stage = host_online_choice(&ch.vs.start);
        if (stage < 0) {
            chosen(NULL);
            return;
        }
        chosen(&ch.vs.start);
        return;
    }
    if (ch.stage >= 0) {
        ch.vs.start.rules.stkind = (u16) ch.stage;
        chosen(&ch.vs.start);
        return;
    }
    gm_SetNextGameModeStateId(STATE_SSS);
}

void host_choose_sss_enter(GameModeState* state)
{
    gmVsMelee_EnterSss(state, &ch.vs);
}

void host_choose_sss_exit(GameModeState* state)
{
    SSSData* sss = gm_GetGameModeStateExitData(state);
    if (!sss->start_game) {
        gm_SetNextGameModeStateId(STATE_CSS); /* back to the character select */
        return;
    }
    ch.vs = sss->vs;
    chosen(&ch.vs.start);
}

/* ---- The scene: the main menu's background ------------------------------------ */

static struct {
    StaticModelDesc back;
    HSD_CObjDesc* cam;
    LightList** lights;
    HSD_FogDesc* fog;
    HSD_GObj* fog_gobj;
} bg;

static void fog_draw(HSD_GObj* gobj, intptr_t pass)
{
    (void) pass;
    HSD_FogSet(gobj->hsd_obj);
}

static void camera_draw(HSD_GObj* gobj, intptr_t pass)
{
    (void) pass;
    HSD_Fog* fog = bg.fog_gobj->hsd_obj;
    if (HSD_CObjSetCurrent(gobj->hsd_obj)) {
        HSD_SetEraseColor(fog->color.r, fog->color.g, fog->color.b, fog->color.a);
        HSD_CObjEraseScreen(gobj->hsd_obj, 1, 0, 1);
        HSD_GObj_80390ED0(gobj, 7);
        HSD_CObjEndCurrent();
    }
}

static void back_anim(HSD_GObj* gobj)
{
    HSD_JObjAnimAll(gobj->hsd_obj);
}

void host_screen_scene_enter(void* data)
{
    (void) data;
    lbArchive_LoadSymbols("MnMaAll", &bg.back.joint, "MenMainBack_Top_joint", &bg.back.animjoint,
                          "MenMainBack_Top_animjoint", &bg.back.matanim_joint,
                          "MenMainBack_Top_matanim_joint", &bg.back.shapeanim_joint,
                          "MenMainBack_Top_shapeanim_joint", &bg.cam, "ScMenMain_cam_int1_camera",
                          &bg.lights, "ScMenMain_scene_lights", &bg.fog, "ScMenMain_fog", NULL);

    HSD_GObj* gobj = GObj_Create(1, 2, 0x80);
    HSD_GObjObject_80390A70(gobj, HSD_GObj_FogKind, HSD_FogLoadDesc(bg.fog));
    GObj_SetupGXLink(gobj, fog_draw, 1, 0x80);
    bg.fog_gobj = gobj;

    gobj = GObj_Create(2, 3, 0x80);
    HSD_GObjObject_80390A70(gobj, HSD_GObj_CameraKind, HSD_CObjLoadDesc(bg.cam));
    GObj_SetupGXLinkMax(gobj, camera_draw, 0);
    gobj->gxlink_prios = 0x7F;

    gobj = GObj_Create(3, 4, 0x80);
    GObj_SetupGXLink(gobj, HSD_GObj_LObjCallback, 0, 0x80);
    HSD_GObjObject_80390A70(gobj, HSD_GObj_LightKind, lb_80011AC4(bg.lights));

    gobj = GObj_Create(4, 5, 0x80);
    HSD_JObj* jobj = HSD_JObjLoadJoint(bg.back.joint);
    HSD_GObjObject_80390A70(gobj, HSD_GObj_JObjKind, jobj);
    GObj_SetupGXLink(gobj, HSD_GObj_JObjCallback, 2, 0x80);
    HSD_GObj_SetupProc(gobj, back_anim, 0);
    HSD_JObjAddAnimAll(jobj, bg.back.animjoint, bg.back.matanim_joint, bg.back.shapeanim_joint);
    HSD_JObjReqAnimAll(jobj, 0.0f);
    HSD_JObjAnimAll(jobj);

    /* The menus' music goes on */
    lbAudioAx_80023F28(gmMainLib_8015ECB0());

    sc.in_scene = 1;
    sc.entered = 0;
    if (sc.next != NULL) {
        sc.shown = sc.next;
        sc.next = NULL;
        sc.from_match = 0;
    } else if (sc.shown == NULL) {
        sc.shown = host_mods_screen();
    }
}

void host_screen_scene_exit(void* data)
{
    (void) data;
    sc.in_scene = 0;
}

/* ---- Each frame -------------------------------------------------------------- */

static void leave(void)
{
    if (sc.shown != NULL && sc.entered && sc.shown->leave != NULL) {
        sc.shown->leave();
    }
    sc.entered = 0;
}

void host_screens_frame(void)
{
    if (!sc.in_scene || sc.shown == NULL) {
        return;
    }
    if (!sc.entered) {
        sc.entered = 1;
        host_session_screen_entered();
        if (sc.shown->enter != NULL) {
            sc.shown->enter(sc.from_match);
        }
        sc.from_match = 0;
        if (ch.have) {
            /* Back from the selects: the screen gets what was chosen */
            void (*done)(const tgg_match*) = ch.done;
            ch.have = 0;
            ch.done = NULL;
            done(ch.backed_out ? NULL : &ch.result);
        }
    }
    if (tgg_mods_is_off(screen_mod(sc.shown))) {
        /* A netplay session started: an offline mod's screen closes */
        sc.close = 1;
    }
    host_session_screen_frame(sc.shown);
    if (ch.asked) {
        ch.asked = 0;
        sc.next = NULL;
        sc.close = 0;
        leave();
        gm_SetNextGameModeStateId(STATE_CSS);
        gm_801A4B60();
        sc.in_scene = 0;
        return;
    }
    if (sc.play) {
        sc.play = 0;
        sc.next = NULL;
        sc.close = 0;
        leave();
        /* The match state follows the screen's; the screen comes back */
        gmVsMelee_PreloadMatch(&host_screen_start);
        gm_801A4B60();
        sc.in_scene = 0;
        return;
    }
    if (sc.next != NULL) {
        leave();
        sc.from_page = sc.shown == host_mods_screen();
        sc.shown = sc.next;
        sc.next = NULL;
        return;
    }
    if (sc.close) {
        sc.close = 0;
        leave();
        if (sc.shown != host_mods_screen() && sc.from_page) {
            sc.shown = host_mods_screen();
            sc.from_page = 0;
            return;
        }
        sc.shown = NULL;
        sc.from_page = 0;
        gm_ChangeGameModeAfterCurrentScene(sc.leave_to != 0 ? sc.leave_to : GM_MENU);
        sc.leave_to = 0;
        gm_801A4B60();
        sc.in_scene = 0;
    }
}

void tgg_sound_menu(int sound)
{
    if (!tgg_in_match() && sound >= 0 && sound <= 3) {
        lbAudioAx_80024030(sound);
    }
}

/* ---- Drawing ----------------------------------------------------------------- */

void host_main_menu_top(void)
{
    sc.menu_top_frame = VIGetRetraceCount();
}

static int drawing_mod = -1;

int host_screen_drawing_mod(void)
{
    return drawing_mod;
}

void host_screens_draw(void)
{
    if (sc.in_scene && sc.shown != NULL && sc.entered && sc.shown->draw != NULL) {
        drawing_mod = screen_mod(sc.shown);
        sc.shown->draw();
        drawing_mod = -1;
    }
    /* The main menu's top level shows where the Mods page is */
    if (!sc.in_scene && gm_GetCurrentGameMode() == GM_MENU &&
        VIGetRetraceCount() - sc.menu_top_frame <= 2)
    {
        const tgg_ui_hint hint = { TGG_UI_BTN_Y, "Mods" };
        const float content_w = tgg_ui_hint_bar_width(&hint, 1, 17.0f);
        const float w = content_w + 22.0f;
        const float h = 30.0f;
        const float x = 604.0f - w;
        const float y = 440.0f;
        tgg_ui_rounded_rect(x, y, w, h, h * 0.5f, TGG_UI_BG_BAND, TGG_UI_BORDER_SUBTLE, 1.15f);
        tgg_ui_hint_bar(&hint, 1, x + w * 0.5f, y + h * 0.5f, 17.0f);
    }
}

int host_screens_leave_to(int mode)
{
    if (!sc.in_scene || sc.shown == NULL) {
        return -1;
    }
    sc.leave_to = mode;
    sc.close = 1;
    sc.from_page = 0;
    return 0;
}
