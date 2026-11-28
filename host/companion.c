/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Companion protocol (TGG_COMPANION=127.0.0.1:<port>:<token>):
 * Outbound loopback TCP connection from tgg-melee to tgg-studio.
 * Sends newline-delimited JSON snapshots of game + online state and handles
 * commands (focus, quit, start_search, stop_search, host_room, join_room,
 * leave_room) on the displayed frame without blocking.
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

#include "host.h"
#include "tgg_cli.h"
#include "tgg_mods.h"
#define TGG_RUNTIME 1
#include "tgg/mode.h"
#include "tgg/internal/companion.h"

int tgg_in_match(void);

#define COMP_MAX_HANDLERS 16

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
    /* Last serialized state snapshot so we only push on change */
    char last_state[5120];
    char online_json[3072];
    char replay_path[1024];
    tgg_companion_cmd_fn handlers[COMP_MAX_HANDLERS];
    int n_handlers;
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
}

static void comp_send_line(const char* line)
{
    if (g_comp.fd == COMP_BAD_SOCK || !g_comp.connected) {
        return;
    }
    size_t len = strlen(line);
    char buf[5248];
    if (len + 2 > sizeof buf) {
        return;
    }
    memcpy(buf, line, len);
    buf[len++] = '\n';
    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        int n = send(g_comp.fd, buf + sent, (int) (len - sent), 0);
#else
        ssize_t n = send(g_comp.fd, buf + sent, len - sent, MSG_NOSIGNAL);
#endif
        if (n > 0) {
            sent += (size_t) n;
        } else if (n < 0 && comp_would_block()) {
            break; /* loopback buffer full; next state push will resync */
        } else {
            comp_disconnect();
            return;
        }
    }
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

static void push_state(void)
{
    if (!g_comp.connected || !g_comp.hello_sent) {
        return;
    }
    const char* activity = current_activity();
    const char* mod_set = tgg_mods_set_id();
    char mod_set_q[128];
    json_str(mod_set_q, sizeof mod_set_q, mod_set != NULL ? mod_set : "");
    char replay_q[1200];
    const char* rpath = (g_comp.replay_path[0] != '\0' && tgg_in_match()) ? g_comp.replay_path : "";
    json_str(replay_q, sizeof replay_q, rpath);
    const char* online = g_comp.online_json[0] != '\0'
                             ? g_comp.online_json
                             : "{\"state\":\"idle\"}";
    char line[5120];
    snprintf(line, sizeof line,
             "{\"type\":\"state\",\"activity\":\"%s\",\"mod_set_id\":%s,\"replay_path\":%s,\"online\":%s}",
             activity, mod_set_q, replay_q, online);
    if (strcmp(line, g_comp.last_state) == 0) {
        return;
    }
    snprintf(g_comp.last_state, sizeof g_comp.last_state, "%s", line);
    comp_send_line(line);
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
        push_state();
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
        push_state();
        jfree(root);
        return;
    }

    send_ack(id, 0, "unsupported");
    jfree(root);
}

static void send_hello(void)
{
    if (!g_comp.connected || g_comp.hello_sent) {
        return;
    }
    char tok_q[260], mod_q[128];
    json_str(tok_q, sizeof tok_q, g_comp.token);
    const char* mod_set = tgg_mods_set_id();
    json_str(mod_q, sizeof mod_q, mod_set != NULL ? mod_set : "");
    char hello[512];
    snprintf(hello, sizeof hello,
             "{\"type\":\"hello\",\"v\":1,\"token\":%s,\"pid\":%d,\"mod_set_id\":%s}",
             tok_q, comp_pid(), mod_q);
    comp_send_line(hello);
    g_comp.hello_sent = 1;
    g_comp.last_state[0] = '\0';
    push_state();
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
    poll_rx();
    push_state();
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

void tgg_companion_set_online(const tgg_companion_online* s)
{
    if (s == NULL || s->state == NULL || s->state[0] == '\0') {
        snprintf(g_comp.online_json, sizeof g_comp.online_json, "{\"state\":\"idle\"}");
        push_state();
        return;
    }
    char st[64], ql[160], opp[160], code[48], link[160], host[160], url[320], scode[80], why[700];
    json_str(st, sizeof st, s->state);
    json_str(ql, sizeof ql, s->queue_label);
    json_str(opp, sizeof opp, s->opponent);
    json_str(code, sizeof code, s->room_code);
    json_str(link, sizeof link, s->room_link);
    json_str(host, sizeof host, s->room_host);
    json_str(url, sizeof url, s->signin_url);
    json_str(scode, sizeof scode, s->signin_code);
    json_str(why, sizeof why, s->why);

    char players[TGG_COMPANION_MAX_PLAYERS * 140 + 8] = "[";
    for (int i = 0; i < s->room_n_players && i < TGG_COMPANION_MAX_PLAYERS; i++) {
        char pq[140];
        json_str(pq, sizeof pq, s->room_players[i]);
        snprintf(players + strlen(players), sizeof players - strlen(players), "%s%s",
                 i > 0 ? "," : "", pq);
    }
    snprintf(players + strlen(players), sizeof players - strlen(players), "]");

    snprintf(g_comp.online_json, sizeof g_comp.online_json,
             "{\"state\":%s,\"queue_label\":%s,\"search_ms\":%llu,\"opponent\":%s,"
             "\"room\":{\"code\":%s,\"link\":%s,\"host\":%s,\"players\":%s,\"max\":%d},"
             "\"signin\":{\"url\":%s,\"code\":%s},\"why\":%s}",
             st, ql, (unsigned long long) s->search_ms, opp,
             code, link, host, players, s->room_max, url, scode, why);
    push_state();
}

void tgg_companion_set_replay(const char* path)
{
    if (path == NULL || path[0] == '\0') {
        g_comp.replay_path[0] = '\0';
    } else {
        snprintf(g_comp.replay_path, sizeof g_comp.replay_path, "%s", path);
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
