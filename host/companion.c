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

#include <aurora/aurora.h>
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
#include "tgg_cli.h"
#include "tgg_mods.h"
#define TGG_RUNTIME 1
#include "tgg/content.h"
#include "tgg/mode.h"
#include "tgg/player.h"
#include "tgg/internal/companion.h"

int tgg_in_match(void);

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
    char online_json[3584];
    char replay_path[1024];
    char last_session[2048];
    char last_online[4096];
    char last_match[3072];
    char last_match_key[512];
    char last_active_match[2560];
    uint64_t last_match_ms;
    int was_in_match;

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
    char mod_set_q[128];
    json_str(mod_set_q, sizeof mod_set_q, mod_set != NULL ? mod_set : "");
    char replay_q[1200];
    const char* rpath =
        (g_comp.replay_path[0] != '\0' && tgg_in_match()) ? g_comp.replay_path : "";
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
    if (strcmp(line, g_comp.last_session) == 0) {
        return;
    }
    if (comp_send_line(line)) {
        snprintf(g_comp.last_session, sizeof g_comp.last_session, "%s", line);
    }
}

static void push_online_state(void)
{
    if (!g_comp.connected || !g_comp.hello_sent) {
        return;
    }
    const char* online = g_comp.online_json[0] != '\0'
                             ? g_comp.online_json
                             : "{\"state\":\"idle\"}";
    char line[4096];
    int n = snprintf(line, sizeof line,
                     "{\"type\":\"state\",\"topic\":\"online\",\"data\":%s}", online);
    if (n <= 0 || (size_t) n >= sizeof line) {
        return;
    }
    if (strcmp(line, g_comp.last_online) == 0) {
        return;
    }
    if (comp_send_line(line)) {
        snprintf(g_comp.last_online, sizeof g_comp.last_online, "%s", line);
    }
}

static int build_match_json(char* out, size_t cap, char* key_out, size_t key_cap)
{
    const struct StartMeleeRules* rules = gm_GetStartMeleeRules();
    const int stkind = rules != NULL ? (int) rules->stkind : -1;
    const char* stage_id = stkind >= 0 ? tgg_content_stage_id(stkind) : NULL;
    const char* stage_name = stage_id != NULL ? tgg_content_stage_name(stage_id) : NULL;

    int timer_secs = 0;
    const bool has_timer = GetMatchTimer(&timer_secs);
    const int time_limit = (rules != NULL && rules->timer_enabled) ? (int) rules->time_limit : 0;
    const bool teams = rules != NULL && rules->is_teams != 0;
    const bool paused = tgg_mode_pause_screen() != 0;
    const char* match_kind = "time";
    if (rules != NULL) {
        if (rules->match_kind == MatchKind_Stock) {
            match_kind = "stock";
        } else if (rules->match_kind == MatchKind_Coin) {
            match_kind = "coin";
        }
    }

    char stage_q[96], sname_q[160];
    json_str(stage_q, sizeof stage_q, stage_id != NULL ? stage_id : "");
    json_str(sname_q, sizeof sname_q, stage_name != NULL ? stage_name : "");

    char timer_field[32];
    if (has_timer) {
        snprintf(timer_field, sizeof timer_field, "%d", timer_secs);
    } else {
        snprintf(timer_field, sizeof timer_field, "null");
    }

    char players[1536];
    size_t plen = 0;
    players[plen++] = '[';
    players[plen] = '\0';

    size_t klen = (size_t) snprintf(key_out, key_cap, "%d|%s|%d|%d", stkind, match_kind,
                                    teams ? 1 : 0, paused ? 1 : 0);

    int count = 0;
    for (int port = 0; port < 4; port++) {
        const int kind = tgg_player_kind(port);
        if (kind == TGG_PLAYER_NONE) {
            continue;
        }
        const char* kind_s = kind == TGG_PLAYER_HUMAN ? "human"
                             : kind == TGG_PLAYER_CPU ? "cpu"
                                                      : "demo";
        const int ckind = (int) Player_GetPlayerCharacter(port);
        const char* cid = tgg_content_character_id(ckind);
        char cid_q[96];
        json_str(cid_q, sizeof cid_q, cid != NULL ? cid : "");
        const unsigned costume = Player_GetCostumeId(port);
        int stocks = Player_GetStocks(port);
        if (stocks < 0) {
            stocks = 0;
        }
        int percent = (int) Player_GetDamage(port);
        if (percent < 0) {
            percent = 0;
        }
        const int team = Player_GetTeam(port);

        int written = snprintf(
            players + plen, sizeof players - plen,
            "%s{\"port\":%d,\"kind\":\"%s\",\"character\":%s,\"character_id\":%d,"
            "\"costume\":%u,\"stocks\":%d,\"percent\":%d,\"team\":%d}",
            count > 0 ? "," : "", port + 1, kind_s, cid_q, ckind, costume, stocks, percent, team);
        if (written > 0 && plen + (size_t) written < sizeof players) {
            plen += (size_t) written;
        }
        if (klen < key_cap) {
            int kw = snprintf(key_out + klen, key_cap - klen, "|%d:%d:%u:%d:%d", port + 1, ckind,
                              costume, stocks, team);
            if (kw > 0) {
                klen += (size_t) kw;
            }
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
        stage_q, sname_q, stkind, match_kind, timer_field, time_limit,
        teams ? "true" : "false", paused ? "true" : "false", players);
    return n > 0 && (size_t) n < cap;
}

static void push_match_state(int force)
{
    if (!g_comp.connected || !g_comp.hello_sent) {
        return;
    }
    if (!tgg_in_match()) {
        const char* line = "{\"type\":\"state\",\"topic\":\"match\",\"data\":null}";
        if (strcmp(line, g_comp.last_match) != 0 && comp_send_line(line)) {
            snprintf(g_comp.last_match, sizeof g_comp.last_match, "%s", line);
            g_comp.last_match_key[0] = '\0';
        }
        return;
    }

    char data[2560];
    char key[512];
    if (!build_match_json(data, sizeof data, key, sizeof key)) {
        return;
    }
    snprintf(g_comp.last_active_match, sizeof g_comp.last_active_match, "%s", data);

    char line[3072];
    int n = snprintf(line, sizeof line,
                     "{\"type\":\"state\",\"topic\":\"match\",\"data\":%s}", data);
    if (n <= 0 || (size_t) n >= sizeof line) {
        return;
    }
    if (strcmp(line, g_comp.last_match) == 0) {
        return;
    }

    const uint64_t now = SDL_GetTicks();
    const int structural_changed = strcmp(key, g_comp.last_match_key) != 0;
    if (!force && !structural_changed && (now - g_comp.last_match_ms) < COMP_MATCH_THROTTLE_MS) {
        return;
    }
    if (comp_send_line(line)) {
        snprintf(g_comp.last_match, sizeof g_comp.last_match, "%s", line);
        snprintf(g_comp.last_match_key, sizeof g_comp.last_match_key, "%s", key);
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
        SDL_Window* win = aurora_get_window();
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
    g_comp.last_session[0] = '\0';
    g_comp.last_online[0] = '\0';
    g_comp.last_match[0] = '\0';
    g_comp.last_match_key[0] = '\0';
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

void host_companion_frame(void)
{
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
        tgg_companion_emit_event(
            "match_ended", g_comp.last_active_match[0] != '\0' ? g_comp.last_active_match : "{}");
        g_comp.last_active_match[0] = '\0';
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

void tgg_companion_set_online(const tgg_companion_online* s)
{
    if (s == NULL || s->state == NULL || s->state[0] == '\0') {
        snprintf(g_comp.online_json, sizeof g_comp.online_json, "{\"state\":\"idle\"}");
        push_online_state();
        return;
    }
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

    snprintf(g_comp.online_json, sizeof g_comp.online_json,
             "{\"state\":%s,\"queue_label\":%s,\"search_ms\":%llu,\"players\":%s,"
             "\"room\":{\"code\":%s,\"link\":%s,\"host\":%s,\"players\":%s,\"max\":%d},"
             "\"signin\":{\"url\":%s,\"code\":%s},\"why\":%s}",
             st, ql, (unsigned long long) s->search_ms, match_players,
             code, link, host, room_players, s->room_max, url, scode, why);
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
