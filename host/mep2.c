/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * MEP-2 (Melee Game Status Protocol) local, read-only NDJSON publisher.
 *
 * - Local runtime registry:
 *     Linux:   $XDG_RUNTIME_DIR/melee-status/<pid>.json (fallback /tmp/melee-status-<uid>)
 *     macOS:   $TMPDIR/melee-status/<pid>.json
 *     Windows: %LOCALAPPDATA%\melee-status\<pid>.json
 *     Test override: MELEE_STATUS_DIR
 * - Transport:
 *     POSIX:   Unix domain stream socket (<dir>/<pid>.sock, mode 0600)
 *     Windows: loopback-only TCP (127.0.0.1:0)
 * - Strictly read-only: drains & discards all inbound bytes from observers.
 * - Non-blocking: bounded per-observer ring buffers (32 KiB, max 16 observers).
 * - Privacy by default: never emits sign-in secrets or private room codes/links.
 */
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>
#include <process.h>
#else
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "host.h"
#include "mep2.h"
#include "tgg/internal/companion.h"

extern const char tgg_game_version[];

#define MEP2_MAX_OBSERVERS 16
#define MEP2_TX_CAP 32768
#define MEP2_THROTTLE_MS 250

#ifdef _WIN32
typedef SOCKET mep2_sock_t;
#define MEP2_BAD_SOCK INVALID_SOCKET
#define mep2_close_sock closesocket
#define mep2_would_block() \
    (WSAGetLastError() == WSAEWOULDBLOCK || WSAGetLastError() == WSAEINPROGRESS)
#define mep2_pid() ((unsigned) _getpid())
#else
typedef int mep2_sock_t;
#define MEP2_BAD_SOCK (-1)
#define mep2_close_sock close
#define mep2_would_block() (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS)
#define mep2_pid() ((unsigned) getpid())
#endif

typedef struct {
    mep2_sock_t fd;
    char tx[MEP2_TX_CAP];
    size_t head;
    size_t len;
} mep2_observer;

static struct {
    int active;
    mep2_sock_t listen_fd;
    char desc_path[1024];
    char sock_path[1024];
    char hello_line[1024];

    char session_line[2048];
    char online_line[4608];
    char match_line[3072];
    char replay_line[1536];

    char pending_match_line[3072];
    int has_pending_match;
    uint64_t last_match_ms;

    char last_replay_path[1024];
    int last_replay_paused;
    int last_replay_frame;
    int replay_active;
    uint64_t last_replay_ms;

    mep2_observer obs[MEP2_MAX_OBSERVERS];
} g_mep2 = {
    .listen_fd = MEP2_BAD_SOCK,
};

static size_t mep2_json_str(char* out, size_t cap, const char* s)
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

static size_t mep2_json_opt_str(char* out, size_t cap, const char* s)
{
    if (s == NULL || s[0] == '\0') {
        return (size_t) snprintf(out, cap, "null");
    }
    return mep2_json_str(out, cap, s);
}

static void mep2_format_str_array(char* out, size_t cap, const char* const* items, int count)
{
    size_t len = 0;
    out[len++] = '[';
    out[len] = '\0';
    for (int i = 0; i < count && i < TGG_COMPANION_MAX_PLAYERS; i++) {
        if (items[i] == NULL || items[i][0] == '\0') {
            continue;
        }
        char q[160];
        mep2_json_str(q, sizeof q, items[i]);
        int w = snprintf(out + len, cap - len, "%s%s", len > 1 ? "," : "", q);
        if (w > 0 && len + (size_t) w < cap) {
            len += (size_t) w;
        }
    }
    if (len + 1 < cap) {
        out[len++] = ']';
        out[len] = '\0';
    }
}

static uint64_t mep2_unix_ms(void)
{
    return (uint64_t) time(NULL) * 1000ULL;
}

static void mep2_set_nonblocking(mep2_sock_t fd)
{
#ifdef _WIN32
    u_long nb = 1;
    ioctlsocket(fd, FIONBIO, &nb);
#else
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
#endif
}

static void obs_close(mep2_observer* o)
{
    if (o->fd != MEP2_BAD_SOCK) {
        mep2_close_sock(o->fd);
        o->fd = MEP2_BAD_SOCK;
    }
    o->head = 0;
    o->len = 0;
}

static void obs_pump(mep2_observer* o)
{
    if (o->fd == MEP2_BAD_SOCK) {
        return;
    }

    /* Strictly read-only: drain and discard any inbound observer bytes. */
    char discard[256];
    for (;;) {
#ifdef _WIN32
        int r = recv(o->fd, discard, (int) sizeof discard, 0);
#else
        ssize_t r = recv(o->fd, discard, sizeof discard, 0);
#endif
        if (r > 0) {
            continue;
        }
        if (r == 0) {
            obs_close(o);
            return;
        }
        if (mep2_would_block()) {
            break;
        }
        obs_close(o);
        return;
    }

    while (o->len > 0 && o->fd != MEP2_BAD_SOCK) {
        size_t chunk = MEP2_TX_CAP - o->head;
        if (chunk > o->len) {
            chunk = o->len;
        }
#ifdef _WIN32
        int n = send(o->fd, o->tx + o->head, (int) chunk, 0);
#elif defined(MSG_NOSIGNAL)
        ssize_t n = send(o->fd, o->tx + o->head, chunk, MSG_NOSIGNAL);
#else
        ssize_t n = send(o->fd, o->tx + o->head, chunk, 0);
#endif
        if (n > 0) {
            o->head = (o->head + (size_t) n) % MEP2_TX_CAP;
            o->len -= (size_t) n;
        } else if (n < 0 && mep2_would_block()) {
            return;
        } else {
            obs_close(o);
            return;
        }
    }
}

static void obs_append(mep2_observer* o, const char* data, size_t len)
{
    size_t tail = (o->head + o->len) % MEP2_TX_CAP;
    size_t first = MEP2_TX_CAP - tail;
    if (first > len) {
        first = len;
    }
    memcpy(o->tx + tail, data, first);
    if (len > first) {
        memcpy(o->tx, data + first, len - first);
    }
    o->len += len;
}

static void obs_enqueue_line(mep2_observer* o, const char* line)
{
    if (o->fd == MEP2_BAD_SOCK || line == NULL || line[0] == '\0') {
        return;
    }
    size_t len = strlen(line);
    if (len + 1 > MEP2_TX_CAP) {
        return;
    }
    if (len + 1 > MEP2_TX_CAP - o->len) {
        obs_pump(o);
        if (o->fd == MEP2_BAD_SOCK || len + 1 > MEP2_TX_CAP - o->len) {
            return; /* drop whole line rather than writing a partial frame */
        }
    }
    obs_append(o, line, len);
    obs_append(o, "\n", 1);
    obs_pump(o);
}

static void broadcast_line(const char* line)
{
    if (!g_mep2.active || line == NULL || line[0] == '\0') {
        return;
    }
    for (int i = 0; i < MEP2_MAX_OBSERVERS; i++) {
        if (g_mep2.obs[i].fd != MEP2_BAD_SOCK) {
            obs_enqueue_line(&g_mep2.obs[i], line);
        }
    }
}

static int resolve_registry_dir(char* out, size_t cap)
{
    const char* override = getenv("MELEE_STATUS_DIR");
    if (override != NULL && override[0] != '\0') {
        int n = snprintf(out, cap, "%s", override);
        return n > 0 && (size_t) n < cap;
    }
#ifdef _WIN32
    const char* base = getenv("LOCALAPPDATA");
    if (base == NULL || base[0] == '\0') {
        base = getenv("TEMP");
    }
    if (base == NULL || base[0] == '\0') {
        return 0;
    }
    int n = snprintf(out, cap, "%s\\melee-status", base);
    return n > 0 && (size_t) n < cap;
#elif defined(__APPLE__)
    const char* tmp = getenv("TMPDIR");
    if (tmp == NULL || tmp[0] == '\0') {
        tmp = "/tmp";
    }
    int n = snprintf(out, cap, "%s/melee-status", tmp);
    return n > 0 && (size_t) n < cap;
#else
    const char* xdg = getenv("XDG_RUNTIME_DIR");
    if (xdg != NULL && xdg[0] != '\0') {
        int n = snprintf(out, cap, "%s/melee-status", xdg);
        return n > 0 && (size_t) n < cap;
    }
    int n = snprintf(out, cap, "/tmp/melee-status-%u", (unsigned) getuid());
    return n > 0 && (size_t) n < cap;
#endif
}

static int ensure_private_dir(const char* dir)
{
#ifdef _WIN32
    if (_mkdir(dir) != 0 && errno != EEXIST) {
        return 0;
    }
    return 1;
#else
    if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
        return 0;
    }
    (void) chmod(dir, 0700);
    return 1;
#endif
}

void host_mep2_init(void)
{
    if (g_mep2.active) {
        return;
    }
    const char* disable = getenv("MELEE_STATUS_DISABLE");
    if (disable != NULL && disable[0] == '1') {
        return;
    }
    const char* override_dir = getenv("MELEE_STATUS_DIR");
    if (host_headless() && (override_dir == NULL || override_dir[0] == '\0')) {
        return;
    }

    for (int i = 0; i < MEP2_MAX_OBSERVERS; i++) {
        g_mep2.obs[i].fd = MEP2_BAD_SOCK;
    }

    char dir[768];
    if (!resolve_registry_dir(dir, sizeof dir) || !ensure_private_dir(dir)) {
        return;
    }

    const unsigned pid = mep2_pid();
    const uint64_t started_ms = mep2_unix_ms();
    char instance_id[64];
    snprintf(instance_id, sizeof instance_id, "%u-%llu", pid, (unsigned long long) started_ms);

    char transport_json[1152];
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return;
    }
    mep2_sock_t lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd == MEP2_BAD_SOCK) {
        return;
    }
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(lfd, (struct sockaddr*) &addr, sizeof addr) != 0 || listen(lfd, 8) != 0) {
        mep2_close_sock(lfd);
        return;
    }
    int alen = (int) sizeof addr;
    if (getsockname(lfd, (struct sockaddr*) &addr, &alen) != 0) {
        mep2_close_sock(lfd);
        return;
    }
    mep2_set_nonblocking(lfd);
    snprintf(transport_json, sizeof transport_json, "{\"tcp\":\"127.0.0.1:%u\"}",
             (unsigned) ntohs(addr.sin_port));
    g_mep2.sock_path[0] = '\0';
    snprintf(g_mep2.desc_path, sizeof g_mep2.desc_path, "%s\\%u.json", dir, pid);
#else
    snprintf(g_mep2.sock_path, sizeof g_mep2.sock_path, "%s/%u.sock", dir, pid);
    struct sockaddr_un addr;
    if (strlen(g_mep2.sock_path) >= sizeof addr.sun_path) {
        return;
    }
    (void) unlink(g_mep2.sock_path);
    mep2_sock_t lfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (lfd == MEP2_BAD_SOCK) {
        return;
    }
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof addr.sun_path, "%s", g_mep2.sock_path);
    if (bind(lfd, (struct sockaddr*) &addr, sizeof addr) != 0 || listen(lfd, 8) != 0) {
        mep2_close_sock(lfd);
        (void) unlink(g_mep2.sock_path);
        g_mep2.sock_path[0] = '\0';
        return;
    }
    (void) chmod(g_mep2.sock_path, 0600);
    mep2_set_nonblocking(lfd);
    char sock_q[1100];
    mep2_json_str(sock_q, sizeof sock_q, g_mep2.sock_path);
    snprintf(transport_json, sizeof transport_json, "{\"unix\":%s}", sock_q);
    snprintf(g_mep2.desc_path, sizeof g_mep2.desc_path, "%s/%u.json", dir, pid);
#endif

    char ver_q[128], inst_q[96];
    mep2_json_str(ver_q, sizeof ver_q, tgg_game_version);
    mep2_json_str(inst_q, sizeof inst_q, instance_id);

    snprintf(g_mep2.hello_line, sizeof g_mep2.hello_line,
             "{\"type\":\"hello\",\"v\":1,\"instance_id\":%s,\"pid\":%u,"
             "\"host\":{\"name\":\"tgg-melee\",\"version\":%s},"
             "\"caps\":[\"session\",\"online\",\"match\",\"replay\",\"events\"]}",
             inst_q, pid, ver_q);

    snprintf(g_mep2.session_line, sizeof g_mep2.session_line,
             "{\"type\":\"state\",\"topic\":\"session\",\"data\":"
             "{\"activity\":\"menu\",\"profile\":null,\"replay_path\":null}}");
    snprintf(g_mep2.online_line, sizeof g_mep2.online_line,
             "{\"type\":\"state\",\"topic\":\"online\",\"data\":"
             "{\"state\":\"idle\",\"queue\":null,\"search_ms\":null,"
             "\"players\":[],\"lobby\":null,\"reason\":null}}");
    snprintf(g_mep2.match_line, sizeof g_mep2.match_line,
             "{\"type\":\"state\",\"topic\":\"match\",\"data\":null}");
    snprintf(g_mep2.replay_line, sizeof g_mep2.replay_line,
             "{\"type\":\"state\",\"topic\":\"replay\",\"data\":null}");

    char tmp_path[1040];
    snprintf(tmp_path, sizeof tmp_path, "%s.tmp", g_mep2.desc_path);
    FILE* f = fopen(tmp_path, "wb");
    if (f == NULL) {
        mep2_close_sock(lfd);
#ifndef _WIN32
        if (g_mep2.sock_path[0] != '\0') {
            (void) unlink(g_mep2.sock_path);
            g_mep2.sock_path[0] = '\0';
        }
#endif
        return;
    }
    fprintf(f,
            "{\"v\":1,\"instance_id\":%s,\"pid\":%u,\"started_at_ms\":%llu,"
            "\"host\":{\"name\":\"tgg-melee\",\"version\":%s},\"transport\":%s}\n",
            inst_q, pid, (unsigned long long) started_ms, ver_q, transport_json);
    fclose(f);
#ifndef _WIN32
    (void) chmod(tmp_path, 0600);
#endif
    if (rename(tmp_path, g_mep2.desc_path) != 0) {
        (void) remove(tmp_path);
        mep2_close_sock(lfd);
#ifndef _WIN32
        if (g_mep2.sock_path[0] != '\0') {
            (void) unlink(g_mep2.sock_path);
            g_mep2.sock_path[0] = '\0';
        }
#endif
        return;
    }

    g_mep2.listen_fd = lfd;
    g_mep2.active = 1;
}

void host_mep2_poll(uint64_t now_ms)
{
    if (!g_mep2.active) {
        return;
    }

    if (g_mep2.has_pending_match && (now_ms - g_mep2.last_match_ms) >= MEP2_THROTTLE_MS) {
        snprintf(g_mep2.match_line, sizeof g_mep2.match_line, "%s", g_mep2.pending_match_line);
        g_mep2.has_pending_match = 0;
        g_mep2.last_match_ms = now_ms;
        broadcast_line(g_mep2.match_line);
    }

    for (;;) {
        mep2_sock_t cfd = accept(g_mep2.listen_fd, NULL, NULL);
        if (cfd == MEP2_BAD_SOCK) {
            break;
        }
        int slot = -1;
        for (int i = 0; i < MEP2_MAX_OBSERVERS; i++) {
            if (g_mep2.obs[i].fd == MEP2_BAD_SOCK) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            mep2_close_sock(cfd);
            continue;
        }
        mep2_set_nonblocking(cfd);
        g_mep2.obs[slot].fd = cfd;
        g_mep2.obs[slot].head = 0;
        g_mep2.obs[slot].len = 0;
        obs_enqueue_line(&g_mep2.obs[slot], g_mep2.hello_line);
        obs_enqueue_line(&g_mep2.obs[slot], g_mep2.session_line);
        obs_enqueue_line(&g_mep2.obs[slot], g_mep2.online_line);
        obs_enqueue_line(&g_mep2.obs[slot], g_mep2.match_line);
        obs_enqueue_line(&g_mep2.obs[slot], g_mep2.replay_line);
    }

    for (int i = 0; i < MEP2_MAX_OBSERVERS; i++) {
        if (g_mep2.obs[i].fd != MEP2_BAD_SOCK) {
            obs_pump(&g_mep2.obs[i]);
        }
    }
}

void host_mep2_set_session(const char* activity, const char* profile, const char* replay_path)
{
    if (!g_mep2.active) {
        return;
    }
    char act_q[64], prof_q[160], rpath_q[1200];
    mep2_json_str(act_q, sizeof act_q, activity != NULL ? activity : "menu");
    mep2_json_opt_str(prof_q, sizeof prof_q, profile);
    mep2_json_opt_str(rpath_q, sizeof rpath_q, replay_path);

    char next[sizeof g_mep2.session_line];
    int n = snprintf(next, sizeof next,
                     "{\"type\":\"state\",\"topic\":\"session\",\"data\":"
                     "{\"activity\":%s,\"profile\":%s,\"replay_path\":%s}}",
                     act_q, prof_q, rpath_q);
    if (n <= 0 || (size_t) n >= sizeof next || strcmp(next, g_mep2.session_line) == 0) {
        return;
    }
    memcpy(g_mep2.session_line, next, (size_t) n + 1);
    broadcast_line(g_mep2.session_line);
}

static const char* map_online_state(const char* state)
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

void host_mep2_set_online(const struct tgg_companion_online* s)
{
    if (!g_mep2.active) {
        return;
    }
    char next[sizeof g_mep2.online_line];
    if (s == NULL || s->state == NULL || s->state[0] == '\0') {
        snprintf(next, sizeof next,
                 "{\"type\":\"state\",\"topic\":\"online\",\"data\":"
                 "{\"state\":\"idle\",\"queue\":null,\"search_ms\":null,"
                 "\"players\":[],\"lobby\":null,\"reason\":null}}");
    } else {
        char st_q[64], ql_q[160], why_q[700];
        mep2_json_str(st_q, sizeof st_q, map_online_state(s->state));
        mep2_json_opt_str(ql_q, sizeof ql_q, s->queue_label);
        mep2_json_opt_str(why_q, sizeof why_q, s->why);

        char search_s[32];
        if (s->search_ms > 0) {
            snprintf(search_s, sizeof search_s, "%llu", (unsigned long long) s->search_ms);
        } else {
            snprintf(search_s, sizeof search_s, "null");
        }

        char players_a[TGG_COMPANION_MAX_PLAYERS * 164 + 8];
        mep2_format_str_array(players_a, sizeof players_a, s->players, s->n_players);

        /* Privacy rule: never emit private room codes or invite links on MEP-2. */
        char lobby_json[2048];
        const int in_lobby = (s->room_host != NULL && s->room_host[0] != '\0') ||
                             s->room_n_players > 0 || s->room_max > 0;
        if (in_lobby) {
            char host_q[160];
            mep2_json_str(host_q, sizeof host_q, s->room_host != NULL ? s->room_host : "");
            char rplayers_a[TGG_COMPANION_MAX_PLAYERS * 164 + 8];
            mep2_format_str_array(rplayers_a, sizeof rplayers_a, s->room_players,
                                  s->room_n_players);
            snprintf(lobby_json, sizeof lobby_json,
                     "{\"host\":%s,\"players\":%s,\"max\":%d,\"code\":null}", host_q, rplayers_a,
                     s->room_max > 0 ? s->room_max : 0);
        } else {
            snprintf(lobby_json, sizeof lobby_json, "null");
        }

        snprintf(next, sizeof next,
                 "{\"type\":\"state\",\"topic\":\"online\",\"data\":"
                 "{\"state\":%s,\"queue\":%s,\"search_ms\":%s,"
                 "\"players\":%s,\"lobby\":%s,\"reason\":%s}}",
                 st_q, ql_q, search_s, players_a, lobby_json, why_q);
    }

    if (strcmp(next, g_mep2.online_line) == 0) {
        return;
    }
    snprintf(g_mep2.online_line, sizeof g_mep2.online_line, "%s", next);
    broadcast_line(g_mep2.online_line);
}

void host_mep2_set_match_json(const char* match_json, int structural_changed, uint64_t now_ms)
{
    if (!g_mep2.active) {
        return;
    }
    char next[sizeof g_mep2.match_line];
    int n = snprintf(next, sizeof next,
                     "{\"type\":\"state\",\"topic\":\"match\",\"data\":%s}",
                     match_json != NULL ? match_json : "null");
    if (n <= 0 || (size_t) n >= sizeof next) {
        return;
    }
    if (strcmp(next, g_mep2.match_line) == 0) {
        g_mep2.has_pending_match = 0;
        return;
    }
    if (structural_changed || now_ms - g_mep2.last_match_ms >= MEP2_THROTTLE_MS) {
        memcpy(g_mep2.match_line, next, (size_t) n + 1);
        g_mep2.has_pending_match = 0;
        g_mep2.last_match_ms = now_ms;
        broadcast_line(g_mep2.match_line);
    } else {
        memcpy(g_mep2.pending_match_line, next, (size_t) n + 1);
        g_mep2.has_pending_match = 1;
    }
}

void host_mep2_set_replay(const char* path, int frame, int paused, uint64_t now_ms)
{
    if (!g_mep2.active) {
        return;
    }
    if (path == NULL || path[0] == '\0') {
        if (!g_mep2.replay_active) {
            return;
        }
        g_mep2.replay_active = 0;
        g_mep2.last_replay_path[0] = '\0';
        snprintf(g_mep2.replay_line, sizeof g_mep2.replay_line,
                 "{\"type\":\"state\",\"topic\":\"replay\",\"data\":null}");
        broadcast_line(g_mep2.replay_line);
        return;
    }

    const int structural = !g_mep2.replay_active || strcmp(g_mep2.last_replay_path, path) != 0 ||
                           g_mep2.last_replay_paused != paused;
    if (!structural && g_mep2.last_replay_frame == frame) {
        return;
    }
    if (!structural && (now_ms - g_mep2.last_replay_ms) < MEP2_THROTTLE_MS) {
        return;
    }

    char path_q[1200];
    mep2_json_str(path_q, sizeof path_q, path);
    int n = snprintf(g_mep2.replay_line, sizeof g_mep2.replay_line,
                     "{\"type\":\"state\",\"topic\":\"replay\",\"data\":"
                     "{\"path\":%s,\"frame\":%d,\"total_frames\":null,"
                     "\"paused\":%s,\"takeover\":false}}",
                     path_q, frame, paused ? "true" : "false");
    if (n <= 0 || (size_t) n >= sizeof g_mep2.replay_line) {
        return;
    }
    g_mep2.replay_active = 1;
    snprintf(g_mep2.last_replay_path, sizeof g_mep2.last_replay_path, "%s", path);
    g_mep2.last_replay_paused = paused;
    g_mep2.last_replay_frame = frame;
    g_mep2.last_replay_ms = now_ms;
    broadcast_line(g_mep2.replay_line);
}

void host_mep2_emit_match_ended(const char* match_json, const int* winners, int n_winners,
                                const char* end_reason)
{
    if (!g_mep2.active) {
        return;
    }
    char warr[64];
    size_t wlen = 0;
    warr[wlen++] = '[';
    warr[wlen] = '\0';
    for (int i = 0; i < n_winners && i < 4; i++) {
        int w = snprintf(warr + wlen, sizeof warr - wlen, "%s%d", i > 0 ? "," : "", winners[i]);
        if (w > 0 && wlen + (size_t) w < sizeof warr) {
            wlen += (size_t) w;
        }
    }
    if (wlen + 1 < sizeof warr) {
        warr[wlen++] = ']';
        warr[wlen] = '\0';
    }

    char reason_q[48];
    mep2_json_str(reason_q, sizeof reason_q,
                  (end_reason != NULL && end_reason[0] != '\0') ? end_reason : "unknown");

    char line[3200];
    int n = snprintf(line, sizeof line,
                     "{\"type\":\"event\",\"name\":\"match_ended\",\"data\":"
                     "{\"match\":%s,\"winners\":%s,\"end_reason\":%s}}",
                     match_json != NULL ? match_json : "null", warr, reason_q);
    if (n > 0 && (size_t) n < sizeof line) {
        broadcast_line(line);
    }
}

void host_mep2_emit_event(const char* name, const char* json_data)
{
    if (!g_mep2.active || name == NULL || name[0] == '\0') {
        return;
    }
    char name_q[96];
    mep2_json_str(name_q, sizeof name_q, name);
    const char* data = (json_data != NULL && json_data[0] != '\0') ? json_data : "{}";
    char line[3200];
    int n = snprintf(line, sizeof line, "{\"type\":\"event\",\"name\":%s,\"data\":%s}", name_q,
                     data);
    if (n > 0 && (size_t) n < sizeof line) {
        broadcast_line(line);
    }
}

void host_mep2_restarting(void)
{
    if (!g_mep2.active) {
        return;
    }
    broadcast_line("{\"type\":\"event\",\"name\":\"restarting\",\"data\":{}}");
    host_mep2_close();
}

void host_mep2_close(void)
{
    if (!g_mep2.active) {
        return;
    }
    for (int i = 0; i < MEP2_MAX_OBSERVERS; i++) {
        obs_close(&g_mep2.obs[i]);
    }
    if (g_mep2.listen_fd != MEP2_BAD_SOCK) {
        mep2_close_sock(g_mep2.listen_fd);
        g_mep2.listen_fd = MEP2_BAD_SOCK;
    }
    if (g_mep2.desc_path[0] != '\0') {
        (void) remove(g_mep2.desc_path);
        g_mep2.desc_path[0] = '\0';
    }
#ifndef _WIN32
    if (g_mep2.sock_path[0] != '\0') {
        (void) unlink(g_mep2.sock_path);
        g_mep2.sock_path[0] = '\0';
    }
#endif
    g_mep2.active = 0;
}
