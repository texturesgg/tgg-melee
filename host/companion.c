/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Companion protocol v2 (TGG_COMPANION=127.0.0.1:<port>:<token>):
 * Outbound loopback TCP connection from tgg-melee to tgg-studio.
 * Uses a non-blocking outbound ring buffer flushed on displayed frames,
 * advertises host + mod capabilities in `hello`, pushes topic-split state
 * snapshots (`session`, `online`, `match`) on change, emits one-shot events
 * (`match_ended`, `replay_saved`), and dispatches commands with acks.
 */
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <process.h>
#else
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/pl/forward.h>
#include <melee/pl/player.h>

#include "host.h"
#include "mep2.h"
#include "tgg_cli.h"
#include "tgg_mods.h"
#define TGG_RUNTIME 1
#include "tgg/content.h"
#include "tgg/mode.h"
#include "tgg/player.h"
#include "tgg/internal/companion.h"

int tgg_in_match(void);
extern const char tgg_game_version[];

#define COMP_MAX_HANDLERS 16
#define COMP_MAX_CAPS 32
#define COMP_CAP_LEN 48
#define COMP_TX_CAP 32768
#define COMP_MATCH_THROTTLE_MS 250

#ifdef _WIN32
typedef SOCKET comp_sock_t;
#define COMP_BAD_SOCK INVALID_SOCKET
#define comp_close closesocket
#define comp_would_block() (WSAGetLastError() == WSAEWOULDBLOCK || WSAGetLastError() == WSAEINPROGRESS)
#define comp_pid() ((int) _getpid())
#else
typedef int comp_sock_t;
#define COMP_BAD_SOCK (-1)
#define comp_close close
#define comp_would_block() (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS)
#define comp_pid() ((int) getpid())
#endif

typedef struct {
    int kind;
    int ckind;
    unsigned costume;
    int stocks;
    int percent;
    int team;
} comp_player_snap;

typedef struct {
    int valid;
    int stkind;
    int match_kind;
    int has_timer;
    int timer_secs;
    int time_limit;
    int teams;
    int paused;
    comp_player_snap players[4];
} comp_match_snap;

static struct {
    int enabled;
    comp_sock_t fd;
    int connected;
    int hello_sent;
    int quit_requested;
    char token[128];

    /* Registered capabilities (host defaults + mod-added) */
    char caps[COMP_MAX_CAPS][COMP_CAP_LEN];
    int n_caps;

    /* Topic state buffers & dedup caches */
    char online_json[4224];
    char replay_path[1024];

    int session_sent;
    const char* last_activity;
    char last_mod_set[128];
    char last_replay[1024];

    int online_dirty;
    char last_online_sig[2048];
    size_t last_online_sig_len;

    int match_sent_state; /* 0 = unsent, 1 = null, 2 = active */
    comp_match_snap sent_match;
    comp_match_snap latest_match;
    uint64_t last_match_ms;
    int was_in_match;
    MeleeStatusServer* mep2;
    int mep2_in_match;
    comp_match_snap mep2_latest_match;

    /* Command handlers registered by mods */
    tgg_companion_cmd_fn handlers[COMP_MAX_HANDLERS];
    int n_handlers;

    /* Outbound ring buffer (never writes partial JSON lines) */
    char tx[COMP_TX_CAP];
    size_t tx_head;
    size_t tx_len;

    /* Receive line buffer */
    char rx[4096];
    size_t rx_len;
} g_comp = {
    .fd = COMP_BAD_SOCK,
};

static size_t json_str(char* out, size_t cap, const char* s)
{
    if (s == NULL) {
        s = "";
    }
    size_t n = 0;
    if (cap < 3) {
        if (cap > 0) {
            out[0] = '\0';
        }
        return 0;
    }
    out[n++] = '"';
    for (; *s != '\0' && n + 8 < cap; s++) {
        const unsigned char c = (unsigned char) *s;
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
            out[n++] = (char) c;
        } else if (c < 0x20) {
            n += (size_t) snprintf(out + n, cap - n, "\\u%04x", c);
        } else {
            out[n++] = (char) c;
        }
    }
    out[n++] = '"';
    out[n] = '\0';
    return n;
}

static void comp_disconnect(void)
{
    if (g_comp.fd != COMP_BAD_SOCK) {
        comp_close(g_comp.fd);
        g_comp.fd = COMP_BAD_SOCK;
    }
    g_comp.connected = 0;
    g_comp.hello_sent = 0;
    g_comp.enabled = 0;
    g_comp.session_sent = 0;
    g_comp.online_dirty = 0;
    g_comp.last_online_sig_len = 0;
    g_comp.match_sent_state = 0;
    g_comp.sent_match.valid = 0;
    g_comp.latest_match.valid = 0;
    g_comp.was_in_match = 0;
    g_comp.tx_head = 0;
    g_comp.tx_len = 0;
    g_comp.rx_len = 0;
}

static void tx_flush(void)
{
    while (g_comp.tx_len > 0 && g_comp.fd != COMP_BAD_SOCK && g_comp.connected) {
        size_t chunk = COMP_TX_CAP - g_comp.tx_head;
        if (chunk > g_comp.tx_len) {
            chunk = g_comp.tx_len;
        }
#ifdef _WIN32
        int n = send(g_comp.fd, g_comp.tx + g_comp.tx_head, (int) chunk, 0);
#else
        ssize_t n = send(g_comp.fd, g_comp.tx + g_comp.tx_head, chunk, MSG_NOSIGNAL);
#endif
        if (n > 0) {
            g_comp.tx_head = (g_comp.tx_head + (size_t) n) % COMP_TX_CAP;
            g_comp.tx_len -= (size_t) n;
        } else if (n < 0 && comp_would_block()) {
            return;
        } else {
            comp_disconnect();
            return;
        }
    }
}

static void tx_append_bytes(const char* data, size_t len)
{
    size_t tail = (g_comp.tx_head + g_comp.tx_len) % COMP_TX_CAP;
    size_t first = COMP_TX_CAP - tail;
    if (first > len) {
        first = len;
    }
    memcpy(g_comp.tx + tail, data, first);
    if (len > first) {
        memcpy(g_comp.tx, data + first, len - first);
    }
    g_comp.tx_len += len;
}

static int comp_send_line(const char* line)
{
    if (g_comp.fd == COMP_BAD_SOCK || !g_comp.connected || line == NULL) {
        return 0;
    }
    size_t len = strlen(line);
    if (len + 1 > COMP_TX_CAP) {
        return 0;
    }
    if (len + 1 > COMP_TX_CAP - g_comp.tx_len) {
        tx_flush();
        if (!g_comp.connected || len + 1 > COMP_TX_CAP - g_comp.tx_len) {
            return 0; /* drop whole line rather than writing a partial frame */
        }
    }
    tx_append_bytes(line, len);
    tx_append_bytes("\n", 1);
    tx_flush();
    return 1;
}

static const char* current_activity(void)
{
    if (host_replay_enabled() || (g_comp.replay_path[0] != '\0' && tgg_in_match())) {
        return "replay";
    }
    if (tgg_in_match()) {
        return tgg_mode() == TGG_MODE_TRAINING ? "training" : "match";
    }
    return "menu";
}

static void push_session_state(void)
{
    if (!g_comp.connected || !g_comp.hello_sent) {
        return;
    }
    const char* activity = current_activity();
    const char* mod_set = tgg_mods_set_id();
    if (mod_set == NULL) {
        mod_set = "";
    }
    const char* rpath =
        (g_comp.replay_path[0] != '\0' && tgg_in_match()) ? g_comp.replay_path : "";
    if (g_comp.session_sent && g_comp.last_activity == activity &&
        strcmp(g_comp.last_mod_set, mod_set) == 0 &&
        strcmp(g_comp.last_replay, rpath) == 0)
    {
        return;
    }
    char mod_set_q[128];
    json_str(mod_set_q, sizeof mod_set_q, mod_set);
    char replay_q[1200];
    json_str(replay_q, sizeof replay_q, rpath);
    char line[2048];
    int n = snprintf(
        line, sizeof line,
        "{\"type\":\"state\",\"topic\":\"session\",\"data\":"
        "{\"activity\":\"%s\",\"mod_set_id\":%s,\"replay_path\":%s}}",
        activity, mod_set_q, replay_q);
    if (n <= 0 || (size_t) n >= sizeof line) {
        return;
    }
    if (comp_send_line(line)) {
        g_comp.session_sent = 1;
        g_comp.last_activity = activity;
        snprintf(g_comp.last_mod_set, sizeof g_comp.last_mod_set, "%s", mod_set);
        snprintf(g_comp.last_replay, sizeof g_comp.last_replay, "%s", rpath);
    }
}

static void push_online_state(void)
{
    if (!g_comp.connected || !g_comp.hello_sent || !g_comp.online_dirty) {
        return;
    }
    const char* online = g_comp.online_json[0] != '\0'
                             ? g_comp.online_json
                             : "{\"state\":\"idle\"}";
    char line[4352];
    int n = snprintf(line, sizeof line,
                     "{\"type\":\"state\",\"topic\":\"online\",\"data\":%s}", online);
    if (n <= 0 || (size_t) n >= sizeof line) {
        return;
    }
    if (comp_send_line(line)) {
        g_comp.online_dirty = 0;
    }
}

static void capture_match_snap(comp_match_snap* out)
{
    memset(out, 0, sizeof *out);
    out->valid = 1;
    const struct StartMeleeRules* rules = gm_GetStartMeleeRules();
    out->stkind = rules != NULL ? (int) rules->stkind : -1;
    out->match_kind = rules != NULL ? (int) rules->match_kind : -1;

    int timer_secs = 0;
    out->has_timer = GetMatchTimer(&timer_secs) ? 1 : 0;
    out->timer_secs = out->has_timer ? timer_secs : 0;
    out->time_limit = (rules != NULL && rules->timer_enabled) ? (int) rules->time_limit : 0;
    out->teams = (rules != NULL && rules->is_teams != 0) ? 1 : 0;
    out->paused = tgg_mode_pause_screen() != 0 ? 1 : 0;

    for (int port = 0; port < 4; port++) {
        const int kind = tgg_player_kind(port);
        out->players[port].kind = kind;
        if (kind == TGG_PLAYER_NONE) {
            continue;
        }
        out->players[port].ckind = (int) Player_GetPlayerCharacter(port);
        out->players[port].costume = Player_GetCostumeId(port);
        int stocks = Player_GetStocks(port);
        out->players[port].stocks = stocks > 0 ? stocks : 0;
        int percent = (int) Player_GetDamage(port);
        out->players[port].percent = percent > 0 ? percent : 0;
        out->players[port].team = Player_GetTeam(port);
    }
}

static int match_snap_structural_eq(const comp_match_snap* a, const comp_match_snap* b)
{
    if (a->valid != b->valid || a->stkind != b->stkind || a->match_kind != b->match_kind ||
        a->time_limit != b->time_limit || a->teams != b->teams || a->paused != b->paused)
    {
        return 0;
    }
    for (int port = 0; port < 4; port++) {
        const comp_player_snap* pa = &a->players[port];
        const comp_player_snap* pb = &b->players[port];
        if (pa->kind != pb->kind) {
            return 0;
        }
        if (pa->kind == TGG_PLAYER_NONE) {
            continue;
        }
        if (pa->ckind != pb->ckind || pa->costume != pb->costume || pa->stocks != pb->stocks ||
            pa->team != pb->team)
        {
            return 0;
        }
    }
    return 1;
}

static int match_snap_eq(const comp_match_snap* a, const comp_match_snap* b)
{
    if (!match_snap_structural_eq(a, b) || a->has_timer != b->has_timer ||
        a->timer_secs != b->timer_secs)
    {
        return 0;
    }
    for (int port = 0; port < 4; port++) {
        if (a->players[port].kind != TGG_PLAYER_NONE &&
            a->players[port].percent != b->players[port].percent)
        {
            return 0;
        }
    }
    return 1;
}

static int format_match_json(const comp_match_snap* snap, char* out, size_t cap)
{
    const char* stage_id = snap->stkind >= 0 ? tgg_content_stage_id(snap->stkind) : NULL;
    const char* stage_name = stage_id != NULL ? tgg_content_stage_name(stage_id) : NULL;

    const char* match_kind = "time";
    if (snap->match_kind == MatchKind_Stock) {
        match_kind = "stock";
    } else if (snap->match_kind == MatchKind_Coin) {
        match_kind = "coin";
    }

    char stage_q[96], sname_q[160];
    json_str(stage_q, sizeof stage_q, stage_id != NULL ? stage_id : "");
    json_str(sname_q, sizeof sname_q, stage_name != NULL ? stage_name : "");

    char timer_field[32];
    if (snap->has_timer) {
        snprintf(timer_field, sizeof timer_field, "%d", snap->timer_secs);
    } else {
        snprintf(timer_field, sizeof timer_field, "null");
    }

    char players[1536];
    size_t plen = 0;
    players[plen++] = '[';
    players[plen] = '\0';

    int count = 0;
    for (int port = 0; port < 4; port++) {
        const comp_player_snap* p = &snap->players[port];
        if (p->kind == TGG_PLAYER_NONE) {
            continue;
        }
        const char* kind_s = p->kind == TGG_PLAYER_HUMAN ? "human"
                             : p->kind == TGG_PLAYER_CPU ? "cpu"
                                                         : "demo";
        const char* cid = tgg_content_character_id(p->ckind);
        char cid_q[96];
        json_str(cid_q, sizeof cid_q, cid != NULL ? cid : "");

        int written = snprintf(
            players + plen, sizeof players - plen,
            "%s{\"port\":%d,\"kind\":\"%s\",\"character\":%s,\"character_id\":%d,"
            "\"costume\":%u,\"stocks\":%d,\"percent\":%d,\"team\":%d}",
            count > 0 ? "," : "", port + 1, kind_s, cid_q, p->ckind, p->costume, p->stocks,
            p->percent, p->team);
        if (written > 0 && plen + (size_t) written < sizeof players) {
            plen += (size_t) written;
        }
        count++;
    }
    if (plen + 1 < sizeof players) {
        players[plen++] = ']';
        players[plen] = '\0';
    }

    int n = snprintf(
        out, cap,
        "{\"stage\":%s,\"stage_name\":%s,\"stage_id\":%d,\"match_kind\":\"%s\","
        "\"timer_secs\":%s,\"time_limit\":%d,\"teams\":%s,\"paused\":%s,\"players\":%s}",
        stage_q, sname_q, snap->stkind, match_kind, timer_field, snap->time_limit,
        snap->teams ? "true" : "false", snap->paused ? "true" : "false", players);
    return n > 0 && (size_t) n < cap;
}

static const char* strip_melee_prefix(const char* s)
{
    if (s == NULL) {
        return NULL;
    }
    return strncmp(s, "melee/", 6) == 0 ? s + 6 : s;
}

static void fill_mep2_match(const comp_match_snap* snap, MeleeStatusMatch* out,
                            MeleeStatusPlayer players[4])
{
    memset(out, 0, sizeof *out);
    const char* stage_id = snap->stkind >= 0 ? tgg_content_stage_id(snap->stkind) : NULL;
    const char* stage_name = stage_id != NULL ? tgg_content_stage_name(stage_id) : NULL;

    out->stage_id = snap->stkind >= 0 ? (uint16_t) snap->stkind : 0;
    out->stage_slug = strip_melee_prefix(stage_id);
    out->stage_name = stage_name;
    out->match_kind = snap->match_kind == MatchKind_Stock ? "stock"
                      : snap->match_kind == MatchKind_Coin ? "coin"
                                                           : "time";
    out->has_timer = snap->has_timer != 0;
    out->timer_secs = snap->timer_secs > 0 ? (uint32_t) snap->timer_secs : 0;
    out->has_time_limit = snap->time_limit > 0;
    out->time_limit_secs = snap->time_limit > 0 ? (uint32_t) snap->time_limit : 0;
    out->teams = snap->teams != 0;
    out->paused = snap->paused != 0;

    size_t count = 0;
    for (int port = 0; port < 4; port++) {
        const comp_player_snap* p = &snap->players[port];
        if (p->kind == TGG_PLAYER_NONE) {
            continue;
        }
        MeleeStatusPlayer* dst = &players[count++];
        memset(dst, 0, sizeof *dst);
        dst->port = (uint8_t) (port + 1);
        dst->kind = p->kind == TGG_PLAYER_HUMAN ? MELEE_STATUS_PLAYER_HUMAN
                    : p->kind == TGG_PLAYER_CPU ? MELEE_STATUS_PLAYER_CPU
                                                : MELEE_STATUS_PLAYER_DEMO;
        dst->character_id = p->ckind >= 0 ? (uint16_t) p->ckind : 0;
        dst->character_slug = strip_melee_prefix(tgg_content_character_id(p->ckind));
        dst->costume = (uint8_t) p->costume;
        dst->stocks = p->stocks > 0 ? (uint16_t) p->stocks : 0;
        dst->percent = p->percent > 0 ? (uint16_t) p->percent : 0;
        dst->team = p->team >= 0 ? (uint8_t) p->team : 0;
    }
    out->players = players;
    out->player_count = count;
}

static size_t compute_stock_winners(const comp_match_snap* snap, uint8_t winners[4],
                                    const char** out_reason)
{
    *out_reason = "unknown";
    if (!snap->valid) {
        return 0;
    }
    if (snap->has_timer && snap->time_limit > 0 && snap->timer_secs == 0) {
        *out_reason = "time";
        return 0;
    }
    if (snap->match_kind != MatchKind_Stock) {
        return 0;
    }
    uint8_t alive_ports[4];
    size_t n_alive = 0;
    int alive_team = -1;
    int single_team = 1;
    int total_players = 0;
    for (int port = 0; port < 4; port++) {
        const comp_player_snap* p = &snap->players[port];
        if (p->kind == TGG_PLAYER_NONE) {
            continue;
        }
        total_players++;
        if (p->stocks > 0) {
            alive_ports[n_alive++] = (uint8_t) (port + 1);
            if (alive_team < 0) {
                alive_team = p->team;
            } else if (alive_team != p->team) {
                single_team = 0;
            }
        }
    }
    if (total_players >= 2 && n_alive > 0 &&
        ((!snap->teams && n_alive == 1) || (snap->teams && single_team)))
    {
        for (size_t i = 0; i < n_alive; i++) {
            winners[i] = alive_ports[i];
        }
        *out_reason = "stocks";
        return n_alive;
    }
    return 0;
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

static void push_match_state(int force)
{
    if (!g_comp.connected || !g_comp.hello_sent) {
        return;
    }
    if (!tgg_in_match()) {
        if (g_comp.match_sent_state == 1) {
            return;
        }
        if (comp_send_line("{\"type\":\"state\",\"topic\":\"match\",\"data\":null}")) {
            g_comp.match_sent_state = 1;
            g_comp.sent_match.valid = 0;
        }
        return;
    }

    comp_match_snap snap;
    capture_match_snap(&snap);
    g_comp.latest_match = snap;

    if (!force && g_comp.match_sent_state == 2 && match_snap_eq(&snap, &g_comp.sent_match)) {
        return;
    }

    const int structural_changed =
        (g_comp.match_sent_state != 2) || !match_snap_structural_eq(&snap, &g_comp.sent_match);
    const uint64_t now = SDL_GetTicks();
    if (!force && !structural_changed && (now - g_comp.last_match_ms) < COMP_MATCH_THROTTLE_MS) {
        return;
    }

    char data[2560];
    if (!format_match_json(&snap, data, sizeof data)) {
        return;
    }
    char line[3072];
    int n = snprintf(line, sizeof line,
                     "{\"type\":\"state\",\"topic\":\"match\",\"data\":%s}", data);
    if (n <= 0 || (size_t) n >= sizeof line) {
        return;
    }
    if (comp_send_line(line)) {
        g_comp.match_sent_state = 2;
        g_comp.sent_match = snap;
        g_comp.last_match_ms = now;
    }
}

static void push_all_topics(void)
{
    push_session_state();
    push_online_state();
    push_match_state(1);
}

static void send_ack(int id, int ok, const char* reason)
{
    char line[256];
    if (ok) {
        snprintf(line, sizeof line, "{\"type\":\"ack\",\"id\":%d,\"ok\":true}", id);
    } else {
        char rq[128];
        json_str(rq, sizeof rq, reason != NULL && reason[0] != '\0' ? reason : "failed");
        snprintf(line, sizeof line, "{\"type\":\"ack\",\"id\":%d,\"ok\":false,\"reason\":%s}",
                 id, rq);
    }
    comp_send_line(line);
}

static void handle_command(const char* line)
{
    const char* p = line;
    jval* root = jparse(&p, 0);
    if (root == NULL || root->type != J_OBJ) {
        jfree(root);
        return;
    }
    const char* cmd = jstr(root, "cmd");
    if (cmd == NULL || cmd[0] == '\0') {
        jfree(root);
        return;
    }
    int id = (int) jnum(root, "id");

    if (strcmp(cmd, "focus") == 0) {
        SDL_Window* win = host_window();
        if (win != NULL) {
            SDL_RestoreWindow(win);
            SDL_RaiseWindow(win);
        }
        send_ack(id, 1, NULL);
        jfree(root);
        return;
    }
    if (strcmp(cmd, "quit") == 0) {
        send_ack(id, 1, NULL);
        g_comp.quit_requested = 1;
        jfree(root);
        return;
    }
    if (strcmp(cmd, "leave_match") == 0) {
        for (int i = 0; i < g_comp.n_handlers; i++) {
            char ignored[64] = "";
            g_comp.handlers[i]("leave_match", "", ignored, (int) sizeof ignored);
        }
        if (tgg_in_match() || host_screen_choosing()) {
            host_screen_leave_to_menu();
        }
        send_ack(id, 1, NULL);
        push_session_state();
        push_online_state();
        jfree(root);
        return;
    }

    const char* arg = jstr(root, "arg");
    if (arg == NULL) {
        if (strcmp(cmd, "join_room") == 0) {
            arg = jstr(root, "code");
        } else if (strcmp(cmd, "start_search") == 0) {
            arg = jstr(root, "mode");
        } else if (strcmp(cmd, "load_replay") == 0) {
            arg = jstr(root, "path");
        }
    }
    if (arg == NULL) {
        arg = "";
    }

    for (int i = 0; i < g_comp.n_handlers; i++) {
        char reason[64] = "";
        int rc = g_comp.handlers[i](cmd, arg, reason, (int) sizeof reason);
        if (rc > 0) {
            continue;
        }
        send_ack(id, rc == 0, reason);
        push_session_state();
        push_online_state();
        jfree(root);
        return;
    }

    send_ack(id, 0, "unsupported");
    jfree(root);
}

static void add_cap_internal(const char* cap)
{
    if (cap == NULL || cap[0] == '\0' || g_comp.n_caps >= COMP_MAX_CAPS) {
        return;
    }
    for (int i = 0; i < g_comp.n_caps; i++) {
        if (strcmp(g_comp.caps[i], cap) == 0) {
            return;
        }
    }
    snprintf(g_comp.caps[g_comp.n_caps++], COMP_CAP_LEN, "%s", cap);
}

static void send_hello(void)
{
    if (!g_comp.connected || g_comp.hello_sent) {
        return;
    }
    add_cap_internal("match");
    add_cap_internal("events");

    char tok_q[260], mod_q[128];
    json_str(tok_q, sizeof tok_q, g_comp.token);
    const char* mod_set = tgg_mods_set_id();
    json_str(mod_q, sizeof mod_q, mod_set != NULL ? mod_set : "");

    char caps_json[1024];
    size_t clen = 0;
    caps_json[clen++] = '[';
    caps_json[clen] = '\0';
    for (int i = 0; i < g_comp.n_caps; i++) {
        char cq[COMP_CAP_LEN * 2 + 4];
        json_str(cq, sizeof cq, g_comp.caps[i]);
        int w = snprintf(caps_json + clen, sizeof caps_json - clen, "%s%s", i > 0 ? "," : "", cq);
        if (w > 0 && clen + (size_t) w < sizeof caps_json) {
            clen += (size_t) w;
        }
    }
    if (clen + 1 < sizeof caps_json) {
        caps_json[clen++] = ']';
        caps_json[clen] = '\0';
    }

    char hello[1600];
    snprintf(hello, sizeof hello,
             "{\"type\":\"hello\",\"v\":2,\"token\":%s,\"pid\":%d,\"mod_set_id\":%s,\"caps\":%s}",
             tok_q, comp_pid(), mod_q, caps_json);
    if (!comp_send_line(hello)) {
        return;
    }
    g_comp.hello_sent = 1;
    g_comp.session_sent = 0;
    g_comp.online_dirty = 1;
    g_comp.match_sent_state = 0;
    g_comp.sent_match.valid = 0;
    push_all_topics();
}

static void poll_connect(void)
{
    if (g_comp.connected || g_comp.fd == COMP_BAD_SOCK) {
        return;
    }
#ifdef _WIN32
    WSAPOLLFD pfd = { .fd = g_comp.fd, .events = POLLOUT };
    int r = WSAPoll(&pfd, 1, 0);
#else
    struct pollfd pfd = { .fd = g_comp.fd, .events = POLLOUT };
    int r = poll(&pfd, 1, 0);
#endif
    if (r <= 0) {
        return;
    }
    int err = 0;
    socklen_t len = sizeof err;
    if (getsockopt(g_comp.fd, SOL_SOCKET, SO_ERROR, (char*) &err, &len) != 0 || err != 0) {
        comp_disconnect();
        return;
    }
    g_comp.connected = 1;
    send_hello();
}

static void poll_rx(void)
{
    while (g_comp.fd != COMP_BAD_SOCK && g_comp.connected) {
        size_t avail = sizeof g_comp.rx - 1 - g_comp.rx_len;
        if (avail == 0) {
            g_comp.rx_len = 0;
            avail = sizeof g_comp.rx - 1;
        }
#ifdef _WIN32
        int n = recv(g_comp.fd, g_comp.rx + g_comp.rx_len, (int) avail, 0);
#else
        ssize_t n = recv(g_comp.fd, g_comp.rx + g_comp.rx_len, avail, 0);
#endif
        if (n > 0) {
            g_comp.rx_len += (size_t) n;
            g_comp.rx[g_comp.rx_len] = '\0';
            char* start = g_comp.rx;
            for (char* nl; (nl = strchr(start, '\n')) != NULL;) {
                *nl = '\0';
                if (start[0] != '\0') {
                    handle_command(start);
                }
                start = nl + 1;
            }
            size_t rem = strlen(start);
            memmove(g_comp.rx, start, rem);
            g_comp.rx_len = rem;
        } else if (n == 0) {
            comp_disconnect();
            return;
        } else if (comp_would_block()) {
            return;
        } else {
            comp_disconnect();
            return;
        }
    }
}

void host_companion_init(void)
{
    init_mep2_server();

    const char* env = getenv("TGG_COMPANION");
    if (env == NULL || env[0] == '\0') {
        return;
    }
    /* Format: 127.0.0.1:<port>:<token> */
    char host[64] = "";
    unsigned port = 0;
    char token[128] = "";
    if (sscanf(env, "%63[^:]:%u:%127s", host, &port, token) != 3 || port == 0 || port > 65535) {
        return;
    }
    if (strcmp(host, "127.0.0.1") != 0) {
        return; /* loopback only */
    }
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return;
    }
#endif
    comp_sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == COMP_BAD_SOCK) {
        return;
    }
#ifdef _WIN32
    u_long nb = 1;
    ioctlsocket(fd, FIONBIO, &nb);
#else
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (const char*) &one, sizeof one);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t) port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    int rc = connect(fd, (struct sockaddr*) &addr, sizeof addr);
    if (rc != 0 && !comp_would_block()) {
        comp_close(fd);
        return;
    }
    g_comp.fd = fd;
    g_comp.enabled = 1;
    g_comp.connected = (rc == 0);
    snprintf(g_comp.token, sizeof g_comp.token, "%s", token);
    if (g_comp.connected) {
        send_hello();
    }
}

static void update_mep2_frame(void)
{
    if (g_comp.mep2 == NULL) {
        return;
    }
    const uint64_t now = SDL_GetTicks();
    const char* activity = current_activity();
    const char* mod_set = tgg_mods_set_id();
    const char* rpath =
        (g_comp.replay_path[0] != '\0' && tgg_in_match()) ? g_comp.replay_path : NULL;

    melee_status_server_set_session(
        g_comp.mep2, activity, (mod_set != NULL && mod_set[0] != '\0') ? mod_set : NULL, rpath);

    const int in_match = tgg_in_match() != 0;
    if (g_comp.mep2_in_match && !in_match) {
        MeleeStatusMatch final_match;
        MeleeStatusPlayer players[4];
        const MeleeStatusMatch* mp = NULL;
        if (g_comp.mep2_latest_match.valid) {
            fill_mep2_match(&g_comp.mep2_latest_match, &final_match, players);
            mp = &final_match;
        }
        uint8_t winners[4];
        const char* reason = "unknown";
        size_t n_winners = compute_stock_winners(&g_comp.mep2_latest_match, winners, &reason);
        melee_status_server_emit_match_ended(g_comp.mep2, mp, winners, n_winners, reason);
        g_comp.mep2_latest_match.valid = 0;
        melee_status_server_set_match(g_comp.mep2, NULL, now);
    } else if (in_match) {
        comp_match_snap snap;
        capture_match_snap(&snap);
        g_comp.mep2_latest_match = snap;
        MeleeStatusMatch m;
        MeleeStatusPlayer players[4];
        fill_mep2_match(&snap, &m, players);
        melee_status_server_set_match(g_comp.mep2, &m, now);
    }
    g_comp.mep2_in_match = in_match;

    melee_status_server_set_replay(g_comp.mep2, rpath, 0, 0, false,
                                   tgg_mode_pause_screen() != 0, false, now);
    melee_status_server_poll(g_comp.mep2, now);
}

void host_companion_frame(void)
{
    update_mep2_frame();

    if (!g_comp.enabled) {
        return;
    }
    if (!g_comp.connected) {
        poll_connect();
    }
    if (!g_comp.connected) {
        return;
    }
    tx_flush();
    poll_rx();
    if (!g_comp.connected) {
        return;
    }

    const int in_match = tgg_in_match() != 0;
    if (g_comp.was_in_match && !in_match) {
        char data[2560];
        const char* payload = (g_comp.latest_match.valid &&
                               format_match_json(&g_comp.latest_match, data, sizeof data))
                                  ? data
                                  : "{}";
        tgg_companion_emit_event("match_ended", payload);
        g_comp.latest_match.valid = 0;
    }
    g_comp.was_in_match = in_match;

    push_session_state();
    push_online_state();
    push_match_state(0);
    tx_flush();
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

    if (!g_comp.connected || !g_comp.hello_sent) {
        return;
    }
    comp_send_line("{\"type\":\"restarting\"}");
    tx_flush();
    if (g_comp.fd != COMP_BAD_SOCK) {
#ifdef _WIN32
        shutdown(g_comp.fd, SD_SEND);
#else
        shutdown(g_comp.fd, SHUT_WR);
#endif
    }
    comp_disconnect();
}

void host_companion_close(void)
{
    if (g_comp.mep2 != NULL) {
        melee_status_server_free(g_comp.mep2);
        g_comp.mep2 = NULL;
    }
    comp_disconnect();
}

/* ---- Internal mod API (tgg/internal/companion.h) --------------------------- */

void tgg_companion_add_cap(const char* cap)
{
    add_cap_internal(cap);
}

static void format_string_array(char* out, size_t cap, const char* const* items, int count)
{
    size_t len = 0;
    out[len++] = '[';
    out[len] = '\0';
    for (int i = 0; i < count && i < TGG_COMPANION_MAX_PLAYERS; i++) {
        if (items[i] == NULL || items[i][0] == '\0') {
            continue;
        }
        char pq[140];
        json_str(pq, sizeof pq, items[i]);
        int w = snprintf(out + len, cap - len, "%s%s", len > 1 ? "," : "", pq);
        if (w > 0 && len + (size_t) w < cap) {
            len += (size_t) w;
        }
    }
    if (len + 1 < cap) {
        out[len++] = ']';
        out[len] = '\0';
    }
}

static size_t sig_append_bytes(char* buf, size_t pos, size_t cap, const void* data, size_t len)
{
    if (pos == (size_t) -1 || pos + len > cap) {
        return (size_t) -1;
    }
    memcpy(buf + pos, data, len);
    return pos + len;
}

static size_t sig_append_str(char* buf, size_t pos, size_t cap, const char* s)
{
    if (pos == (size_t) -1) {
        return pos;
    }
    if (s == NULL) {
        s = "";
    }
    return sig_append_bytes(buf, pos, cap, s, strlen(s) + 1);
}

static size_t pack_online_sig(const tgg_companion_online* s, char* buf, size_t cap)
{
    struct {
        uint64_t search_ms;
        int n_players;
        int room_n_players;
        int room_max;
    } hdr;
    memset(&hdr, 0, sizeof hdr);

    if (s == NULL || s->state == NULL || s->state[0] == '\0') {
        size_t pos = sig_append_bytes(buf, 0, cap, &hdr, sizeof hdr);
        return sig_append_str(buf, pos, cap, "");
    }

    int n_players = s->n_players;
    if (n_players < 0) {
        n_players = 0;
    } else if (n_players > TGG_COMPANION_MAX_PLAYERS) {
        n_players = TGG_COMPANION_MAX_PLAYERS;
    }
    int room_n_players = s->room_n_players;
    if (room_n_players < 0) {
        room_n_players = 0;
    } else if (room_n_players > TGG_COMPANION_MAX_PLAYERS) {
        room_n_players = TGG_COMPANION_MAX_PLAYERS;
    }

    hdr.search_ms = s->search_ms;
    hdr.n_players = n_players;
    hdr.room_n_players = room_n_players;
    hdr.room_max = s->room_max;

    size_t pos = sig_append_bytes(buf, 0, cap, &hdr, sizeof hdr);
    pos = sig_append_str(buf, pos, cap, s->state);
    pos = sig_append_str(buf, pos, cap, s->queue_label);
    for (int i = 0; i < n_players; i++) {
        pos = sig_append_str(buf, pos, cap, s->players[i]);
    }
    pos = sig_append_str(buf, pos, cap, s->room_code);
    pos = sig_append_str(buf, pos, cap, s->room_link);
    pos = sig_append_str(buf, pos, cap, s->room_host);
    for (int i = 0; i < room_n_players; i++) {
        pos = sig_append_str(buf, pos, cap, s->room_players[i]);
    }
    pos = sig_append_str(buf, pos, cap, s->signin_url);
    pos = sig_append_str(buf, pos, cap, s->signin_code);
    pos = sig_append_str(buf, pos, cap, s->why);
    return pos;
}

void tgg_companion_set_online(const tgg_companion_online* s)
{
    push_mep2_online(s);

    if (!g_comp.enabled) {
        return;
    }

    char sig[sizeof g_comp.last_online_sig];
    const size_t sig_len = pack_online_sig(s, sig, sizeof sig);
    if (sig_len != (size_t) -1 && sig_len == g_comp.last_online_sig_len &&
        memcmp(sig, g_comp.last_online_sig, sig_len) == 0)
    {
        if (g_comp.online_dirty) {
            push_online_state();
        }
        return;
    }

    char next[sizeof g_comp.online_json];
    if (s == NULL || s->state == NULL || s->state[0] == '\0') {
        snprintf(next, sizeof next, "{\"state\":\"idle\"}");
    } else {
        char st[64], ql[160], code[48], link[160], host[160], url[320], scode[80], why[700];
        json_str(st, sizeof st, s->state);
        json_str(ql, sizeof ql, s->queue_label);
        json_str(code, sizeof code, s->room_code);
        json_str(link, sizeof link, s->room_link);
        json_str(host, sizeof host, s->room_host);
        json_str(url, sizeof url, s->signin_url);
        json_str(scode, sizeof scode, s->signin_code);
        json_str(why, sizeof why, s->why);

        char match_players[TGG_COMPANION_MAX_PLAYERS * 140 + 8];
        format_string_array(match_players, sizeof match_players, s->players, s->n_players);

        char room_players[TGG_COMPANION_MAX_PLAYERS * 140 + 8];
        format_string_array(room_players, sizeof room_players, s->room_players, s->room_n_players);

        snprintf(next, sizeof next,
                 "{\"state\":%s,\"queue_label\":%s,\"search_ms\":%llu,\"players\":%s,"
                 "\"room\":{\"code\":%s,\"link\":%s,\"host\":%s,\"players\":%s,\"max\":%d},"
                 "\"signin\":{\"url\":%s,\"code\":%s},\"why\":%s}",
                 st, ql, (unsigned long long) s->search_ms, match_players,
                 code, link, host, room_players, s->room_max, url, scode, why);
    }

    if (sig_len != (size_t) -1) {
        memcpy(g_comp.last_online_sig, sig, sig_len);
        g_comp.last_online_sig_len = sig_len;
    } else {
        g_comp.last_online_sig_len = 0;
    }

    if (strcmp(next, g_comp.online_json) != 0) {
        snprintf(g_comp.online_json, sizeof g_comp.online_json, "%s", next);
        g_comp.online_dirty = 1;
    }
    push_online_state();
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
    if (g_comp.mep2 != NULL && name != NULL && strcmp(name, "replay_saved") == 0 &&
        json_data != NULL)
    {
        const char* p = json_data;
        jval* root = jparse(&p, 0);
        const char* path = (root != NULL && root->type == J_OBJ) ? jstr(root, "path") : NULL;
        if (path != NULL && path[0] != '\0') {
            melee_status_server_emit_replay_saved(g_comp.mep2, path);
        }
        jfree(root);
    }
    if (!g_comp.connected || !g_comp.hello_sent || name == NULL || name[0] == '\0') {
        return;
    }
    char name_q[96];
    json_str(name_q, sizeof name_q, name);
    const char* data = (json_data != NULL && json_data[0] != '\0') ? json_data : "{}";
    char line[3072];
    int n = snprintf(line, sizeof line, "{\"type\":\"event\",\"name\":%s,\"data\":%s}",
                     name_q, data);
    if (n > 0 && (size_t) n < sizeof line) {
        comp_send_line(line);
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
