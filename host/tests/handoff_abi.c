/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * End-to-end C ABI test for melee-handoff (MEP-3) bundled into libtgg_gfx.a
 * and host/support JSON helpers:
 *   - melee_handoff_host_create / handoff_env / poll / emit_event / destroy
 *   - melee_handoff_host_connect_env rejecting non-loopback / invalid tokens
 *   - melee_handoff_host_connect_env over loopback TCP with full hello + command
 *     (focus, set_online, join_room, load_replay) + ack + event round-trip
 *   - tgg_support_extract_json_string & tgg_support_encode_online_private_json
 */
#include <melee_handoff.h>
#include <support/tgg_support.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <direct.h>
#include <process.h>
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET test_sock_t;
#define TEST_INVALID_SOCK INVALID_SOCKET
#define test_close_sock closesocket
#define test_getpid _getpid
#define test_rmdir _rmdir
static void test_sleep_ms(unsigned ms)
{
    Sleep(ms);
}
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
typedef int test_sock_t;
#define TEST_INVALID_SOCK (-1)
#define test_close_sock close
#define test_getpid getpid
#define test_rmdir rmdir
static void test_sleep_ms(unsigned ms)
{
    struct timespec ts;
    ts.tv_sec = (time_t) (ms / 1000u);
    ts.tv_nsec = (long) ((ms % 1000u) * 1000000u);
    nanosleep(&ts, NULL);
}
#endif

static int g_failures;

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            g_failures++;                                                         \
        }                                                                         \
    } while (0)

static bool send_all(test_sock_t fd, const char* data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        int n = send(fd, data + sent, (int) (len - sent), 0);
#else
        ssize_t n = send(fd, data + sent, len - sent, 0);
#endif
        if (n <= 0) {
            return false;
        }
        sent += (size_t) n;
    }
    return true;
}

static bool recv_line(test_sock_t fd, char* buf, size_t cap)
{
    size_t pos = 0;
    while (pos + 1 < cap) {
        char ch = 0;
#ifdef _WIN32
        int n = recv(fd, &ch, 1, 0);
#else
        ssize_t n = recv(fd, &ch, 1, 0);
#endif
        if (n <= 0) {
            return false;
        }
        if (ch == '\n') {
            buf[pos] = '\0';
            return true;
        }
        buf[pos++] = ch;
    }
    buf[cap - 1] = '\0';
    return false;
}

static bool poll_for_cmd(MeleeHandoffHost* host, MeleeHandoffCommand* out)
{
    for (int i = 0; i < 200; i++) {
        int32_t rc = melee_handoff_host_poll(host, out);
        if (rc == 1) {
            return true;
        }
        if (rc < 0) {
            return false;
        }
        test_sleep_ms(5);
    }
    return false;
}

static void test_json_helpers(void)
{
    char out[512];
    CHECK(tgg_support_extract_json_string(
        "{\"path\":\"/replays/game 1.slp\"}", "path", out, sizeof out));
    CHECK(strcmp(out, "/replays/game 1.slp") == 0);
    CHECK(!tgg_support_extract_json_string("{\"other\":\"x\"}", "path", out, sizeof out));
    CHECK(out[0] == '\0');
    CHECK(!tgg_support_extract_json_string("{bad", "path", out, sizeof out));

    CHECK(tgg_support_encode_online_private_json(
        "ABCD", "https://textures.gg/r/ABCD", "https://textures.gg/auth", "1234-5678",
        out, sizeof out));
    CHECK(strstr(out, "\"room_code\":\"ABCD\"") != NULL);
    CHECK(strstr(out, "\"room_link\":\"https://textures.gg/r/ABCD\"") != NULL);
    CHECK(strstr(out, "\"signin_url\":\"https://textures.gg/auth\"") != NULL);
    CHECK(strstr(out, "\"signin_code\":\"1234-5678\"") != NULL);
}

static void test_create_and_validation(void)
{
    const char* caps[] = {
        "focus", "quit", "set_online", "x.tgg.online_private", "online", "join_room", "replay",
        "load_replay",
    };
    const size_t n_caps = sizeof caps / sizeof caps[0];

    char dir[256];
#ifdef _WIN32
    const char* tmp = getenv("TEMP");
    if (tmp == NULL || tmp[0] == '\0') {
        tmp = ".";
    }
    snprintf(dir, sizeof dir, "%s\\tgg-mep3-test-%d", tmp, (int) test_getpid());
#else
    snprintf(dir, sizeof dir, "/tmp/tgg-mep3-test-%d", (int) test_getpid());
#endif

    MeleeHandoffHost* host = melee_handoff_host_create("tgg-melee", "0.1.0", caps, n_caps, dir);
    CHECK(host != NULL);
    if (host != NULL) {
        const char* env = melee_handoff_host_handoff_env(host);
        CHECK(env != NULL && env[0] != '\0');
        CHECK(melee_handoff_host_controller_count(host) == 0);

        MeleeHandoffCommand cmd;
        CHECK(melee_handoff_host_poll(host, &cmd) == 0);
        CHECK(melee_handoff_host_emit_event(host, "x.tgg.online_private",
                                            "{\"room_code\":\"X\"}") == 0);
        CHECK(melee_handoff_host_emit_event(host, "x.tgg.online_private", "{invalid") == -1);
        melee_handoff_host_destroy(host);
    }
    (void) test_rmdir(dir);

    const char* bad_remote =
        "tcp://192.168.1.5:4242#0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    CHECK(melee_handoff_host_connect_env("tgg-melee", "0.1.0", caps, n_caps, bad_remote) == NULL);

    const char* bad_token = "tcp://127.0.0.1:4242#short";
    CHECK(melee_handoff_host_connect_env("tgg-melee", "0.1.0", caps, n_caps, bad_token) == NULL);
}

static void test_connect_env_roundtrip(void)
{
    const char* tok = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    const char* caps[] = {
        "focus", "quit", "set_online", "x.tgg.online_private", "online", "join_room", "replay",
        "load_replay",
    };
    const size_t n_caps = sizeof caps / sizeof caps[0];

    test_sock_t listener = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(listener != TEST_INVALID_SOCK);
    if (listener == TEST_INVALID_SOCK) {
        return;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;

    CHECK(bind(listener, (struct sockaddr*) &addr, (int) sizeof addr) == 0);
    CHECK(listen(listener, 1) == 0);

    socklen_t alen = (socklen_t) sizeof addr;
    CHECK(getsockname(listener, (struct sockaddr*) &addr, &alen) == 0);
    const uint16_t port = ntohs(addr.sin_port);
    CHECK(port != 0);

    char env[256];
    snprintf(env, sizeof env, "tcp://127.0.0.1:%u#%s", (unsigned) port, tok);

    MeleeHandoffHost* host = melee_handoff_host_connect_env("tgg-melee", "0.1.0", caps, n_caps, env);
    CHECK(host != NULL);
    if (host == NULL) {
        test_close_sock(listener);
        return;
    }
    CHECK(melee_handoff_host_handoff_env(host) == NULL);

    test_sock_t peer = accept(listener, NULL, NULL);
    CHECK(peer != TEST_INVALID_SOCK);
    if (peer == TEST_INVALID_SOCK) {
        melee_handoff_host_destroy(host);
        test_close_sock(listener);
        return;
    }

#ifdef _WIN32
    DWORD tv = 3000;
    setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, (const char*) &tv, sizeof tv);
#else
    struct timeval tv;
    tv.tv_sec = 3;
    tv.tv_usec = 0;
    setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif

    /* Pump poll so outbound host flushes its hello if needed */
    MeleeHandoffCommand cmd;
    (void) melee_handoff_host_poll(host, &cmd);

    char line[4096];
    CHECK(recv_line(peer, line, sizeof line));
    CHECK(strstr(line, "\"type\":\"hello\"") != NULL);
    CHECK(strstr(line, "\"tgg-melee\"") != NULL);
    CHECK(strstr(line, "\"x.tgg.online_private\"") != NULL);
    CHECK(strstr(line, tok) != NULL);

    /* Send controller hello + 3 commands */
    char hello_msg[512];
    snprintf(hello_msg, sizeof hello_msg,
             "{\"schema\":\"mep.handoff/1\",\"type\":\"hello\",\"protocol_version\":1,"
             "\"token\":\"%s\",\"client\":{\"name\":\"test-ctrl\",\"version\":\"0.1.0\"},"
             "\"capabilities\":[]}\n",
             tok);
    CHECK(send_all(peer, hello_msg, strlen(hello_msg)));

    const char* cmds =
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"c1\",\"need\":[\"set_online\"],"
        "\"action\":{\"kind\":\"set_online\",\"state\":\"searching\",\"queue\":\"unranked\"}}\n"
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"c2\",\"need\":[\"join_room\"],"
        "\"action\":{\"kind\":\"join_room\",\"room_id\":\"ABCD\",\"role\":\"host\"}}\n"
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"c3\",\"need\":[\"load_replay\"],"
        "\"action\":{\"kind\":\"load_replay\",\"path\":\"/tmp/match.slp\"}}\n";
    CHECK(send_all(peer, cmds, strlen(cmds)));

    CHECK(poll_for_cmd(host, &cmd));
    CHECK(cmd.kind == MELEE_HANDOFF_ACTION_SET_ONLINE);
    CHECK(cmd.id != NULL && strcmp(cmd.id, "c1") == 0);
    CHECK(cmd.online_state != NULL && strcmp(cmd.online_state, "searching") == 0);
    CHECK(cmd.online_queue != NULL && strcmp(cmd.online_queue, "unranked") == 0);
    CHECK(melee_handoff_host_controller_count(host) == 1);
    CHECK(melee_handoff_host_ack(host, cmd.conn_id, cmd.id, MELEE_HANDOFF_ACK_OK, NULL, NULL) == 0);

    CHECK(poll_for_cmd(host, &cmd));
    CHECK(cmd.kind == MELEE_HANDOFF_ACTION_JOIN_ROOM);
    CHECK(cmd.id != NULL && strcmp(cmd.id, "c2") == 0);
    CHECK(cmd.room_role == MELEE_HANDOFF_ROLE_HOST);
    CHECK(cmd.room_id != NULL && strcmp(cmd.room_id, "ABCD") == 0);
    CHECK(melee_handoff_host_ack(host, cmd.conn_id, cmd.id, MELEE_HANDOFF_ACK_OK, NULL, NULL) == 0);

    CHECK(poll_for_cmd(host, &cmd));
    CHECK(cmd.kind == MELEE_HANDOFF_ACTION_LOAD_REPLAY);
    CHECK(cmd.id != NULL && strcmp(cmd.id, "c3") == 0);
    CHECK(cmd.path != NULL && strcmp(cmd.path, "/tmp/match.slp") == 0);
    CHECK(melee_handoff_host_ack(host, cmd.conn_id, cmd.id, MELEE_HANDOFF_ACK_REJECTED, "busy",
                                 NULL) == 0);

    /* Emit private online event + restarting event */
    char priv_json[1024];
    CHECK(tgg_support_encode_online_private_json("WXYZ", "https://textures.gg/r/WXYZ", "", "",
                                                 priv_json, sizeof priv_json));
    CHECK(melee_handoff_host_emit_event(host, "x.tgg.online_private", priv_json) == 1);
    CHECK(melee_handoff_host_emit_event(host, "restarting", "{}") == 1);

    /* Read back 3 acks + 2 events */
    CHECK(recv_line(peer, line, sizeof line));
    CHECK(strstr(line, "\"type\":\"ack\"") != NULL && strstr(line, "\"c1\"") != NULL &&
          strstr(line, "\"ok\":true") != NULL);
    CHECK(recv_line(peer, line, sizeof line));
    CHECK(strstr(line, "\"type\":\"ack\"") != NULL && strstr(line, "\"c2\"") != NULL &&
          strstr(line, "\"ok\":true") != NULL);
    CHECK(recv_line(peer, line, sizeof line));
    CHECK(strstr(line, "\"type\":\"ack\"") != NULL && strstr(line, "\"c3\"") != NULL &&
          strstr(line, "\"ok\":false") != NULL && strstr(line, "\"busy\"") != NULL);
    CHECK(recv_line(peer, line, sizeof line));
    CHECK(strstr(line, "\"type\":\"event\"") != NULL &&
          strstr(line, "\"x.tgg.online_private\"") != NULL &&
          strstr(line, "\"WXYZ\"") != NULL);
    CHECK(recv_line(peer, line, sizeof line));
    CHECK(strstr(line, "\"type\":\"event\"") != NULL &&
          strstr(line, "\"restarting\"") != NULL);

    test_close_sock(peer);
    test_close_sock(listener);
    melee_handoff_host_destroy(host);
}

int main(void)
{
#ifdef _WIN32
    WSADATA wsa;
    CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
#endif
    test_json_helpers();
    test_create_and_validation();
    test_connect_env_roundtrip();
#ifdef _WIN32
    WSACleanup();
#endif
    if (g_failures > 0) {
        fprintf(stderr, "handoff-abi: %d failure(s)\n", g_failures);
        return 1;
    }
    return 0;
}
