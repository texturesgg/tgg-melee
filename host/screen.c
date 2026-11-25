/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Mods' screens (tgg/screen.h) and the port's Mods page.
 *
 * Screens run in a mode of the port's own, GM_TGG_SCREEN (gmscdata.c), of
 * two states: the screen scene, which shows the main menu's background and
 * runs no logic of its own, and a VS match. The shown screen's functions are
 * called from here, once per displayed frame, and draw over the scene with
 * tgg/draw.h. Starting a match loads it as the character and stage selects
 * would (gmVsMelee_PreloadMatch) and ends the screen scene; the mode's
 * states then run the match and come back to the screen.
 *
 * The Mods page is a screen of the port's: Y on the main menu opens it. It
 * lists the loaded mods, the screens they declare, and their settings
 * (tgg/settings.h), which it changes and saves.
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
#include "tgg/input.h"
#include "tgg/game/bridge.h"
#include "tgg/screen.h"
#include "tgg/settings.h"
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

static const tgg_screen mods_page;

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

static int declared(const tgg_screen* s)
{
    screens_init();
    if (s == &mods_page) {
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

void tgg_screen_close(void)
{
    if (sc.in_scene && sc.shown != NULL) {
        sc.close = 1;
    }
}


const tgg_screen* tgg_screen_shown(void)
{
    return sc.in_scene && sc.shown != &mods_page ? sc.shown : NULL;
}

/* The mode's states (gmscdata.c host_screen_states) */
enum { STATE_SCREEN = 0, STATE_MATCH = 1, STATE_CSS = 2, STATE_SSS = 3 };

/* tgg_match_choose: the character and stage selects, then the screen again */
static struct {
    int asked;                          /* the selects open next frame */
    int stage;                          /* the stage every match plays on, or -1 */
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

int tgg_match_choose(const tgg_match_choose_how* how, void (*done)(const tgg_match* match))
{
    if (!sc.in_scene || sc.shown == NULL || how == NULL || done == NULL || ch.done != NULL) {
        return -1;
    }
    ch.vs = *gmVsMelee_GetVsData();
    if (how->start != NULL) {
        tgg_match_to_game(how->start, &ch.vs.start);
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
    if (host_online() && host_online_me() == 0) {
        host_online_post_choice(start != NULL ? (int) start->rules.stkind : -1);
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
    if (host_online() && host_online_me() != 0) {
        /* Another game hosts: it chose the stage, and this select left when it
         * said so */
        const int stage = host_online_choice();
        if (stage < 0) {
            chosen(NULL);
            return;
        }
        ch.vs.start.rules.stkind = (u16) stage;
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
        sc.shown = &mods_page;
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
        sc.from_page = sc.shown == &mods_page;
        sc.shown = sc.next;
        sc.next = NULL;
        return;
    }
    if (sc.close) {
        sc.close = 0;
        leave();
        if (sc.shown != &mods_page && sc.from_page) {
            sc.shown = &mods_page;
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

/* ---- The Mods page ------------------------------------------------------------ */

typedef enum { ROW_SCREEN, ROW_MOD, ROW_SETTING } RowKind;

typedef struct Row {
    RowKind kind;
    int index; /* the screen, or the setting */
    int mod;
} Row;

static struct {
    Row rows[256];
    int n;
    int sel;
    int top;
} page;

static void page_build(void)
{
    screens_init();
    page.n = 0;
    const int* order;
    const int n_mods = tgg_mods_order(&order);
    for (int i = 0; i < n_mods && page.n < 250; i++) {
        const int mod = order[i];
        int has = 0;
        for (int s = 0; s < g_n_screens; s++) {
            has |= g_screens[s].mod == mod && g_screens[s].screen->title != NULL;
        }
        for (int k = 0; k < tgg_mods_settings_count(); k++) {
            int m;
            const char* key;
            tgg_mods_setting(k, &m, &key);
            has |= m == mod;
        }
        if (!has) {
            continue;
        }
        page.rows[page.n++] = (Row) { ROW_MOD, i, mod };
        for (int s = 0; s < g_n_screens && page.n < 250; s++) {
            if (g_screens[s].mod == mod && g_screens[s].screen->title != NULL) {
                page.rows[page.n++] = (Row) { ROW_SCREEN, s, mod };
            }
        }
        for (int k = 0; k < tgg_mods_settings_count() && page.n < 250; k++) {
            int m;
            const char* key;
            tgg_mods_setting(k, &m, &key);
            if (m == mod) {
                page.rows[page.n++] = (Row) { ROW_SETTING, k, mod };
            }
        }
    }
}

static int selectable(int i)
{
    return i >= 0 && i < page.n && page.rows[i].kind != ROW_MOD;
}

static void page_enter(int from_match)
{
    (void) from_match;
    page_build();
    if (!selectable(page.sel)) {
        page.sel = 0;
        while (page.sel < page.n && !selectable(page.sel)) {
            page.sel++;
        }
    }
}

static void setting_value(const tgg_setting* d, char* out, size_t cap)
{
    switch (d->kind) {
    case TGG_SETTING_KIND_BOOL:
        snprintf(out, cap, "%s", *(const int*) d->var ? "On" : "Off");
        break;
    case TGG_SETTING_KIND_INT:
        snprintf(out, cap, "%d", *(const int*) d->var);
        break;
    case TGG_SETTING_KIND_CHOICE: {
        const int v = *(const int*) d->var;
        snprintf(out, cap, "%s", v >= 0 && v < d->n_choices ? d->choices[v] : "?");
        break;
    }
    default:
        snprintf(out, cap, "%s", ((const char*) d->var)[0] != '\0' ? (const char*) d->var : "(none)");
        break;
    }
}

/* Left and right step a setting; A steps it forward */
static void setting_step(int k, int dir)
{
    int mod;
    const char* key;
    const tgg_setting* d = tgg_mods_setting(k, &mod, &key);
    if (d == NULL || d->kind == TGG_SETTING_KIND_TEXT) {
        tgg_sound_menu(3);
        return;
    }
    int* v = d->var;
    switch (d->kind) {
    case TGG_SETTING_KIND_BOOL:
        *v = !*v;
        break;
    case TGG_SETTING_KIND_INT:
        *v += dir;
        *v = *v < d->min ? d->max : *v > d->max ? d->min : *v;
        break;
    default:
        *v = (*v + dir + d->n_choices) % d->n_choices;
        break;
    }
    tgg_mods_setting_changed(k);
    tgg_sound_menu(2);
}

static void page_frame(void)
{
    const uint32_t in = tgg_menu_input();
    if (in & TGG_MENU_BACK) {
        tgg_sound_menu(0);
        tgg_screen_close();
        return;
    }
    if (page.n == 0) {
        return;
    }
    if (in & (TGG_MENU_UP | TGG_MENU_DOWN)) {
        const int dir = in & TGG_MENU_UP ? -1 : 1;
        int i = page.sel;
        do {
            i = (i + dir + page.n) % page.n;
        } while (!selectable(i) && i != page.sel);
        if (i != page.sel) {
            page.sel = i;
            tgg_sound_menu(2);
        }
    }
    const Row* r = &page.rows[page.sel];
    if (r->kind == ROW_SETTING && (in & (TGG_MENU_LEFT | TGG_MENU_RIGHT | TGG_MENU_ACCEPT))) {
        setting_step(r->index, in & TGG_MENU_LEFT ? -1 : 1);
    } else if (r->kind == ROW_SCREEN && (in & TGG_MENU_ACCEPT)) {
        tgg_sound_menu(1);
        tgg_screen_open(g_screens[r->index].screen);
    }
}

#define ROW_H 35.0f
#define LIST_Y 78.0f
#define LIST_ROWS 10

static void page_draw(void)
{
    int mod_groups = 0;
    for (int i = 0; i < page.n; i++) {
        if (page.rows[i].kind == ROW_MOD) {
            mod_groups++;
        }
    }
    char sub[32] = "";
    if (mod_groups > 0) {
        snprintf(sub, sizeof sub, "%d %s", mod_groups, mod_groups == 1 ? "mod" : "mods");
    }
    tgg_ui_header("Mods", sub);

    if (page.n == 0) {
        tgg_ui_panel(110.0f, 175.0f, 420.0f, 92.0f);
        tgg_draw_text(320.0f, 208.0f, 22.0f, TGG_UI_TEXT_MUTED, TGG_ALIGN_CENTER,
                      "None of your mods have settings.");
    }
    if (page.sel < page.top) {
        page.top = page.sel;
    }
    if (page.sel >= page.top + LIST_ROWS) {
        page.top = page.sel - LIST_ROWS + 1;
    }
    if (page.top > 0 && page.rows[page.top - 1].kind == ROW_MOD && page.sel - (page.top - 1) < LIST_ROWS) {
        page.top--;
    }

    const float list_x = 56.0f;
    const float list_w = 528.0f;
    for (int i = page.top; i < page.n && i < page.top + LIST_ROWS; i++) {
        const Row* r = &page.rows[i];
        const float y = LIST_Y + ROW_H * (float) (i - page.top);
        const int on = i == page.sel;
        char text[160];
        if (r->kind == ROW_MOD) {
            tgg_draw_text_fit(text, sizeof text, 19.0f, list_w - 8.0f, tgg_mods_name(r->mod));
            tgg_draw_text(list_x + 4.0f, y + 11.0f, 19.0f, TGG_UI_TEXT_MUTED, TGG_ALIGN_LEFT, text);
            continue;
        }
        tgg_ui_row(list_x, y + 2.0f, list_w, ROW_H - 4.0f, on);
        const tgg_color fg = on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_PRIMARY;
        if (r->kind == ROW_SCREEN) {
            tgg_draw_text_fit(text, sizeof text, 21.0f, list_w - 56.0f,
                              g_screens[r->index].screen->title);
            tgg_draw_text(list_x + 16.0f, y + 7.0f, 21.0f, fg, TGG_ALIGN_LEFT, text);
            tgg_draw_text(list_x + list_w - 16.0f, y + 7.0f, 21.0f, fg, TGG_ALIGN_RIGHT, ">");
        } else {
            int mod;
            const char* key;
            const tgg_setting* d = tgg_mods_setting(r->index, &mod, &key);
            char value[512], shown[540], fit[160];
            setting_value(d, value, sizeof value);
            if (on && d->kind != TGG_SETTING_KIND_TEXT) {
                snprintf(shown, sizeof shown, "< %s >", value);
            } else {
                snprintf(shown, sizeof shown, "%s", value);
            }
            tgg_draw_text_fit(fit, sizeof fit, 20.0f, 232.0f, shown);
            const float val_w = tgg_draw_text_width(20.0f, fit);
            const float label_max = list_w - 48.0f - val_w;
            tgg_draw_text_fit(text, sizeof text, 20.0f, label_max > 180.0f ? label_max : 180.0f,
                              d->label != NULL ? d->label : key);
            tgg_draw_text(list_x + 16.0f, y + 8.0f, 20.0f, fg, TGG_ALIGN_LEFT, text);
            tgg_draw_text(list_x + list_w - 16.0f, y + 8.0f, 20.0f,
                          on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_GOLD, TGG_ALIGN_RIGHT, fit);
        }
    }
    tgg_ui_scrollbar(list_x + list_w + 8.0f, LIST_Y + 2.0f, ROW_H * LIST_ROWS - 4.0f, page.top,
                     LIST_ROWS, page.n);

    if (page.n > 0 && page.rows[page.sel].kind == ROW_SCREEN) {
        const tgg_ui_hint hints[] = {
            { TGG_UI_BTN_A, "Open" },
            { TGG_UI_BTN_B, "Back" },
        };
        tgg_ui_footer_hints(hints, 2);
    } else if (page.n > 0 && page.rows[page.sel].kind == ROW_SETTING) {
        const tgg_ui_hint hints[] = {
            { TGG_UI_BTN_LR, "Change" },
            { TGG_UI_BTN_B, "Back" },
        };
        tgg_ui_footer_hints(hints, 2);
    } else {
        const tgg_ui_hint hints[] = {
            { TGG_UI_BTN_B, "Back" },
        };
        tgg_ui_footer_hints(hints, 1);
    }
}

static const tgg_screen mods_page = {
    .enter = page_enter,
    .frame = page_frame,
    .draw = page_draw,
};

const tgg_screen* host_mods_screen(void)
{
    return &mods_page;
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
