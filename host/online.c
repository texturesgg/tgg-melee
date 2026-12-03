/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Playing online through the game's own menus, while a netplay session is on
 * (tgg/session.h): the host's main menu cut down to what can be played
 * online, VS mode's character select with each game driving its own door,
 * and the host's match played by every game.
 *
 *   - The host's main menu shows VS Mode and the entries mods mark shared
 *     (host/menu.c asks host_online_menu). VS Mode takes every game to VS
 *     mode's character select.
 *   - On the character select each game drives its own door, the one of its
 *     place in the session, from its own controller (host_online_pads); the
 *     other doors show the picks the other games post. Only the host starts,
 *     once every door is ready (mncharsel.c).
 *   - The host's stage select, rules and players make the match. When it
 *     loads, the host offers it (offer_match); the others skip their stage
 *     select and play it (gmvsmelee.c).
 *
 * The games tell each other these through the provider's post: one letter,
 * then its values.
 *   'v'                                     the host: to VS mode's character select
 *   'h' kind seq tick rand n [id hash]...   a game's script state hashes
 *                                           (host/session.c)
 *   'p' ckind color team ready [costume]    a game's pick on its door; an
 *                                           added costume's content id after
 *                                           (color is its like): a game that
 *                                           has it shows it, else the like
 */
#include <dolphin/pad.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/types.h>
#include <melee/mn/forward.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/controller.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "host.h"
#define TGG_RUNTIME 1
#include "tgg/control.h"
#include "tgg/events.h"
#include "tgg/screen.h"
#include "tgg/game/bridge.h"
#include "tgg/session.h"

/* Posts wait here for the next displayed frame: the menus that make them run
 * in simulation code, which can't use the network */
#define OUT_MAX 16
static struct {
    uint8_t data[OUT_MAX][96];
    int len[OUT_MAX];
    int n;
} out;

static int post(const void* data, int len)
{
    if (data == NULL || len <= 0 || out.n == OUT_MAX || len > (int) sizeof out.data[0]) {
        return -1;
    }
    memcpy(out.data[out.n], data, (size_t) len);
    out.len[out.n++] = len;
    return 0;
}

enum { OPEN_MAX_TRIES = 300 }; /* 5s at 60fps before giving up on a shared-screen open */

static struct {
    host_online_pick picks[TGG_SESSION_MAX];
    host_online_pick posted; /* this game's, as last posted */
    int have_offer;
    StartMeleeData offer;
    int have_choice; /* the host chose (tgg_match_choose) */
    int choice;      /* its stage, or -1: it backed out */
    int choice_has_rules;
    uint8_t choice_rules[0x38];
    int backed;      /* the host backed out of the character select */
    int to_vs; /* the host went to VS mode's character select */
    char open[96]; /* the host opened this shared entry, "" for none */
    int open_tries;
} on;

static int on_was_online;

/* Players' names (tgg_session_name, at the end) */
static struct {
    char tag[32];     /* this game's Name Tag on the character select, in ASCII */
    char set[32];     /* tgg_session_set_name's */
    char posted[32];  /* this game's name as last posted */
    int was_online;
    char names[TGG_SESSION_MAX][32]; /* the other games' */
} nm;

int host_online(void)
{
    return tgg_session_players() > 1;
}

int host_online_me(void)
{
    return tgg_session_me();
}

int host_online_players(void)
{
    return tgg_session_players();
}

static int hosting(void)
{
    return host_online() && tgg_session_me() == 0;
}

/* ---- The host's main menu ------------------------------------------------- */

int host_online_menu(void)
{
    return hosting();
}

void host_online_go_vs(void)
{
    printf("online: to VS mode's character select\n");
    const uint8_t msg = 'v';
    post(&msg, 1);
}

void host_online_open(const char* id)
{
    if (id == NULL || id[0] == '\0') {
        return;
    }
    uint8_t msg[96];
    const int n = snprintf((char*) msg + 1, sizeof msg - 1, "%s", id);
    if (n <= 0 || n >= (int) sizeof msg - 1) {
        printf("online: can't open %s (screen id too long)\n", id);
        return;
    }
    msg[0] = 'o';
    printf("online: opening %s on every game\n", id);
    post(msg, 1 + n);
}

/* ---- The character select -------------------------------------------------- */

static int css_on;

int host_online_css(void)
{
    return css_on && host_online();
}

/* What the other games post for a select is cleared when this game's leaves,
 * or when it's used: a slower game's select can open after the host's picks,
 * choice or match have come */
void host_online_css_exit(void)
{
    css_on = 0;
    memset(on.picks, 0, sizeof on.picks);
    on.backed = 0;
}

void host_online_css_enter(void)
{
    css_on = 1;
    memset(&on.posted, 0, sizeof on.posted); /* this game's pick goes again */
    on.to_vs = 0;
}

const host_online_pick* host_online_pick_of(int side)
{
    return side >= 0 && side < TGG_SESSION_MAX ? &on.picks[side] : NULL;
}

void host_online_post_pick(const host_online_pick* pick)
{
    if (memcmp(pick, &on.posted, sizeof *pick) == 0) {
        return;
    }
    uint8_t msg[5 + sizeof pick->costume];
    msg[0] = 'p';
    msg[1] = (uint8_t) pick->ckind;
    msg[2] = (uint8_t) pick->color;
    msg[3] = (uint8_t) pick->team;
    msg[4] = (uint8_t) pick->ready;
    const size_t id = strnlen(pick->costume, sizeof pick->costume - 1);
    memcpy(msg + 5, pick->costume, id);
    if (post(msg, (int) (5 + id)) == 0) {
        on.posted = *pick;
    }
}

/* The host's players and rules; this game's own callbacks */
static void copy_match(StartMeleeData* out, const StartMeleeData* in)
{
    for (int i = 0; i < 6; i++) {
        out->players[i] = in->players[i];
    }
    memcpy(&out->rules, &in->rules, offsetof(StartMeleeRules, on_unpause_override));
}

int host_online_take_offer(StartMeleeData* out)
{
    if (!on.have_offer) {
        return 0;
    }
    copy_match(out, &on.offer);
    return 1;
}

int host_online_offered(void)
{
    return on.have_offer;
}

void host_online_offer_used(void)
{
    on.have_offer = 0;
}

void host_online_offer(const StartMeleeData* data, StartMeleeData* vs)
{
    if (hosting()) {
        printf("online: offering the match on stage %d\n", (int) data->rules.stkind);
        if (host_session_offer_match(data) != 0) {
            printf("online: the match couldn't be offered\n");
            return;
        }
        /* The VS data keeps the match as offered, as each joiner's does
         * (gmVsMelee_ExitCss): a tie's sudden death starts from it, and
         * the bits the match's start sets (is_vs) must be the same */
        copy_match(vs, data);
    }
}

/* This game's controller drives its own door: the first one plugged in plays
 * the port of this game's place, the other ports read as nothing. A game that
 * doesn't host can't press Start. */
void host_online_pads(void)
{
    const int me = tgg_session_me();
    int from = -1;
    for (int port = 0; port < 4 && from < 0; port++) {
        if (HSD_PadMasterStatus[port].err == PAD_ERR_NONE) {
            from = port;
        }
    }
    HSD_PadStatus mine;
    memset(&mine, 0, sizeof mine);
    if (from >= 0) {
        mine = HSD_PadMasterStatus[from];
    }
    if (me != 0) {
        mine.button &= ~(u32) HSD_PAD_START;
        mine.trigger &= ~(u32) HSD_PAD_START;
        mine.repeat &= ~(u32) HSD_PAD_START;
    }
    for (int port = 0; port < 4; port++) {
        if (port == me) {
            HSD_PadMasterStatus[port] = mine;
        } else {
            const s8 err = HSD_PadMasterStatus[port].err;
            memset(&HSD_PadMasterStatus[port], 0, sizeof HSD_PadMasterStatus[port]);
            HSD_PadMasterStatus[port].err = err;
        }
    }
}

int host_online_to_vs(void)
{
    const int r = on.to_vs;
    on.to_vs = 0;
    return r;
}

/* ---- From the other games --------------------------------------------------- */

void tgg_session_posted(int from, const void* data, int len)
{
    const uint8_t* m = data;
    if (m == NULL || len < 1 || from < 0 || from >= TGG_SESSION_MAX) {
        return;
    }
    if (m[0] == 'v' && from == 0) {
        on.to_vs = 1;
        on.open[0] = '\0';
        on.open_tries = 0;
    } else if (m[0] == 'o' && from == 0 && len > 1 && len < (int) sizeof on.open) {
        memcpy(on.open, m + 1, (size_t) (len - 1));
        on.open[len - 1] = '\0';
        on.open_tries = 0;
    } else if (m[0] == 'n' && len <= 32) {
        memcpy(nm.names[from], m + 1, (size_t) (len - 1));
        nm.names[from][len - 1] = '\0';
    } else if (m[0] == 'h') {
        host_session_hashes_posted(from, m, len);
    } else if (m[0] == 'b' && from == 0) {
        on.backed = 1;
    } else if (m[0] == 'c' && from == 0 && (len == 3 || len == 3 + 0x38)) {
        const int stage = m[1] << 8 | m[2];
        on.choice = stage == 0xFFFF ? -1 : stage;
        on.choice_has_rules = (len == 3 + 0x38 && on.choice >= 0);
        if (on.choice_has_rules) {
            memcpy(on.choice_rules, m + 3, 0x38);
        }
        on.have_choice = 1;
    } else if (m[0] == 'p' && len >= 5) {
        host_online_pick* p = &on.picks[from];
        p->known = 1;
        p->ckind = m[1];
        p->color = m[2];
        p->team = m[3];
        p->ready = m[4];
        const int id = len - 5 < (int) sizeof p->costume - 1 ? len - 5 : (int) sizeof p->costume - 1;
        memcpy(p->costume, m + 5, (size_t) id);
        p->costume[id] = '\0';
    }
}

/* The host backed out of the character select: the others' selects follow */
void host_online_post_back(void)
{
    const uint8_t msg = 'b';
    post(&msg, 1);
}

int host_online_backed(void)
{
    return on.backed;
}

/* ---- tgg_match_choose: the host's choice ---------------------------------------- */

void host_online_post_choice(const StartMeleeData* start)
{
    if (start == NULL) {
        const uint8_t msg[3] = { 'c', 0xFF, 0xFF };
        post(msg, (int) sizeof msg);
        return;
    }
    const int stage = (int) start->rules.stkind;
    tgg_match m;
    tgg_match_from_game(&m, start);
    uint8_t msg[3 + 0x38];
    msg[0] = 'c';
    msg[1] = (uint8_t) ((stage >> 8) & 0xFF);
    msg[2] = (uint8_t) (stage & 0xFF);
    memcpy(msg + 3, m.console, 0x38);
    post(msg, (int) sizeof msg);
}

int host_online_chosen(void)
{
    return on.have_choice;
}

int host_online_choice(StartMeleeData* out)
{
    const int r = on.have_choice ? on.choice : -1;
    if (r >= 0 && out != NULL) {
        if (on.choice_has_rules) {
            uint8_t console[TGG_CONSOLE_MATCH_SIZE];
            memset(console, 0, sizeof console);
            memcpy(console, on.choice_rules, 0x38);
            StartMeleeData tmp;
            memset(&tmp, 0, sizeof tmp);
            host_match_from_console(&tmp, console);
            memcpy(&out->rules, &tmp.rules, offsetof(StartMeleeRules, on_unpause_override));
        }
        out->rules.stkind = (u16) r;
    }
    on.have_choice = 0;
    on.choice_has_rules = 0;
    return r;
}

void tgg_session_match_offered(const tgg_match* match)
{
    if (match == NULL) {
        return;
    }
    tgg_match_to_game(match, &on.offer);
    printf("online: the host's match, stage %d\n", (int) on.offer.rules.stkind);
    on.have_offer = 1;
}

/* Each displayed frame: the host went to VS mode, so this game goes too */
static void names_frame(void);

static int following;

int host_online_following(void)
{
    return following;
}

void host_online_frame(void)
{
    if (!host_online()) {
        if (on_was_online) {
            on_was_online = 0;
            memset(&on, 0, sizeof on);
            css_on = 0;
        }
        out.n = 0;
        names_frame();
        return;
    }
    on_was_online = 1;
    names_frame();
    for (int i = 0; i < out.n; i++) {
        host_session_post(out.data[i], out.len[i]);
    }
    out.n = 0;
    if (!hosting() && on.open[0] != '\0') {
        /* The host opened a shared screen: this game opens it too */
        const tgg_screen* s = host_screen_by_id(on.open);
        following = 1;
        const int opened = s != NULL && tgg_screen_open(s) == 0;
        following = 0;
        if (s == NULL) {
            printf("online: the host opened %s, which isn't installed here\n", on.open);
            on.open[0] = '\0';
            on.open_tries = 0;
        } else if (opened) {
            printf("online: the host opened %s\n", on.open);
            on.open[0] = '\0';
            on.open_tries = 0;
            return;
        } else if (++on.open_tries >= OPEN_MAX_TRIES) {
            printf("online: couldn't open %s, giving up\n", on.open);
            on.open[0] = '\0';
            on.open_tries = 0;
        }
    }
    if (hosting() || !host_online_to_vs()) {
        return;
    }
    if (host_screens_leave_to(GM_VS) == 0) {
        return;
    }
    if (gm_GetCurrentGameMode() == GM_MENU && !tgg_in_match()) {
        mn_80229860(GM_VS);
    }
}

/* ---- Players' names (tgg_session_name) ---------------------------------------- */

/* A Name Tag's Shift JIS (full-width letters, digits, spaces) as ASCII; ""
 * when it has anything else, kana say, which the port's font can't draw */
static void tag_ascii(const char* in, char* out, size_t cap)
{
    size_t n = 0;
    out[0] = '\0';
    for (const uint8_t* p = (const uint8_t*) in; p != NULL && p[0] != 0 && n + 1 < cap; p += 2) {
        if (p[1] == 0) {
            break;
        }
        char c = 0;
        if (p[0] == 0x82 && p[1] >= 0x4F && p[1] <= 0x58) {
            c = (char) ('0' + (p[1] - 0x4F));
        } else if (p[0] == 0x82 && p[1] >= 0x60 && p[1] <= 0x79) {
            c = (char) ('A' + (p[1] - 0x60));
        } else if (p[0] == 0x82 && p[1] >= 0x81 && p[1] <= 0x9A) {
            c = (char) ('a' + (p[1] - 0x81));
        } else if (p[0] == 0x81 && p[1] == 0x40) {
            c = ' ';
        } else {
            out[0] = '\0';
            return;
        }
        out[n++] = c;
        out[n] = '\0';
    }
}

void host_online_set_tag(const char* sjis)
{
    tag_ascii(sjis, nm.tag, sizeof nm.tag);
}

void tgg_session_set_name(const char* name)
{
    snprintf(nm.set, sizeof nm.set, "%s", name != NULL ? name : "");
}

static const char* own_name(void)
{
    return nm.tag[0] != '\0' ? nm.tag : nm.set;
}

const char* tgg_session_name(int player)
{
    const char* name = NULL;
    if (player == tgg_session_me()) {
        name = own_name();
    } else if (player >= 0 && player < TGG_SESSION_MAX) {
        name = nm.names[player];
    }
    return name != NULL && name[0] != '\0' ? name : NULL;
}

/* Each displayed frame: this game's name goes to the others when a session
 * starts and when it changes */
static void names_frame(void)
{
    if (!host_online()) {
        if (nm.was_online) {
            nm.was_online = 0;
            nm.posted[0] = '\0';
            memset(nm.names, 0, sizeof nm.names);
        }
        return;
    }
    const char* own = own_name();
    if (!nm.was_online || strcmp(own, nm.posted) != 0) {
        uint8_t msg[1 + sizeof nm.posted];
        msg[0] = 'n';
        const size_t len = strlen(own);
        memcpy(msg + 1, own, len);
        if (post(msg, (int) (1 + len)) == 0) {
            snprintf(nm.posted, sizeof nm.posted, "%s", own);
            nm.was_online = 1;
        }
    }
}
