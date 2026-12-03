/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Melee state collector & command dispatcher for:
 *  - MEP-2 local read-only status stream (`melee_status.h`, `melee-status` crate)
 *  - MEP-3 local authenticated handoff/control (`melee_handoff.h`, `melee-handoff` crate)
 */
#include <SDL3/SDL.h>
#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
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

#ifndef MELEE_HANDOFF_STATIC
#define MELEE_HANDOFF_STATIC 1
#endif
#include <melee_handoff.h>

#include "host.h"
#include "support/tgg_support.h"
#include "tgg_mods.h"
#define TGG_RUNTIME 1
#include "tgg/content.h"
#include "tgg/handoff.h"
#include "tgg/mode.h"
#include "tgg/player.h"
#include "tgg/status.h"
#include "tgg/internal/companion.h"

int tgg_in_match(void);
extern const char tgg_game_version[];

#define COMP_MAX_HANDLERS 16
#define COMP_MAX_CAPS 64
#define COMP_CAP_LEN 129
#define COMP_MAX_MOD_TOPICS 64
#define COMP_MAX_MOD_HANDOFF 32
#define COMP_MOD_ID_LEN 65
#define COMP_MOD_JSON_MAX 16000

typedef struct CompModTopic {
    char mod_id[COMP_MOD_ID_LEN];
    char topic[COMP_CAP_LEN];
    char* json;
} CompModTopic;

typedef struct CompModHandoff {
    char mod_id[COMP_MOD_ID_LEN];
    char action[COMP_CAP_LEN];
    char full_action[COMP_CAP_LEN];
    tgg_handoff_fn fn;
    void* user;
} CompModHandoff;

typedef struct CompMatchPlayer {
    int32_t present;      /* 0 = none, 1 = active */
    int32_t kind;         /* 0 = human, 1 = cpu, 2 = demo */
    int32_t character_id; /* CKIND_* */
    const char* character_content_id;
    uint32_t costume;
    int32_t stocks;
    int32_t percent;
    int32_t team;
} CompMatchPlayer;

typedef struct CompMatchSnap {
    int32_t valid;
    int32_t stage_id;
    const char* stage_content_id;
    const char* stage_name;
    const char* match_kind; /* "stock" | "time" | "coin" */
    int32_t has_timer;
    int32_t timer_secs;
    int32_t time_limit;
    int32_t teams;
    int32_t paused;
    CompMatchPlayer players[4];
} CompMatchSnap;

static struct {
    int quit_requested;
    char replay_path[1024];

    MeleeStatusServer* mep2;
    MeleeHandoffHost* mep3;
    size_t mep3_controllers;

    int was_in_match;
    CompMatchSnap latest_match;

    bool has_private_online;
    char priv_room_code[128];
    char priv_room_link[512];
    char priv_signin_url[512];
    char priv_signin_code[128];

    char mod_caps[COMP_MAX_CAPS][COMP_CAP_LEN];
    int n_mod_caps;

    tgg_companion_cmd_fn handlers[COMP_MAX_HANDLERS];
    int n_handlers;

    CompModTopic mod_topics[COMP_MAX_MOD_TOPICS];
    int n_mod_topics;

    CompModHandoff mod_handoffs[COMP_MAX_MOD_HANDOFF];
    int n_mod_handoffs;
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

static void capture_match_snap(CompMatchSnap* out)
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
        CompMatchPlayer* p = &out->players[port];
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

static const char* infer_match_outcome(const CompMatchSnap* snap,
                                       uint8_t winners_out[4],
                                       size_t* winners_count_out)
{
    if (winners_count_out != NULL) {
        *winners_count_out = 0;
    }
    if (snap == NULL || !snap->valid) {
        return "unknown";
    }
    if (snap->has_timer && snap->time_limit > 0 && snap->timer_secs == 0) {
        return "time";
    }
    if (snap->match_kind == NULL || strcmp(snap->match_kind, "stock") != 0) {
        return "unknown";
    }
    int total_players = 0;
    uint8_t alive_ports[4];
    size_t n_alive = 0;
    bool has_alive_team = false;
    int32_t alive_team = 0;
    bool single_team = true;
    for (int port = 0; port < 4; port++) {
        const CompMatchPlayer* p = &snap->players[port];
        if (!p->present) {
            continue;
        }
        total_players++;
        if (p->stocks > 0) {
            alive_ports[n_alive++] = (uint8_t) (port + 1);
            if (!has_alive_team) {
                has_alive_team = true;
                alive_team = p->team;
            } else if (alive_team != p->team) {
                single_team = false;
            }
        }
    }
    if (total_players >= 2 && n_alive > 0 &&
        ((!snap->teams && n_alive == 1) || (snap->teams && single_team))) {
        if (winners_out != NULL) {
            for (size_t i = 0; i < n_alive; i++) {
                winners_out[i] = alive_ports[i];
            }
        }
        if (winners_count_out != NULL) {
            *winners_count_out = n_alive;
        }
        return "stocks";
    }
    return "unknown";
}

static void fill_mep2_match(const CompMatchSnap* snap, MeleeStatusMatch* out,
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
        const CompMatchPlayer* p = &snap->players[port];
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
        return "signing_in";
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
        for (int i = 0; i < g_comp.n_mod_topics; i++) {
            if (g_comp.mod_topics[i].json != NULL) {
                melee_status_server_set_custom(
                    g_comp.mep2, g_comp.mod_topics[i].topic, g_comp.mod_topics[i].json);
            }
        }
    }
}

static void append_cap_unique(const char** caps, size_t* n_caps, size_t max_caps, const char* cap)
{
    if (cap == NULL || cap[0] == '\0' || *n_caps >= max_caps) {
        return;
    }
    for (size_t i = 0; i < *n_caps; i++) {
        if (strcmp(caps[i], cap) == 0) {
            return;
        }
    }
    caps[(*n_caps)++] = cap;
}

static void init_mep3_host(void)
{
    if (g_comp.mep3 != NULL) {
        return;
    }

    const char* caps[COMP_MAX_CAPS];
    size_t n_caps = 0;
    const size_t max_caps = sizeof caps / sizeof caps[0];

    append_cap_unique(caps, &n_caps, max_caps, "focus");
    append_cap_unique(caps, &n_caps, max_caps, "quit");
    append_cap_unique(caps, &n_caps, max_caps, "set_online");
    append_cap_unique(caps, &n_caps, max_caps, "x.tgg.online_private");

    bool has_online = false;
    bool has_replay = false;
    for (int i = 0; i < g_comp.n_mod_caps; i++) {
        const char* c = g_comp.mod_caps[i];
        append_cap_unique(caps, &n_caps, max_caps, c);
        if (strcmp(c, "online") == 0) {
            has_online = true;
        } else if (strcmp(c, "replay") == 0) {
            has_replay = true;
        }
    }
    if (has_online) {
        append_cap_unique(caps, &n_caps, max_caps, "join_room");
    }
    if (has_replay) {
        append_cap_unique(caps, &n_caps, max_caps, "load_replay");
    }
    for (int i = 0; i < g_comp.n_mod_handoffs; i++) {
        append_cap_unique(caps, &n_caps, max_caps, g_comp.mod_handoffs[i].full_action);
    }

    const char* env = getenv("MEP3_HANDOFF");
    if (env != NULL && env[0] != '\0') {
        g_comp.mep3 = melee_handoff_host_connect_env(
            "tgg-melee", tgg_game_version, caps, n_caps, env);
    } else {
        const char* disable = getenv("MELEE_HANDOFF_DISABLE");
        const char* dir_override = getenv("MELEE_HANDOFF_DIR");
        const bool disabled = (disable != NULL && strcmp(disable, "1") == 0);
        const bool has_dir = (dir_override != NULL && dir_override[0] != '\0');
        if (!disabled && (!host_headless() || has_dir)) {
            g_comp.mep3 = melee_handoff_host_create(
                "tgg-melee", tgg_game_version, caps, n_caps, dir_override);
        }
    }
    g_comp.mep3_controllers = 0;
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

static void emit_mep3_online_private(void)
{
    if (g_comp.mep3 == NULL) {
        return;
    }
    char json[4096];
    if (!tgg_support_encode_online_private_json(g_comp.priv_room_code, g_comp.priv_room_link,
                                                g_comp.priv_signin_url, g_comp.priv_signin_code,
                                                json, sizeof json)) {
        return;
    }
    melee_handoff_host_emit_event(g_comp.mep3, "x.tgg.online_private", json);
    g_comp.mep3_controllers = melee_handoff_host_controller_count(g_comp.mep3);
}

static int dispatch_mod_command(const char* cmd, const char* arg, char* reason, int reason_cap)
{
    if (reason != NULL && reason_cap > 0) {
        reason[0] = '\0';
    }
    for (int i = 0; i < g_comp.n_handlers; i++) {
        int rc = g_comp.handlers[i](cmd, arg != NULL ? arg : "", reason, reason_cap);
        if (rc > 0) {
            continue;
        }
        if (rc == 0) {
            return 0;
        }
        if (reason != NULL && reason_cap > 0 && reason[0] == '\0') {
            snprintf(reason, (size_t) reason_cap, "failed");
        }
        return -1;
    }
    if (reason != NULL && reason_cap > 0) {
        snprintf(reason, (size_t) reason_cap, "unsupported");
    }
    return -1;
}

static void handle_mep3_command(const MeleeHandoffCommand* cmd)
{
    const uint64_t conn_id = cmd->conn_id;
    char cmd_id[128];
    snprintf(cmd_id, sizeof cmd_id, "%s", cmd->id != NULL ? cmd->id : "");
    char reason[128] = "";

    switch (cmd->kind) {
    case MELEE_HANDOFF_ACTION_FOCUS: {
        SDL_Window* win = host_window();
        if (win != NULL) {
            SDL_RestoreWindow(win);
            SDL_RaiseWindow(win);
        }
        melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id, MELEE_HANDOFF_ACK_OK, NULL, NULL);
        break;
    }
    case MELEE_HANDOFF_ACTION_QUIT:
        g_comp.quit_requested = 1;
        melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id, MELEE_HANDOFF_ACK_OK, NULL, NULL);
        break;

    case MELEE_HANDOFF_ACTION_LOAD_REPLAY: {
        int rc = dispatch_mod_command("load_replay", cmd->path != NULL ? cmd->path : "",
                                      reason, (int) sizeof reason);
        melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                               rc == 0 ? MELEE_HANDOFF_ACK_OK : MELEE_HANDOFF_ACK_REJECTED,
                               rc == 0 ? NULL : reason, NULL);
        break;
    }

    case MELEE_HANDOFF_ACTION_JOIN_ROOM: {
        int rc;
        if (cmd->room_role == MELEE_HANDOFF_ROLE_HOST) {
            rc = dispatch_mod_command("host_room", "", reason, (int) sizeof reason);
        } else {
            rc = dispatch_mod_command("join_room", cmd->room_id != NULL ? cmd->room_id : "",
                                      reason, (int) sizeof reason);
        }
        melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                               rc == 0 ? MELEE_HANDOFF_ACK_OK : MELEE_HANDOFF_ACK_REJECTED,
                               rc == 0 ? NULL : reason, NULL);
        break;
    }

    case MELEE_HANDOFF_ACTION_SET_ONLINE: {
        const char* st = cmd->online_state != NULL ? cmd->online_state : "";
        if (strcmp(st, "searching") == 0) {
            int rc = dispatch_mod_command("start_search",
                                          cmd->online_queue != NULL ? cmd->online_queue : "",
                                          reason, (int) sizeof reason);
            melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                                   rc == 0 ? MELEE_HANDOFF_ACK_OK : MELEE_HANDOFF_ACK_REJECTED,
                                   rc == 0 ? NULL : reason, NULL);
        } else if (strcmp(st, "stop_search") == 0) {
            int rc = dispatch_mod_command("stop_search", "", reason, (int) sizeof reason);
            melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                                   rc == 0 ? MELEE_HANDOFF_ACK_OK : MELEE_HANDOFF_ACK_REJECTED,
                                   rc == 0 ? NULL : reason, NULL);
        } else if (strcmp(st, "leave_room") == 0) {
            int rc = dispatch_mod_command("leave_room", "", reason, (int) sizeof reason);
            melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                                   rc == 0 ? MELEE_HANDOFF_ACK_OK : MELEE_HANDOFF_ACK_REJECTED,
                                   rc == 0 ? NULL : reason, NULL);
        } else if (strcmp(st, "leave_match") == 0) {
            for (int i = 0; i < g_comp.n_handlers; i++) {
                char ignored[64] = "";
                g_comp.handlers[i]("leave_match", "", ignored, (int) sizeof ignored);
            }
            if (tgg_in_match() || host_screen_choosing()) {
                host_screen_leave_to_menu();
            }
            melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id, MELEE_HANDOFF_ACK_OK, NULL, NULL);
        } else {
            melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                                   MELEE_HANDOFF_ACK_INVALID_ARGUMENT,
                                   "unknown set_online state", NULL);
        }
        break;
    }

    case MELEE_HANDOFF_ACTION_NONE: {
        char action_kind[COMP_CAP_LEN] = "";
        if (cmd->action_json != NULL &&
            tgg_support_extract_json_string(cmd->action_json, "kind", action_kind, sizeof action_kind) &&
            strncmp(action_kind, "x.mod.", 6) == 0) {
            for (int i = 0; i < g_comp.n_mod_handoffs; i++) {
                const CompModHandoff* h = &g_comp.mod_handoffs[i];
                if (strcmp(h->full_action, action_kind) != 0) {
                    continue;
                }
                const int mod_idx = tgg_mods_index(h->mod_id);
                if (mod_idx >= 0 && tgg_mods_is_off(mod_idx)) {
                    melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                                           MELEE_HANDOFF_ACK_REJECTED, "mod is inactive", NULL);
                    return;
                }
                reason[0] = '\0';
                const int rc = h->fn(h->action, cmd->action_json, reason, (int) sizeof reason, h->user);
                if (rc == 0) {
                    melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                                           MELEE_HANDOFF_ACK_OK, NULL, NULL);
                } else {
                    melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                                           MELEE_HANDOFF_ACK_REJECTED,
                                           reason[0] != '\0' ? reason : "rejected", NULL);
                }
                return;
            }
        }
        melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                               MELEE_HANDOFF_ACK_REJECTED, "unsupported", NULL);
        break;
    }

    default:
        melee_handoff_host_ack(g_comp.mep3, conn_id, cmd_id,
                               MELEE_HANDOFF_ACK_REJECTED, "unsupported", NULL);
        break;
    }
}

void host_companion_init(void)
{
    init_mep2_server();
    init_mep3_host();
}

void host_companion_frame(void)
{
    const bool have_mep2 = g_comp.mep2 != NULL;
    const bool have_mep3 = g_comp.mep3 != NULL;
    if (!have_mep2 && !have_mep3) {
        return;
    }

    if (have_mep2) {
        const uint64_t now = SDL_GetTicks();
        const bool in_match = tgg_in_match() != 0;
        const char* activity = current_activity(in_match);
        const char* mod_set = tgg_mods_set_id();
        const char* rpath = (g_comp.replay_path[0] != '\0' && in_match) ? g_comp.replay_path : NULL;

        CompMatchSnap snap;
        if (in_match) {
            capture_match_snap(&snap);
            g_comp.latest_match = snap;
        }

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
            const char* reason = infer_match_outcome(
                g_comp.latest_match.valid ? &g_comp.latest_match : NULL, winners, &n_winners);
            melee_status_server_emit_match_ended(g_comp.mep2, mp, winners, n_winners, reason);
            melee_status_server_set_match(g_comp.mep2, NULL, now);
            g_comp.latest_match.valid = 0;
        } else if (in_match) {
            MeleeStatusMatch m;
            MeleeStatusPlayer players[4];
            fill_mep2_match(&snap, &m, players);
            melee_status_server_set_match(g_comp.mep2, &m, now);
        }
        melee_status_server_set_replay(g_comp.mep2, rpath, 0, 0, false,
                                       tgg_mode_pause_screen() != 0, false, now);
        melee_status_server_poll(g_comp.mep2, now);
        g_comp.was_in_match = in_match ? 1 : 0;
    }

    if (have_mep3) {
        MeleeHandoffCommand cmd;
        while (g_comp.mep3 != NULL && melee_handoff_host_poll(g_comp.mep3, &cmd) == 1) {
            handle_mep3_command(&cmd);
        }
        if (g_comp.mep3 != NULL) {
            const size_t count = melee_handoff_host_controller_count(g_comp.mep3);
            if (count > g_comp.mep3_controllers && g_comp.has_private_online) {
                emit_mep3_online_private();
            } else {
                g_comp.mep3_controllers = count;
            }
        }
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
    if (g_comp.mep3 != NULL) {
        melee_handoff_host_emit_event(g_comp.mep3, "restarting", "{}");
        melee_handoff_host_destroy(g_comp.mep3);
        g_comp.mep3 = NULL;
        g_comp.mep3_controllers = 0;
    }
}

void host_companion_close(void)
{
    if (g_comp.mep2 != NULL) {
        melee_status_server_free(g_comp.mep2);
        g_comp.mep2 = NULL;
    }
    if (g_comp.mep3 != NULL) {
        melee_handoff_host_destroy(g_comp.mep3);
        g_comp.mep3 = NULL;
        g_comp.mep3_controllers = 0;
    }
    for (int i = 0; i < g_comp.n_mod_topics; i++) {
        free(g_comp.mod_topics[i].json);
        g_comp.mod_topics[i].json = NULL;
    }
    g_comp.n_mod_topics = 0;
    g_comp.n_mod_handoffs = 0;
}

/* ---- Public Mod API 1.2 (tgg/status.h + tgg/handoff.h) --------------------- */

static bool valid_mod_segment(const char* s, bool allow_empty)
{
    if (s == NULL || s[0] == '\0') {
        return allow_empty;
    }
    if (s[0] == '.') {
        return false;
    }
    for (size_t i = 0; s[i] != '\0'; i++) {
        const unsigned char c = (unsigned char) s[i];
        if (!(isalnum(c) || c == '.' || c == '-' || c == '_')) {
            return false;
        }
        if (c == '.' && (s[i + 1] == '.' || s[i + 1] == '\0')) {
            return false;
        }
    }
    return true;
}

static bool build_mod_topic(const char* mod_id, const char* key, bool allow_empty_key,
                            char out[COMP_CAP_LEN])
{
    if (!valid_mod_segment(mod_id, false) || !valid_mod_segment(key, allow_empty_key)) {
        return false;
    }
    if (strlen(mod_id) >= COMP_MOD_ID_LEN) {
        return false;
    }
    int n;
    if (key == NULL || key[0] == '\0') {
        n = snprintf(out, COMP_CAP_LEN, "x.mod.%s", mod_id);
    } else {
        n = snprintf(out, COMP_CAP_LEN, "x.mod.%s.%s", mod_id, key);
    }
    return n > 0 && n < COMP_CAP_LEN;
}

int host_status_set_for_mod(const char* mod_id, const char* key, const char* json_data)
{
    char full[COMP_CAP_LEN];
    if (!build_mod_topic(mod_id, key, true, full)) {
        return -1;
    }

    int existing = -1;
    for (int i = 0; i < g_comp.n_mod_topics; i++) {
        if (strcmp(g_comp.mod_topics[i].topic, full) == 0) {
            if (strcmp(g_comp.mod_topics[i].mod_id, mod_id) != 0) {
                return -1;
            }
            existing = i;
            break;
        }
    }

    if (json_data == NULL || json_data[0] == '\0') {
        if (g_comp.mep2 != NULL) {
            (void) melee_status_server_set_custom(g_comp.mep2, full, NULL);
        }
        if (existing >= 0) {
            free(g_comp.mod_topics[existing].json);
            for (int j = existing + 1; j < g_comp.n_mod_topics; j++) {
                g_comp.mod_topics[j - 1] = g_comp.mod_topics[j];
            }
            g_comp.n_mod_topics--;
        }
        return 0;
    }

    if (!tgg_support_validate_json(json_data, COMP_MOD_JSON_MAX)) {
        return -1;
    }
    if (existing < 0 && g_comp.n_mod_topics >= COMP_MAX_MOD_TOPICS) {
        return -1;
    }
    if (g_comp.mep2 != NULL && melee_status_server_set_custom(g_comp.mep2, full, json_data) != 0) {
        return -1;
    }

    const size_t len = strlen(json_data);
    char* copy = (char*) malloc(len + 1);
    if (copy == NULL) {
        return -1;
    }
    memcpy(copy, json_data, len + 1);

    if (existing >= 0) {
        free(g_comp.mod_topics[existing].json);
        g_comp.mod_topics[existing].json = copy;
    } else {
        CompModTopic* dst = &g_comp.mod_topics[g_comp.n_mod_topics++];
        snprintf(dst->mod_id, sizeof dst->mod_id, "%s", mod_id);
        snprintf(dst->topic, sizeof dst->topic, "%s", full);
        dst->json = copy;
    }
    return 0;
}

int host_status_emit_for_mod(const char* mod_id, const char* event, const char* json_data)
{
    char full[COMP_CAP_LEN];
    if (!build_mod_topic(mod_id, event, false, full)) {
        return -1;
    }
    const char* payload = (json_data == NULL || json_data[0] == '\0') ? "{}" : json_data;
    if (!tgg_support_validate_json(payload, COMP_MOD_JSON_MAX)) {
        return -1;
    }
    if (g_comp.mep2 != NULL) {
        return melee_status_server_emit_custom(g_comp.mep2, full, payload) == 0 ? 0 : -1;
    }
    return 0;
}

int host_handoff_register_for_mod(const char* mod_id, const char* action,
                                  host_mod_handoff_fn fn, void* user)
{
    char full[COMP_CAP_LEN];
    if (!build_mod_topic(mod_id, action, false, full)) {
        return -1;
    }

    int existing = -1;
    for (int i = 0; i < g_comp.n_mod_handoffs; i++) {
        if (strcmp(g_comp.mod_handoffs[i].full_action, full) == 0) {
            if (strcmp(g_comp.mod_handoffs[i].mod_id, mod_id) != 0) {
                return -1;
            }
            existing = i;
            break;
        }
    }

    if (fn == NULL) {
        if (existing >= 0) {
            for (int j = existing + 1; j < g_comp.n_mod_handoffs; j++) {
                g_comp.mod_handoffs[j - 1] = g_comp.mod_handoffs[j];
            }
            g_comp.n_mod_handoffs--;
        }
        return 0;
    }

    if (existing >= 0) {
        g_comp.mod_handoffs[existing].fn = fn;
        g_comp.mod_handoffs[existing].user = user;
        return 0;
    }

    if (g_comp.n_mod_handoffs >= COMP_MAX_MOD_HANDOFF) {
        return -1;
    }
    CompModHandoff* dst = &g_comp.mod_handoffs[g_comp.n_mod_handoffs++];
    snprintf(dst->mod_id, sizeof dst->mod_id, "%s", mod_id);
    snprintf(dst->action, sizeof dst->action, "%s", action);
    snprintf(dst->full_action, sizeof dst->full_action, "%s", full);
    dst->fn = fn;
    dst->user = user;
    return 0;
}

void host_companion_clear_mod_topics(const char* mod_id)
{
    if (mod_id == NULL || mod_id[0] == '\0') {
        return;
    }
    int write_idx = 0;
    for (int i = 0; i < g_comp.n_mod_topics; i++) {
        if (strcmp(g_comp.mod_topics[i].mod_id, mod_id) == 0) {
            if (g_comp.mep2 != NULL) {
                (void) melee_status_server_set_custom(g_comp.mep2, g_comp.mod_topics[i].topic, NULL);
            }
            free(g_comp.mod_topics[i].json);
            g_comp.mod_topics[i].json = NULL;
        } else {
            if (write_idx != i) {
                g_comp.mod_topics[write_idx] = g_comp.mod_topics[i];
            }
            write_idx++;
        }
    }
    g_comp.n_mod_topics = write_idx;
}

void host_companion_clear_mod(const char* mod_id)
{
    if (mod_id == NULL || mod_id[0] == '\0') {
        return;
    }
    host_companion_clear_mod_topics(mod_id);
    int write_idx = 0;
    for (int i = 0; i < g_comp.n_mod_handoffs; i++) {
        if (strcmp(g_comp.mod_handoffs[i].mod_id, mod_id) != 0) {
            if (write_idx != i) {
                g_comp.mod_handoffs[write_idx] = g_comp.mod_handoffs[i];
            }
            write_idx++;
        }
    }
    g_comp.n_mod_handoffs = write_idx;
}

int tgg_status_set_(const void* self, const char* key, const char* json_data)
{
    if (tgg_resim()) {
        return 0;
    }
    const int mod = tgg_mods_of(self);
    if (mod < 0) {
        return -1;
    }
    return host_status_set_for_mod(tgg_mods_id(mod), key, json_data);
}

int tgg_status_emit_(const void* self, const char* event, const char* json_data)
{
    if (tgg_resim()) {
        return 0;
    }
    const int mod = tgg_mods_of(self);
    if (mod < 0) {
        return -1;
    }
    return host_status_emit_for_mod(tgg_mods_id(mod), event, json_data);
}

int tgg_handoff_register_(const void* self, const char* action, tgg_handoff_fn fn, void* user)
{
    const int mod = tgg_mods_of(self);
    if (mod < 0) {
        return -1;
    }
    return host_handoff_register_for_mod(tgg_mods_id(mod), action, fn, user);
}

/* ---- Internal mod API (tgg/internal/companion.h) --------------------------- */

void tgg_companion_add_cap(const char* cap)
{
    if (cap == NULL || cap[0] == '\0') {
        return;
    }
    for (int i = 0; i < g_comp.n_mod_caps; i++) {
        if (strcmp(g_comp.mod_caps[i], cap) == 0) {
            return;
        }
    }
    if (g_comp.n_mod_caps < COMP_MAX_CAPS) {
        snprintf(g_comp.mod_caps[g_comp.n_mod_caps++], COMP_CAP_LEN, "%s", cap);
    }
}

void tgg_companion_set_online(const tgg_companion_online* s)
{
    push_mep2_online(s);

    const bool active = s != NULL && s->state != NULL && s->state[0] != '\0';
    const char* room_code = (active && s->room_code != NULL) ? s->room_code : "";
    const char* room_link = (active && s->room_link != NULL) ? s->room_link : "";
    const char* signin_url = (active && s->signin_url != NULL) ? s->signin_url : "";
    const char* signin_code = (active && s->signin_code != NULL) ? s->signin_code : "";

    const bool changed = strcmp(room_code, g_comp.priv_room_code) != 0 ||
                         strcmp(room_link, g_comp.priv_room_link) != 0 ||
                         strcmp(signin_url, g_comp.priv_signin_url) != 0 ||
                         strcmp(signin_code, g_comp.priv_signin_code) != 0;
    if (changed) {
        snprintf(g_comp.priv_room_code, sizeof g_comp.priv_room_code, "%s", room_code);
        snprintf(g_comp.priv_room_link, sizeof g_comp.priv_room_link, "%s", room_link);
        snprintf(g_comp.priv_signin_url, sizeof g_comp.priv_signin_url, "%s", signin_url);
        snprintf(g_comp.priv_signin_code, sizeof g_comp.priv_signin_code, "%s", signin_code);
        g_comp.has_private_online =
            g_comp.priv_room_code[0] != '\0' || g_comp.priv_room_link[0] != '\0' ||
            g_comp.priv_signin_url[0] != '\0' || g_comp.priv_signin_code[0] != '\0';
        emit_mep3_online_private();
    }
}

void tgg_companion_set_replay(const char* path)
{
    if (path == NULL || path[0] == '\0') {
        g_comp.replay_path[0] = '\0';
    } else {
        snprintf(g_comp.replay_path, sizeof g_comp.replay_path, "%s", path);
    }
}

void tgg_companion_emit_event(const char* name, const char* json_data)
{
    if (name == NULL || name[0] == '\0') {
        return;
    }
    if (strcmp(name, "replay_saved") == 0) {
        char replay_path[1024] = "";
        const bool has_replay_path =
            tgg_support_extract_json_string(json_data, "path", replay_path, sizeof replay_path);
        if (g_comp.mep2 != NULL && has_replay_path && replay_path[0] != '\0') {
            melee_status_server_emit_replay_saved(g_comp.mep2, replay_path);
        }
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
