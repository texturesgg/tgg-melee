/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg/net.h (host/net.c) on this system: datagrams over loopback, addresses
 * read and written, a datagram too big for its buffer, a port in use, the
 * per-mod socket limit, the refusal in simulation code, this machine's
 * addresses, and the sockets the port closes at exit. Each system's sockets
 * differ in these places (Winsock above all), so it runs on each.
 */
#include <stdio.h>
#include <string.h>

#include "host.h"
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
    EQ(tgg_net_send_to(a, to_b, "hello", 5), TGG_NET_OK);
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
    EQ(tgg_net_send_to(a, to_b, big, sizeof big), TGG_NET_OK);
    EQ(tgg_net_send_to(a, to_b, "after", 5), TGG_NET_OK);
    EQ(tgg_net_wait(b, 2000), 1);
    EQ(tgg_net_recv(b, buf, 10, &from), TGG_NET_ERR_TOO_BIG);
    EQ(tgg_net_wait(b, 2000), 1);
    EQ(tgg_net_recv(b, buf, sizeof buf, &from), 5);
    EQ(tgg_net_send(a, &from, big, TGG_NET_MAX_DATAGRAM + 1), TGG_NET_ERR_TOO_BIG);

    /* IPv6 loopback, where this system has it */
    char to_b6[48];
    snprintf(to_b6, sizeof to_b6, "[::1]:%d", port_b);
    const int sent6 = tgg_net_send_to(a, to_b6, "six", 3);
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

int main(void)
{
    addresses();
    datagrams();
    this_machine();
    if (failures != 0) {
        fprintf(stderr, "net test: %d failures\n", failures);
        return 1;
    }
    printf("net test: OK\n");
    return 0;
}
