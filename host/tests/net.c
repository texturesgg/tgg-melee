/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg/net.h (host/net) on this system: datagrams over loopback, addresses
 * read and written, a datagram too big for its buffer, a port in use, the
 * per-mod socket limit, the refusal in simulation code, this machine's
 * addresses, the sockets the port closes at exit, a connection both ways and
 * one refused, random bytes, and the root certificates. Each system's sockets
 * differ in these places (Winsock above all), so it runs on each.
 */
#include <stdio.h>
#include <string.h>

#include "host.h"
#include "net/tgg_net.h"
#include "tgg_mods.h"
#define TGG_RUNTIME 1
#include "tgg/net.h"

/* What net.c asks of the rest of the port */
int host_in_logic_frame;
int tgg_mods_of(const void* addr)
{
    return addr == NULL ? -1 : 0;
}
const char* tgg_mods_id(int mod)
{
    return mod == 0 ? "test.net" : NULL;
}

static const char self = 0;
static int failures;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            fprintf(stderr, "net test: %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            failures++;                                                             \
        }                                                                           \
    } while (0)

#define EQ(got, want)                                                               \
    do {                                                                            \
        const long g_ = (long) (got), w_ = (long) (want);                           \
        if (g_ != w_) {                                                             \
            fprintf(stderr, "net test: %s:%d: %s is %ld, not %ld\n", __FILE__, __LINE__, \
                    #got, g_, w_);                                                  \
            failures++;                                                             \
        }                                                                           \
    } while (0)

static void text_is(const tgg_net_addr* a, const char* want)
{
    char buf[TGG_NET_ADDR_TEXT];
    tgg_net_addr_format(a, buf, sizeof buf);
    if (strcmp(buf, want) != 0) {
        fprintf(stderr, "net test: wrote \"%s\", not \"%s\"\n", buf, want);
        failures++;
    }
}

static void addresses(void)
{
    tgg_net_addr a;
    EQ(tgg_net_resolve("192.168.1.20:51000", 7, &a), TGG_NET_OK);
    EQ(a.family, TGG_NET_IPV4);
    EQ(a.port, 51000);
    EQ(a.ip[0], 192);
    EQ(a.ip[3], 20);
    text_is(&a, "192.168.1.20:51000");
    EQ(tgg_net_resolve("10.0.0.1", 7, &a), TGG_NET_OK);
    EQ(a.port, 7);
    a.port = 0;
    text_is(&a, "10.0.0.1");
    EQ(tgg_net_resolve("[::1]:9", 0, &a), TGG_NET_OK);
    EQ(a.family, TGG_NET_IPV6);
    text_is(&a, "[::1]:9");
    EQ(tgg_net_resolve("fe80::1", 5, &a), TGG_NET_OK);
    EQ(a.family, TGG_NET_IPV6);
    EQ(a.port, 5);
    EQ(tgg_net_resolve("localhost", 1, &a), TGG_NET_OK);
    CHECK(a.family == TGG_NET_IPV4 || a.family == TGG_NET_IPV6);

    EQ(tgg_net_resolve("1.2.3.4:99999", 0, &a), TGG_NET_ERR_ARG);
    EQ(tgg_net_resolve("1.2.3.4:x", 0, &a), TGG_NET_ERR_ARG);
    EQ(tgg_net_resolve(":51000", 0, &a), TGG_NET_ERR_ARG);
    EQ(tgg_net_resolve("[::1", 0, &a), TGG_NET_ERR_ARG);

    tgg_net_addr b;
    tgg_net_resolve("127.0.0.1:5", 0, &a);
    tgg_net_resolve("127.0.0.1:5", 0, &b);
    CHECK(tgg_net_addr_equal(&a, &b));
    b.port = 6;
    CHECK(!tgg_net_addr_equal(&a, &b));

    char small[8];
    tgg_net_resolve("192.168.100.200:51000", 0, &a);
    EQ(tgg_net_addr_format(&a, small, sizeof small), 21);
    EQ(strlen(small), 7);
}

/* A datagram to "host:port" */
static int send_to(tgg_socket* sock, const char* host_port, const void* data, size_t len)
{
    tgg_net_addr to;
    const int err = tgg_net_resolve(host_port, 0, &to);
    return err != TGG_NET_OK ? err : tgg_net_send(sock, &to, data, len);
}

static void datagrams(void)
{
    tgg_socket* a = NULL;
    tgg_socket* b = NULL;
    EQ(tgg_net_open_(&self, 0, &a), TGG_NET_OK);
    EQ(tgg_net_open_(&self, 0, &b), TGG_NET_OK);
    const int port_a = tgg_net_local_port(a), port_b = tgg_net_local_port(b);
    CHECK(port_a > 0 && port_b > 0 && port_a != port_b);

    char buf[256], to_b[32];
    tgg_net_addr from;
    EQ(tgg_net_recv(b, buf, sizeof buf, &from), TGG_NET_EMPTY);
    EQ(tgg_net_wait(b, 0), 0);

    snprintf(to_b, sizeof to_b, "127.0.0.1:%d", port_b);
    EQ(send_to(a, to_b, "hello", 5), TGG_NET_OK);
    EQ(tgg_net_wait(b, 2000), 1);
    EQ(tgg_net_recv(b, buf, sizeof buf, &from), 5);
    CHECK(memcmp(buf, "hello", 5) == 0);
    EQ(from.family, TGG_NET_IPV4);
    EQ(from.port, port_a);
    EQ(from.ip[0], 127);
    EQ(tgg_net_recv(b, buf, sizeof buf, &from), TGG_NET_EMPTY);

    /* Back to the sender, by its address; an empty datagram is one too */
    EQ(tgg_net_send(b, &from, "", 0), TGG_NET_OK);
    EQ(tgg_net_wait(a, 2000), 1);
    EQ(tgg_net_recv(a, buf, sizeof buf, NULL), 0);

    /* Too big for the buffer: dropped, the next one still comes */
    char big[200];
    memset(big, 'x', sizeof big);
    EQ(send_to(a, to_b, big, sizeof big), TGG_NET_OK);
    EQ(send_to(a, to_b, "after", 5), TGG_NET_OK);
    EQ(tgg_net_wait(b, 2000), 1);
    EQ(tgg_net_recv(b, buf, 10, &from), TGG_NET_ERR_TOO_BIG);
    EQ(tgg_net_wait(b, 2000), 1);
    EQ(tgg_net_recv(b, buf, sizeof buf, &from), 5);
    EQ(tgg_net_send(a, &from, big, TGG_NET_MAX_DATAGRAM + 1), TGG_NET_ERR_TOO_BIG);

    /* IPv6 loopback, where this system has it */
    char to_b6[48];
    snprintf(to_b6, sizeof to_b6, "[::1]:%d", port_b);
    const int sent6 = send_to(a, to_b6, "six", 3);
    if (sent6 == TGG_NET_OK && tgg_net_wait(b, 500) == 1) {
        EQ(tgg_net_recv(b, buf, sizeof buf, &from), 3);
        EQ(from.family, TGG_NET_IPV6);
    } else {
        printf("net test: no IPv6 loopback here (%s)\n", tgg_net_error(sent6));
    }

    /* The port b has */
    tgg_socket* c = NULL;
    EQ(tgg_net_open_(&self, port_b, &c), TGG_NET_ERR_PORT);
    CHECK(c == NULL);
    EQ(tgg_net_open_(&self, 70000, &c), TGG_NET_ERR_ARG);

    /* Sixteen a mod, then no more until one closes */
    tgg_socket* more[TGG_NET_MAX_SOCKETS];
    for (int i = 0; i < TGG_NET_MAX_SOCKETS - 2; i++) {
        EQ(tgg_net_open_(&self, 0, &more[i]), TGG_NET_OK);
    }
    EQ(tgg_net_open_(&self, 0, &c), TGG_NET_ERR_TOO_MANY);
    tgg_net_close(more[0]);
    EQ(tgg_net_open_(&self, 0, &more[0]), TGG_NET_OK);
    EQ(tgg_net_send(more[0], &from, "x", 1), TGG_NET_OK);

    /* Simulation code is refused */
    host_in_logic_frame = 1;
    EQ(tgg_net_send(a, &from, "x", 1), TGG_NET_ERR_SIMULATION);
    EQ(tgg_net_recv(b, buf, sizeof buf, &from), TGG_NET_ERR_SIMULATION);
    EQ(tgg_net_time_ms(), 0);
    EQ(tgg_net_open_(&self, 0, &c), TGG_NET_ERR_SIMULATION);
    host_in_logic_frame = 0;
    CHECK(tgg_net_time_ms() > 0);

    /* The port closes them all at exit; a closed one is refused, not used */
    host_net_close_all();
    EQ(tgg_net_send(a, &from, "x", 1), TGG_NET_ERR_ARG);
    EQ(tgg_net_recv(b, buf, sizeof buf, &from), TGG_NET_ERR_ARG);
    tgg_net_close(a);
    tgg_net_close(NULL);
    EQ(tgg_net_open_(&self, port_b, &c), TGG_NET_OK);
    tgg_net_close(c);
}

static void this_machine(void)
{
    tgg_net_interface list[64];
    const int n = tgg_net_interfaces(list, 64);
    CHECK(n >= 1);
    int loopback = 0;
    for (int i = 0; i < n && i < 64; i++) {
        char text[TGG_NET_ADDR_TEXT];
        tgg_net_addr_format(&list[i].addr, text, sizeof text);
        printf("net test: %s %s/%d%s\n", list[i].name, text, list[i].prefix,
               list[i].flags & TGG_NET_IF_LOOPBACK ? " (loopback)" : "");
        loopback |= (list[i].flags & TGG_NET_IF_LOOPBACK) != 0;
        CHECK(list[i].addr.port == 0);
        CHECK(list[i].prefix >= 0 && list[i].prefix <= 128);
    }
    CHECK(loopback);
    EQ(tgg_net_interfaces(NULL, 0), n);
    CHECK(tgg_net_host_name() != NULL);
    printf("net test: this machine is \"%s\"\n", tgg_net_host_name());
}

/* A listener on loopback, with the system's own calls: tgg/net.h only
 * connects. Its port, or 0 when it couldn't listen. */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET test_sock;
#define test_close closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int test_sock;
#define test_close close
#endif

static test_sock listener = (test_sock) -1;

static int listen_loopback(void)
{
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof a;
    if (bind(listener, (struct sockaddr*) &a, sizeof a) != 0 || listen(listener, 1) != 0 ||
        getsockname(listener, (struct sockaddr*) &a, &len) != 0)
    {
        return 0;
    }
    return ntohs(a.sin_port);
}

/* Calls `call` until it answers other than 0, for up to two seconds */
#define WITHIN_2S(call, out)                                                          \
    do {                                                                              \
        const double until_ = tgg_net_time_ms() + 2000;                               \
        while (((out) = (call)) == 0 && tgg_net_time_ms() < until_) {                 \
        }                                                                             \
    } while (0)

/* The first thing tgg_net_read answers but EMPTY, within two seconds */
static int read_within(tgg_socket* c, char* buf, size_t cap)
{
    const double until = tgg_net_time_ms() + 2000;
    int n;
    while ((n = tgg_net_read(c, buf, cap)) == TGG_NET_EMPTY && tgg_net_time_ms() < until) {
    }
    return n;
}

static void connections(void)
{
    const int port = listen_loopback();
    CHECK(port != 0);
    tgg_net_addr to;
    EQ(tgg_net_resolve("127.0.0.1", port, &to), TGG_NET_OK);

    tgg_socket* c = NULL;
    EQ(tgg_net_connect_(&self, &to, &c), TGG_NET_OK);
    int up;
    WITHIN_2S(tgg_net_connected(c), up);
    EQ(up, 1);
    test_sock peer = accept(listener, NULL, NULL);
    CHECK(peer != (test_sock) -1);

    /* Both ways, and not on a UDP call */
    EQ(tgg_net_write(c, "hello", 5), 5);
    char buf[16] = {0};
    int got = 0;
    for (int tries = 0; tries < 200 && got < 5; tries++) {
        const int n = recv(peer, buf + got, (int) sizeof buf - 1 - got, 0);
        got += n > 0 ? n : 0;
    }
    EQ(got, 5);
    CHECK(memcmp(buf, "hello", 5) == 0);
    EQ(tgg_net_read(c, buf, sizeof buf), TGG_NET_EMPTY);
    send(peer, "back", 4, 0);
    memset(buf, 0, sizeof buf);
    EQ(read_within(c, buf, sizeof buf), 4);
    CHECK(memcmp(buf, "back", 4) == 0);
    EQ(tgg_net_send(c, &to, "x", 1), TGG_NET_ERR_ARG);

    /* The other end closes */
    test_close(peer);
    EQ(read_within(c, buf, sizeof buf), TGG_NET_CLOSED);
    tgg_net_close(c);

    /* Nobody listening */
    test_close(listener);
    EQ(tgg_net_connect_(&self, &to, &c), TGG_NET_OK);
    WITHIN_2S(tgg_net_connected(c), up);
    EQ(up, TGG_NET_ERR_REFUSED);
    tgg_net_close(c);

    /* Refused in simulation code */
    host_in_logic_frame = 1;
    EQ(tgg_net_connect_(&self, &to, &c), TGG_NET_ERR_SIMULATION);
    host_in_logic_frame = 0;
#ifndef _WIN32
    /* POSIX sockets carry FD_CLOEXEC so child processes do not inherit them */
    {
        int probe = dup(0);
        CHECK(probe >= 0);
        if (probe >= 0) {
            close(probe);
            tgg_socket* u = NULL;
            EQ(tgg_net_open_(&self, 0, &u), TGG_NET_OK);
            const int flags = fcntl(probe, F_GETFD);
            CHECK(flags >= 0 && (flags & FD_CLOEXEC) != 0);
            tgg_net_close(u);
        }
        probe = dup(0);
        CHECK(probe >= 0);
        if (probe >= 0) {
            close(probe);
            tgg_socket* t = NULL;
            EQ(tgg_net_connect_(&self, &to, &t), TGG_NET_OK);
            const int flags = fcntl(probe, F_GETFD);
            CHECK(flags >= 0 && (flags & FD_CLOEXEC) != 0);
            tgg_net_close(t);
        }
    }
#endif
}

static void for_tls(void)
{
    unsigned char a[32] = {0}, b[32] = {0}, zero[32] = {0};
    EQ(tgg_net_random(a, sizeof a), TGG_NET_OK);
    EQ(tgg_net_random(b, sizeof b), TGG_NET_OK);
    CHECK(memcmp(a, b, sizeof a) != 0 && memcmp(a, zero, sizeof a) != 0);

    const tgg_net_cert* roots = NULL;
    const int n = tgg_net_trust_roots(&roots);
    printf("net test: %d root certificates\n", n);
    CHECK(n > 0);
    for (int i = 0; i < n; i++) {
        /* DER: a SEQUENCE, long form length */
        CHECK(roots[i].len > 100 && roots[i].der[0] == 0x30);
    }
}

int main(void)
{
    tgg_net_set_hooks(&host_in_logic_frame, tgg_mods_of, tgg_mods_id);
    addresses();
    datagrams();
    this_machine();
    connections();
    for_tls();
    if (failures != 0) {
        fprintf(stderr, "net test: %d failures\n", failures);
        return 1;
    }
    printf("net test: OK\n");
    return 0;
}
