/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Thin Melee state collector & command dispatcher for:
 *  - MEP-2 local read-only status stream (`melee_status.h`, `melee-status` crate)
 *  - Companion protocol v2 outbound loopback TCP bridge (`host/support`)
 *
 * Captures Melee match state ONCE per frame and feeds both MEP-2 and
 * Companion v2 from that single snapshot.
 */
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/pl/forward.h>
#include <melee/pl/player.h>

#ifndef MELEE_STATUS_STATIC
#define MELEE_STATUS_STATIC 1
#endif
#include <melee_status.h>

#include "host.h"
#include "support/tgg_support.h"
#include "tgg_mods.h"
#define TGG_RUNTIME 1
#include "tgg/content.h"
#include "tgg/mode.h"
#include "tgg/player.h"
#include "tgg/internal/companion.h"

int tgg_in_match(void);
extern const char tgg_game_version[];

#define COMP_MAX_HANDLERS 16

_Static_assert(sizeof(tgg_companion_online) == sizeof(TggSupportCompanionOnline) &&
                   offsetof(tgg_companion_online, state) == offsetof(TggSupportCompanionOnline, state) &&
                   offsetof(tgg_companion_online, search_ms) == offsetof(TggSupportCompanionOnline, search_ms) &&
                   offsetof(tgg_companion_online, players) == offsetof(TggSupportCompanionOnline, players) &&
                   offsetof(tgg_companion_online, room_players) == offsetof(TggSupportCompanionOnline, room_players) &&
                   offsetof(tgg_companion_online, why) == offsetof(TggSupportCompanionOnline, why),
               "TggSupportCompanionOnline must match tgg_companion_online layout");

static struct {
    int quit_requested;
    char replay_path[1024];

    MeleeStatusServer* mep2;
    int was_in_match;
    TggSupportMatchSnap latest_match;

    tgg_companion_cmd_fn handlers[COMP_MAX_HANDLERS];
    int n_handlers;
} g_comp;

static const char* current_activity(bool in_match)
{
    if (host_replay_enabled() || (g_comp.replay_path[0] != '\0' && in_match)) {
        return "replay";
    }
    if (in_match) {
        return tgg_mode() == TGG_MODE_TRAINING ? "training" : "match";
    }
    return "menu";
}

static const char* strip_melee_prefix(const char* s)
{
    if (s == NULL) {
        return NULL;
    }
    return strncmp(s, "melee/", 6) == 0 ? s + 6 : s;
}

static void capture_match_snap(TggSupportMatchSnap* out)
{
    memset(out, 0, sizeof *out);
    out->valid = 1;
    const struct StartMeleeRules* rules = gm_GetStartMeleeRules();
    const int stkind = rules != NULL ? (int) rules->stkind : -1;
    const int mkind = rules != NULL ? (int) rules->match_kind : -1;
    const char* stage_id = stkind >= 0 ? tgg_content_stage_id(stkind) : NULL;
    const char* stage_name = stage_id != NULL ? tgg_content_stage_name(stage_id) : NULL;

    out->stage_id = stkind;
    out->stage_content_id = stage_id;
    out->stage_name = stage_name;
    out->match_kind = mkind == MatchKind_Stock ? "stock"
                      : mkind == MatchKind_Coin ? "coin"
                                                : "time";

    int timer_secs = 0;
    out->has_timer = GetMatchTimer(&timer_secs) ? 1 : 0;
    out->timer_secs = out->has_timer ? timer_secs : 0;
    out->time_limit = (rules != NULL && rules->timer_enabled) ? (int) rules->time_limit : 0;
    out->teams = (rules != NULL && rules->is_teams != 0) ? 1 : 0;
    out->paused = tgg_mode_pause_screen() != 0 ? 1 : 0;

    for (int port = 0; port < 4; port++) {
        const int kind = tgg_player_kind(port);
        if (kind == TGG_PLAYER_NONE) {
            continue;
        }
        TggSupportMatchPlayer* p = &out->players[port];
        p->present = 1;
        p->kind = kind == TGG_PLAYER_HUMAN ? 0 : kind == TGG_PLAYER_CPU ? 1 : 2;
        const int ckind = (int) Player_GetPlayerCharacter(port);
        p->character_id = ckind;
        p->character_content_id = tgg_content_character_id(ckind);
        p->costume = Player_GetCostumeId(port);
        const int stocks = Player_GetStocks(port);
        p->stocks = stocks > 0 ? stocks : 0;
        const int percent = (int) Player_GetDamage(port);
        p->percent = percent > 0 ? percent : 0;
        p->team = Player_GetTeam(port);
    }
}

static void fill_mep2_match(const TggSupportMatchSnap* snap, MeleeStatusMatch* out,
                            MeleeStatusPlayer players[4])
{
    memset(out, 0, sizeof *out);
    out->stage_id = snap->stage_id >= 0 ? (uint16_t) snap->stage_id : 0;
    out->stage_slug = strip_melee_prefix(snap->stage_content_id);
    out->stage_name = snap->stage_name;
    out->match_kind = snap->match_kind;
    out->has_timer = snap->has_timer != 0;
    out->timer_secs = snap->timer_secs > 0 ? (uint32_t) snap->timer_secs : 0;
    out->has_time_limit = snap->time_limit > 0;
    out->time_limit_secs = snap->time_limit > 0 ? (uint32_t) snap->time_limit : 0;
    out->teams = snap->teams != 0;
    out->paused = snap->paused != 0;

    size_t count = 0;
    for (int port = 0; port < 4; port++) {
        const TggSupportMatchPlayer* p = &snap->players[port];
        if (!p->present) {
            continue;
        }
        MeleeStatusPlayer* dst = &players[count++];
        memset(dst, 0, sizeof *dst);
        dst->port = (uint8_t) (port + 1);
        dst->kind = p->kind == 0 ? MELEE_STATUS_PLAYER_HUMAN
                    : p->kind == 1 ? MELEE_STATUS_PLAYER_CPU
                                   : MELEE_STATUS_PLAYER_DEMO;
        dst->character_id = p->character_id >= 0 ? (uint16_t) p->character_id : 0;
        dst->character_slug = strip_melee_prefix(p->character_content_id);
        dst->costume = (uint8_t) p->costume;
        dst->stocks = p->stocks > 0 ? (uint16_t) p->stocks : 0;
        dst->percent = p->percent > 0 ? (uint16_t) p->percent : 0;
        dst->team = p->team >= 0 ? (uint8_t) p->team : 0;
    }
    out->players = players;
    out->player_count = count;
}

static const char* map_mep2_online_state(const char* state)
{
    if (state == NULL || state[0] == '\0') {
        return "idle";
    }
    if (strcmp(state, "room-waiting") == 0) {
        return "lobby_waiting";
    }
    if (strcmp(state, "room-playing") == 0) {
        return "lobby_playing";
    }
    if (strcmp(state, "signing-in") == 0) {
        return "connecting";
    }
    return state;
}

static void init_mep2_server(void)
{
    if (g_comp.mep2 != NULL) {
        return;
    }
    const char* disable = getenv("MELEE_STATUS_DISABLE");
    if (disable != NULL && disable[0] == '1') {
        return;
    }
    const char* dir_override = getenv("MELEE_STATUS_DIR");
    if (host_headless() && (dir_override == NULL || dir_override[0] == '\0')) {
        return;
    }
    g_comp.mep2 = melee_status_server_bind("tgg-melee", tgg_game_version, dir_override);
    if (g_comp.mep2 != NULL) {
        melee_status_server_set_session(g_comp.mep2, "menu", NULL, NULL);
    }
}

static void push_mep2_online(const tgg_companion_online* s)
{
    if (g_comp.mep2 == NULL) {
        return;
    }
    if (s == NULL || s->state == NULL || s->state[0] == '\0') {
        melee_status_server_set_online(g_comp.mep2, NULL);
        return;
    }
    MeleeStatusOnline online;
    memset(&online, 0, sizeof online);
    online.state = map_mep2_online_state(s->state);
    online.queue = s->queue_label;
    online.has_search_ms = s->search_ms > 0;
    online.search_ms = s->search_ms;
    online.players = s->players;
    online.player_count = s->n_players > 0 ? (size_t) s->n_players : 0;
    online.has_lobby = (s->room_host != NULL && s->room_host[0] != '\0') ||
                       s->room_n_players > 0 || s->room_max > 0;
    online.lobby_host = s->room_host;
    online.lobby_players = s->room_players;
    online.lobby_player_count = s->room_n_players > 0 ? (size_t) s->room_n_players : 0;
    online.lobby_max = s->room_max > 0 ? (uint16_t) s->room_max : 0;
    online.reason = s->why;
    melee_status_server_set_online(g_comp.mep2, &online);
}

static int32_t dispatch_command(const char* cmd, const char* arg, char* reason, int32_t reason_cap)
{
    if (strcmp(cmd, "focus") == 0) {
        SDL_Window* win = host_window();
        if (win != NULL) {
            SDL_RestoreWindow(win);
            SDL_RaiseWindow(win);
        }
        return 0;
    }
    if (strcmp(cmd, "quit") == 0) {
        g_comp.quit_requested = 1;
        return 0;
    }
    if (strcmp(cmd, "leave_match") == 0) {
        for (int i = 0; i < g_comp.n_handlers; i++) {
            char ignored[64] = "";
            g_comp.handlers[i]("leave_match", "", ignored, (int) sizeof ignored);
        }
        if (tgg_in_match() || host_screen_choosing()) {
            host_screen_leave_to_menu();
        }
        return 0;
    }
    for (int i = 0; i < g_comp.n_handlers; i++) {
        int rc = g_comp.handlers[i](cmd, arg, reason, (int) reason_cap);
        if (rc > 0) {
            continue;
        }
        return rc == 0 ? 0 : -1;
    }
    if (reason != NULL && reason_cap > 0) {
        snprintf(reason, (size_t) reason_cap, "unsupported");
    }
    return -1;
}

void host_companion_init(void)
{
    init_mep2_server();
    tgg_support_companion_init(getenv("TGG_COMPANION"));
}

void host_companion_frame(void)
{
    const bool have_mep2 = g_comp.mep2 != NULL;
    const bool have_v2 = tgg_support_companion_enabled();
    if (!have_mep2 && !have_v2) {
        return;
    }

    const uint64_t now = SDL_GetTicks();
    const bool in_match = tgg_in_match() != 0;
    const char* activity = current_activity(in_match);
    const char* mod_set = tgg_mods_set_id();
    const char* rpath = (g_comp.replay_path[0] != '\0' && in_match) ? g_comp.replay_path : NULL;

    /* Capture Melee match state ONCE per frame for both MEP-2 and Companion v2. */
    TggSupportMatchSnap snap;
    const TggSupportMatchSnap* snap_ptr = NULL;
    if (in_match) {
        capture_match_snap(&snap);
        g_comp.latest_match = snap;
        snap_ptr = &snap;
    }

    if (have_mep2) {
        melee_status_server_set_session(
            g_comp.mep2, activity, (mod_set != NULL && mod_set[0] != '\0') ? mod_set : NULL, rpath);
        if (g_comp.was_in_match && !in_match) {
            MeleeStatusMatch final_match;
            MeleeStatusPlayer players[4];
            const MeleeStatusMatch* mp = NULL;
            if (g_comp.latest_match.valid) {
                fill_mep2_match(&g_comp.latest_match, &final_match, players);
                mp = &final_match;
            }
            uint8_t winners[4];
            size_t n_winners = 0;
            const char* reason = tgg_support_companion_infer_outcome(
                g_comp.latest_match.valid ? &g_comp.latest_match : NULL, winners, &n_winners);
            melee_status_server_emit_match_ended(g_comp.mep2, mp, winners, n_winners, reason);
            melee_status_server_set_match(g_comp.mep2, NULL, now);
        } else if (in_match) {
            MeleeStatusMatch m;
            MeleeStatusPlayer players[4];
            fill_mep2_match(&snap, &m, players);
            melee_status_server_set_match(g_comp.mep2, &m, now);
        }
        melee_status_server_set_replay(g_comp.mep2, rpath, 0, 0, false,
                                       tgg_mode_pause_screen() != 0, false, now);
        melee_status_server_poll(g_comp.mep2, now);
    }

    if (g_comp.was_in_match && !in_match) {
        g_comp.latest_match.valid = 0;
    }
    g_comp.was_in_match = in_match ? 1 : 0;

    if (have_v2) {
        tgg_support_companion_frame(now, activity, mod_set, in_match, snap_ptr, dispatch_command);
    }
}

bool host_companion_quit_requested(void)
{
    return g_comp.quit_requested != 0;
}

void host_companion_restarting(void)
{
    if (g_comp.mep2 != NULL) {
        melee_status_server_emit_restarting(g_comp.mep2);
        melee_status_server_free(g_comp.mep2);
        g_comp.mep2 = NULL;
    }
    tgg_support_companion_restarting();
}

void host_companion_close(void)
{
    if (g_comp.mep2 != NULL) {
        melee_status_server_free(g_comp.mep2);
        g_comp.mep2 = NULL;
    }
    tgg_support_companion_close();
}

/* ---- Internal mod API (tgg/internal/companion.h) --------------------------- */

void tgg_companion_add_cap(const char* cap)
{
    tgg_support_companion_add_cap(cap);
}

void tgg_companion_set_online(const tgg_companion_online* s)
{
    push_mep2_online(s);
    tgg_support_companion_set_online((const TggSupportCompanionOnline*) s);
}

void tgg_companion_set_replay(const char* path)
{
    if (path == NULL || path[0] == '\0') {
        g_comp.replay_path[0] = '\0';
    } else {
        snprintf(g_comp.replay_path, sizeof g_comp.replay_path, "%s", path);
    }
    tgg_support_companion_set_replay(g_comp.replay_path);
}

void tgg_companion_emit_event(const char* name, const char* json_data)
{
    char replay_path[1024] = "";
    const bool has_replay_path =
        tgg_support_companion_emit_event(name, json_data, replay_path, sizeof replay_path);
    if (g_comp.mep2 != NULL && has_replay_path && replay_path[0] != '\0') {
        melee_status_server_emit_replay_saved(g_comp.mep2, replay_path);
    }
}

void tgg_companion_on_command(tgg_companion_cmd_fn fn)
{
    if (fn == NULL) {
        return;
    }
    for (int i = 0; i < g_comp.n_handlers; i++) {
        if (g_comp.handlers[i] == fn) {
            return;
        }
    }
    if (g_comp.n_handlers < COMP_MAX_HANDLERS) {
        g_comp.handlers[g_comp.n_handlers++] = fn;
    }
}
