/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Networking for mods (tgg/net.h): UDP sockets, name lookup and this
 * machine's addresses, over BSD sockets on Linux and macOS and Winsock on
 * Windows (started once, at the first call). The port keeps every socket a
 * mod opens, counts them per mod, and closes them all when the game exits
 * (host_net_close_all).
 *
 * A socket is IPv6 with IPv4 mapped in (one socket for both families) where
 * the system has IPv6, else IPv4. Mods see IPv4 senders as IPv4 addresses
 * either way.
 */
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <mstcpip.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#else
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#endif

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "tgg_mods.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/net.h"

#ifdef _WIN32
typedef SOCKET sock_t;
#define BAD_SOCK INVALID_SOCKET
#define close_sock closesocket
#define last_error() WSAGetLastError()
#define E_AGAIN WSAEWOULDBLOCK
#define E_MSGSIZE WSAEMSGSIZE
#define E_NOBUFS WSAENOBUFS
#define E_ADDRINUSE WSAEADDRINUSE
#define E_ACCES WSAEACCES
#define E_NETUNREACH WSAENETUNREACH
#define E_HOSTUNREACH WSAEHOSTUNREACH
#define E_ADDRNOTAVAIL WSAEADDRNOTAVAIL
#define E_AFNOSUPPORT WSAEAFNOSUPPORT
#define E_CONNRESET WSAECONNRESET
#define E_INTR WSAEINTR
#else
typedef int sock_t;
#define BAD_SOCK (-1)
#define close_sock close
#define last_error() errno
#define E_AGAIN EAGAIN
#define E_MSGSIZE EMSGSIZE
#define E_NOBUFS ENOBUFS
#define E_ADDRINUSE EADDRINUSE
#define E_ACCES EACCES
#define E_NETUNREACH ENETUNREACH
#define E_HOSTUNREACH EHOSTUNREACH
#define E_ADDRNOTAVAIL EADDRNOTAVAIL
#define E_AFNOSUPPORT EAFNOSUPPORT
#define E_CONNRESET ECONNRESET
#define E_INTR EINTR
#endif

struct tgg_socket {
    struct tgg_socket* next;
    sock_t fd;
    int mod;    /* the mod that opened it (tgg_mods_of), -1 if unknown */
    int family; /* AF_INET6 (IPv4 mapped in) or AF_INET */
    int stream; /* a TCP connection (tgg_net_connect), not a UDP socket */
    int up;     /* a connection: it was made */
};

static tgg_socket* g_sockets;
/* Every datagram arrives here first, so one too long for the mod's buffer
 * is dropped the same way on every system */
static unsigned char g_rx[65536];

/* ---- Startup, the simulation guard, and the log ---------------------------- */

static int started(void)
{
#ifdef _WIN32
    static int state; /* 0 not yet, 1 started, -1 failed */
    if (state == 0) {
        WSADATA wsa;
        const int err = WSAStartup(MAKEWORD(2, 2), &wsa);
        state = err == 0 ? 1 : -1;
        if (err != 0) {
            fprintf(stderr, "net: Winsock didn't start (error %d)\n", err);
        }
    }
    return state > 0;
#else
    return 1;
#endif
}

static const char* mod_name(int mod)
{
    const char* id = mod >= 0 ? tgg_mods_id(mod) : NULL;
    return id != NULL ? id : "a mod";
}

/* Simulation code is refused, and the log says why once */
static int in_simulation(int mod)
{
    static int warned;
    if (!host_in_logic_frame) {
        return 0;
    }
    if (!warned) {
        warned = 1;
        fprintf(stderr,
                "net: %s used tgg/net.h in simulation code, which isn't allowed "
                "(see https://textures.gg/docs/mods/latest/native/networking)\n",
                mod_name(mod));
    }
    return 1;
}

static const char* system_words(int err, char* buf, size_t size)
{
#ifdef _WIN32
    const DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                   NULL, (DWORD) err, 0, buf, (DWORD) size, NULL);
    while (n > 0 && strlen(buf) > 0 &&
           (buf[strlen(buf) - 1] == '\n' || buf[strlen(buf) - 1] == '\r' ||
            buf[strlen(buf) - 1] == '.'))
    {
        buf[strlen(buf) - 1] = '\0';
    }
    if (n == 0) {
        snprintf(buf, size, "error %d", err);
    }
#else
    snprintf(buf, size, "%s", strerror(err));
#endif
    return buf;
}

/* A system error no code names: logged the first time each one comes, by
 * what was being done */
static int system_error(int mod, const char* doing, int err)
{
    static int seen[16];
    static int n_seen;
    for (int i = 0; i < n_seen; i++) {
        if (seen[i] == err) {
            return TGG_NET_ERR_SYSTEM;
        }
    }
    if (n_seen < (int) (sizeof seen / sizeof *seen)) {
        seen[n_seen++] = err;
    }
    char words[256];
    fprintf(stderr, "net: %s: %s: %s\n", mod_name(mod), doing, system_words(err, words, sizeof words));
    return TGG_NET_ERR_SYSTEM;
}

static int valid(const tgg_socket* sock)
{
    for (const tgg_socket* s = g_sockets; s != NULL && sock != NULL; s = s->next) {
        if (s == sock) {
            return 1;
        }
    }
    return 0;
}

/* ---- Addresses --------------------------------------------------------------- */

static const unsigned char v4_mapped[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF };

/* A system address as the API has it; 0 for a family it doesn't know */
static int from_sockaddr(const struct sockaddr* sa, tgg_net_addr* out)
{
    memset(out, 0, sizeof *out);
    if (sa->sa_family == AF_INET) {
        const struct sockaddr_in* in = (const struct sockaddr_in*) sa;
        out->family = TGG_NET_IPV4;
        out->port = ntohs(in->sin_port);
        memcpy(out->ip, &in->sin_addr, 4);
        return 1;
    }
    if (sa->sa_family == AF_INET6) {
        const struct sockaddr_in6* in6 = (const struct sockaddr_in6*) sa;
        out->port = ntohs(in6->sin6_port);
        if (memcmp(&in6->sin6_addr, v4_mapped, sizeof v4_mapped) == 0) {
            out->family = TGG_NET_IPV4;
            memcpy(out->ip, (const unsigned char*) &in6->sin6_addr + 12, 4);
        } else {
            out->family = TGG_NET_IPV6;
            memcpy(out->ip, &in6->sin6_addr, 16);
            out->scope = in6->sin6_scope_id;
        }
        return 1;
    }
    return 0;
}

/* An API address for a socket of `family`; its length, or 0 when the socket
 * can't reach that family */
static socklen_t to_sockaddr(const tgg_net_addr* a, int family, struct sockaddr_storage* out)
{
    memset(out, 0, sizeof *out);
    if (family == AF_INET6) {
        struct sockaddr_in6* in6 = (struct sockaddr_in6*) out;
        in6->sin6_family = AF_INET6;
        in6->sin6_port = htons(a->port);
        if (a->family == TGG_NET_IPV4) {
            memcpy(&in6->sin6_addr, v4_mapped, sizeof v4_mapped);
            memcpy((unsigned char*) &in6->sin6_addr + 12, a->ip, 4);
        } else if (a->family == TGG_NET_IPV6) {
            memcpy(&in6->sin6_addr, a->ip, 16);
            in6->sin6_scope_id = a->scope;
        } else {
            return 0;
        }
        return sizeof *in6;
    }
    if (a->family != TGG_NET_IPV4) {
        return 0;
    }
    struct sockaddr_in* in = (struct sockaddr_in*) out;
    in->sin_family = AF_INET;
    in->sin_port = htons(a->port);
    memcpy(&in->sin_addr, a->ip, 4);
    return sizeof *in;
}

int tgg_net_addr_equal(const tgg_net_addr* a, const tgg_net_addr* b)
{
    if (a == NULL || b == NULL || a->family != b->family || a->port != b->port) {
        return 0;
    }
    if (a->family == TGG_NET_IPV4) {
        return memcmp(a->ip, b->ip, 4) == 0;
    }
    return memcmp(a->ip, b->ip, 16) == 0 && a->scope == b->scope;
}

int tgg_net_addr_format(const tgg_net_addr* addr, char* buf, size_t size)
{
    char ip[INET6_ADDRSTRLEN + 16] = "";
    if (addr != NULL && addr->family == TGG_NET_IPV4) {
        snprintf(ip, sizeof ip, "%u.%u.%u.%u", addr->ip[0], addr->ip[1], addr->ip[2],
                 addr->ip[3]);
    } else if (addr != NULL && addr->family == TGG_NET_IPV6) {
        /* inet_ntop is the system's: Winsock has it from Vista on */
        if (inet_ntop(AF_INET6, (void*) addr->ip, ip, INET6_ADDRSTRLEN) == NULL) {
            ip[0] = '\0';
        } else if (addr->scope != 0) {
            const size_t used = strlen(ip);
            snprintf(ip + used, sizeof ip - used, "%%%u", (unsigned) addr->scope);
        }
    }
    int n;
    if (addr == NULL || addr->family == 0 || ip[0] == '\0') {
        n = snprintf(buf, size, "%s", "");
    } else if (addr->port == 0) {
        n = snprintf(buf, size, "%s", ip);
    } else if (addr->family == TGG_NET_IPV6) {
        n = snprintf(buf, size, "[%s]:%u", ip, (unsigned) addr->port);
    } else {
        n = snprintf(buf, size, "%s:%u", ip, (unsigned) addr->port);
    }
    return n;
}

/* Splits "host", "host:port", "[v6]:port" or a bare IPv6 address; the port
 * is -1 when there's none */
static int split_host(const char* text, char* host, size_t size, long* port)
{
    const char* end;
    const char* port_text = NULL;
    *port = -1;
    if (text[0] == '[') {
        const char* close = strchr(text, ']');
        if (close == NULL || (close[1] != '\0' && close[1] != ':')) {
            return 0;
        }
        text++;
        end = close;
        port_text = close[1] == ':' ? close + 2 : NULL;
    } else {
        const char* colon = strchr(text, ':');
        if (colon != NULL && strchr(colon + 1, ':') == NULL) {
            end = colon;
            port_text = colon + 1;
        } else {
            end = text + strlen(text); /* no port, or an IPv6 address */
        }
    }
    const size_t len = (size_t) (end - text);
    if (len == 0 || len >= size) {
        return 0;
    }
    memcpy(host, text, len);
    host[len] = '\0';
    if (port_text != NULL) {
        char* stop = NULL;
        if (port_text[0] < '0' || port_text[0] > '9') {
            return 0;
        }
        *port = strtol(port_text, &stop, 10);
        if (*stop != '\0' || *port > 65535) {
            return 0;
        }
    }
    return 1;
}

static int resolve(const char* text, int default_port, tgg_net_addr* out)
{
    char host[256];
    long port;
    if (text == NULL || out == NULL || default_port < 0 || default_port > 65535 ||
        !split_host(text, host, sizeof host, &port))
    {
        return TGG_NET_ERR_ARG;
    }
    if (!started()) {
        return TGG_NET_ERR_SYSTEM;
    }
    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_flags = AI_NUMERICHOST;
    struct addrinfo* found = NULL;
    if (getaddrinfo(host, NULL, &hints, &found) != 0) {
        hints.ai_flags = 0;
        found = NULL;
        if (getaddrinfo(host, NULL, &hints, &found) != 0) {
            return TGG_NET_ERR_NOT_FOUND;
        }
    }
    const struct addrinfo* pick = NULL;
    for (const struct addrinfo* a = found; a != NULL; a = a->ai_next) {
        if (a->ai_family == AF_INET) {
            pick = a;
            break;
        }
        if (pick == NULL && a->ai_family == AF_INET6) {
            pick = a;
        }
    }
    const int ok = pick != NULL && from_sockaddr(pick->ai_addr, out);
    freeaddrinfo(found);
    if (!ok) {
        return TGG_NET_ERR_NOT_FOUND;
    }
    out->port = (uint16_t) (port >= 0 ? port : default_port);
    return TGG_NET_OK;
}

int tgg_net_resolve(const char* host, int default_port, tgg_net_addr* out)
{
    if (out != NULL) {
        memset(out, 0, sizeof *out);
    }
    if (in_simulation(-1)) {
        return TGG_NET_ERR_SIMULATION;
    }
    return resolve(host, default_port, out);
}

/* ---- Sockets ------------------------------------------------------------------ */

static int set_nonblocking(sock_t fd)
{
#ifdef _WIN32
    u_long on = 1;
    if (ioctlsocket(fd, FIONBIO, &on) != 0) {
        return 0;
    }
    /* A datagram to a port nobody listens on brings back an ICMP message,
     * which Winsock otherwise reports on the next receive as a reset, as if
     * it were the connection a UDP socket doesn't have */
    BOOL off = FALSE;
    DWORD unused = 0;
    WSAIoctl(fd, SIO_UDP_CONNRESET, &off, sizeof off, NULL, 0, &unused, NULL, NULL);
    return 1;
#else
    const int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

static sock_t open_socket(int family, int type, int proto)
{
#ifdef _WIN32
    return socket(family, type, proto);
#else
#ifdef SOCK_CLOEXEC
    {
        sock_t fd = socket(family, type | SOCK_CLOEXEC, proto);
        if (fd != BAD_SOCK) {
            return fd;
        }
        if (errno != EINVAL && errno != EPROTOTYPE) {
            return BAD_SOCK;
        }
    }
#endif
    sock_t fd = socket(family, type, proto);
    if (fd != BAD_SOCK) {
        const int flags = fcntl(fd, F_GETFD);
        if (flags < 0 || fcntl(fd, F_SETFD, flags | FD_CLOEXEC) != 0) {
            const int err = errno;
            close_sock(fd);
            errno = err;
            return BAD_SOCK;
        }
    }
    return fd;
#endif
}

/* A socket bound to `port` on every address: IPv6 with IPv4 mapped in, or
 * IPv4 alone where the system has no IPv6 */
static int open_bound(int port, sock_t* fd_out, int* family_out, int* err_out)
{
    sock_t fd = open_socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (fd != BAD_SOCK) {
        int off = 0;
        if (setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, (const char*) &off, sizeof off) != 0) {
            close_sock(fd);
            fd = BAD_SOCK;
        }
    }
    if (fd != BAD_SOCK) {
        struct sockaddr_in6 any;
        memset(&any, 0, sizeof any);
        any.sin6_family = AF_INET6;
        any.sin6_port = htons((uint16_t) port); /* the address all zeros: any */
        if (bind(fd, (const struct sockaddr*) &any, sizeof any) == 0) {
            *fd_out = fd;
            *family_out = AF_INET6;
            return 1;
        }
        *err_out = last_error();
        close_sock(fd);
        if (*err_out != E_AFNOSUPPORT && *err_out != E_ADDRNOTAVAIL) {
            return 0;
        }
    }
    fd = open_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd == BAD_SOCK) {
        *err_out = last_error();
        return 0;
    }
    struct sockaddr_in any;
    memset(&any, 0, sizeof any);
    any.sin_family = AF_INET;
    any.sin_port = htons((uint16_t) port);
    any.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (const struct sockaddr*) &any, sizeof any) != 0) {
        *err_out = last_error();
        close_sock(fd);
        return 0;
    }
    *fd_out = fd;
    *family_out = AF_INET;
    return 1;
}

int tgg_net_open_(const void* self, int port, tgg_socket** out)
{
    const int mod = tgg_mods_of(self);
    if (out != NULL) {
        *out = NULL;
    }
    if (in_simulation(mod)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (out == NULL || port < 0 || port > 65535) {
        return TGG_NET_ERR_ARG;
    }
    int open = 0;
    for (const tgg_socket* s = g_sockets; s != NULL; s = s->next) {
        open += s->mod == mod;
    }
    if (open >= TGG_NET_MAX_SOCKETS) {
        fprintf(stderr, "net: %s already has %d sockets open, the most a mod can have\n",
                mod_name(mod), TGG_NET_MAX_SOCKETS);
        return TGG_NET_ERR_TOO_MANY;
    }
    if (!started()) {
        return TGG_NET_ERR_SYSTEM;
    }
    sock_t fd = BAD_SOCK;
    int family = 0, err = 0;
    if (!open_bound(port, &fd, &family, &err)) {
        if (err == E_ADDRINUSE || err == E_ACCES) {
            return TGG_NET_ERR_PORT;
        }
        return system_error(mod, "opening a socket", err);
    }
    if (!set_nonblocking(fd)) {
        err = last_error();
        close_sock(fd);
        return system_error(mod, "making a socket non-blocking", err);
    }
    tgg_socket* s = calloc(1, sizeof *s);
    if (s == NULL) {
        close_sock(fd);
        return TGG_NET_ERR_SYSTEM;
    }
    s->fd = fd;
    s->mod = mod;
    s->family = family;
    s->next = g_sockets;
    g_sockets = s;
    *out = s;
    return TGG_NET_OK;
}

static void unlink_socket(tgg_socket* sock)
{
    for (tgg_socket** p = &g_sockets; *p != NULL; p = &(*p)->next) {
        if (*p == sock) {
            *p = sock->next;
            close_sock(sock->fd);
            free(sock);
            return;
        }
    }
}

void tgg_net_close(tgg_socket* sock)
{
    if (sock == NULL || !valid(sock)) {
        return;
    }
    /* Closing takes nothing from the network, so simulation code may too */
    unlink_socket(sock);
}

void host_net_close_all(void)
{
    while (g_sockets != NULL) {
        unlink_socket(g_sockets);
    }
}

int tgg_net_local_port(const tgg_socket* sock)
{
    if (!valid(sock)) {
        return TGG_NET_ERR_ARG;
    }
    if (in_simulation(sock->mod)) {
        return TGG_NET_ERR_SIMULATION;
    }
    struct sockaddr_storage local;
    socklen_t len = sizeof local;
    tgg_net_addr a;
    if (getsockname(sock->fd, (struct sockaddr*) &local, &len) != 0 ||
        !from_sockaddr((const struct sockaddr*) &local, &a))
    {
        return system_error(sock->mod, "reading a socket's port", last_error());
    }
    return a.port;
}

int tgg_net_send(tgg_socket* sock, const tgg_net_addr* to, const void* data, size_t len)
{
    if (!valid(sock) || sock->stream) {
        return TGG_NET_ERR_ARG;
    }
    if (in_simulation(sock->mod)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (to == NULL || (data == NULL && len != 0)) {
        return TGG_NET_ERR_ARG;
    }
    if (len > TGG_NET_MAX_DATAGRAM) {
        return TGG_NET_ERR_TOO_BIG;
    }
    if (to->family != TGG_NET_IPV4 && to->family != TGG_NET_IPV6) {
        return TGG_NET_ERR_ARG;
    }
    struct sockaddr_storage sa;
    const socklen_t sa_len = to_sockaddr(to, sock->family, &sa);
    if (sa_len == 0) {
        return TGG_NET_ERR_UNREACHABLE;
    }
#ifdef _WIN32
    int sent;
    do {
        sent = sendto(sock->fd, (const char*) data, (int) len, 0,
                      (const struct sockaddr*) &sa, sa_len);
    } while (sent < 0 && last_error() == E_INTR);
#else
    ssize_t sent;
    do {
        sent = sendto(sock->fd, data, len, 0, (const struct sockaddr*) &sa, sa_len);
    } while (sent < 0 && errno == EINTR);
#endif
    if (sent >= 0) {
        return TGG_NET_OK;
    }
    const int err = last_error();
    if (err == E_AGAIN || err == E_NOBUFS) {
        return TGG_NET_ERR_FULL;
    }
    if (err == E_MSGSIZE) {
        return TGG_NET_ERR_TOO_BIG;
    }
    if (err == E_NETUNREACH || err == E_HOSTUNREACH || err == E_ADDRNOTAVAIL ||
        err == E_AFNOSUPPORT)
    {
        return TGG_NET_ERR_UNREACHABLE;
    }
    return system_error(sock->mod, "sending", err);
}

int tgg_net_recv(tgg_socket* sock, void* buf, size_t cap, tgg_net_addr* from)
{
    if (!valid(sock) || sock->stream) {
        return TGG_NET_ERR_ARG;
    }
    if (in_simulation(sock->mod)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (buf == NULL && cap != 0) {
        return TGG_NET_ERR_ARG;
    }
    for (;;) {
        struct sockaddr_storage sa;
        socklen_t sa_len = sizeof sa;
#ifdef _WIN32
        const int n = recvfrom(sock->fd, (char*) g_rx, (int) sizeof g_rx, 0,
                               (struct sockaddr*) &sa, &sa_len);
#else
        const ssize_t n =
            recvfrom(sock->fd, g_rx, sizeof g_rx, 0, (struct sockaddr*) &sa, &sa_len);
#endif
        if (n < 0) {
            const int err = last_error();
            if (err == E_AGAIN) {
                return TGG_NET_EMPTY;
            }
            if (err == E_CONNRESET || err == E_INTR) {
                continue; /* what an earlier send's ICMP message left, not a datagram */
            }
            return system_error(sock->mod, "receiving", err);
        }
        tgg_net_addr sender;
        if (!from_sockaddr((const struct sockaddr*) &sa, &sender)) {
            continue;
        }
        if (from != NULL) {
            *from = sender;
        }
        if ((size_t) n > cap) {
            return TGG_NET_ERR_TOO_BIG;
        }
        if (n > 0) {
            memcpy(buf, g_rx, (size_t) n);
        }
        return (int) n;
    }
}

int tgg_net_wait(tgg_socket* sock, int timeout_ms)
{
    if (!valid(sock)) {
        return TGG_NET_ERR_ARG;
    }
    if (in_simulation(sock->mod)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (timeout_ms < 0) {
        timeout_ms = 0;
    }
#ifdef _WIN32
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(sock->fd, &readable);
    struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
    const int n = select(0, &readable, NULL, NULL, &tv);
#else
    struct pollfd p = { .fd = sock->fd, .events = POLLIN };
    int n;
    do {
        n = poll(&p, 1, timeout_ms);
    } while (n < 0 && errno == EINTR);
#endif
    if (n < 0) {
        return system_error(sock->mod, "waiting for a datagram", last_error());
    }
    return n > 0;
}

/* ---- This machine ------------------------------------------------------------- */

#ifndef _WIN32
static int prefix_of(const struct sockaddr* mask, int addr_family)
{
    const unsigned char* bytes;
    size_t n;
    if (mask == NULL) {
        return 0;
    }
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
    if (mask->sa_family != AF_UNSPEC && mask->sa_family != addr_family) {
        return 0;
    }
    if (addr_family == AF_INET6) {
        const size_t off = offsetof(struct sockaddr_in6, sin6_addr);
        if ((size_t) mask->sa_len <= off) {
            return 0;
        }
        bytes = (const unsigned char*) &((const struct sockaddr_in6*) mask)->sin6_addr;
        n = (size_t) mask->sa_len - off;
        if (n > 16) {
            n = 16;
        }
    } else if (addr_family == AF_INET) {
        const size_t off = offsetof(struct sockaddr_in, sin_addr);
        if ((size_t) mask->sa_len <= off) {
            return 0;
        }
        bytes = (const unsigned char*) &((const struct sockaddr_in*) mask)->sin_addr;
        n = (size_t) mask->sa_len - off;
        if (n > 4) {
            n = 4;
        }
    } else {
        return 0;
    }
#else
    if (addr_family == AF_INET6 && mask->sa_family == AF_INET6) {
        bytes = (const unsigned char*) &((const struct sockaddr_in6*) mask)->sin6_addr;
        n = 16;
    } else if (addr_family == AF_INET && mask->sa_family == AF_INET) {
        bytes = (const unsigned char*) &((const struct sockaddr_in*) mask)->sin_addr;
        n = 4;
    } else {
        return 0;
    }
#endif
    int bits = 0;
    for (size_t i = 0; i < n; i++) {
        for (int b = 7; b >= 0; b--) {
            if (((bytes[i] >> b) & 1) == 0) {
                return bits;
            }
            bits++;
        }
    }
    return bits;
}
#endif

int tgg_net_interfaces(tgg_net_interface* out, int max)
{
    if (in_simulation(-1)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (max < 0 || (out == NULL && max != 0)) {
        return TGG_NET_ERR_ARG;
    }
    if (!started()) {
        return TGG_NET_ERR_SYSTEM;
    }
    int count = 0;
#ifdef _WIN32
    ULONG size = 16384;
    IP_ADAPTER_ADDRESSES* list = NULL;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int tries = 0; tries < 3 && rc == ERROR_BUFFER_OVERFLOW; tries++) {
        free(list);
        list = malloc(size);
        if (list == NULL) {
            return TGG_NET_ERR_SYSTEM;
        }
        rc = GetAdaptersAddresses(AF_UNSPEC,
                                  GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                      GAA_FLAG_SKIP_DNS_SERVER,
                                  NULL, list, &size);
    }
    if (rc != NO_ERROR) {
        free(list);
        return system_error(-1, "listing this machine's addresses", (int) rc);
    }
    for (const IP_ADAPTER_ADDRESSES* a = list; a != NULL; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp) {
            continue;
        }
        for (const IP_ADAPTER_UNICAST_ADDRESS* u = a->FirstUnicastAddress; u != NULL;
             u = u->Next)
        {
            tgg_net_interface e;
            memset(&e, 0, sizeof e);
            if (!from_sockaddr(u->Address.lpSockaddr, &e.addr)) {
                continue;
            }
            e.addr.port = 0;
            if (WideCharToMultiByte(CP_UTF8, 0, a->FriendlyName, -1, e.name, sizeof e.name,
                                    NULL, NULL) <= 0)
            {
                snprintf(e.name, sizeof e.name, "%s", a->AdapterName);
            }
            e.prefix = u->OnLinkPrefixLength;
            e.flags = a->IfType == IF_TYPE_SOFTWARE_LOOPBACK ? TGG_NET_IF_LOOPBACK : 0;
            if (count < max) {
                out[count] = e;
            }
            count++;
        }
    }
    free(list);
#else
    struct ifaddrs* list = NULL;
    if (getifaddrs(&list) != 0) {
        return system_error(-1, "listing this machine's addresses", errno);
    }
    for (const struct ifaddrs* i = list; i != NULL; i = i->ifa_next) {
        if (i->ifa_addr == NULL || !(i->ifa_flags & IFF_UP)) {
            continue;
        }
        tgg_net_interface e;
        memset(&e, 0, sizeof e);
        if (!from_sockaddr(i->ifa_addr, &e.addr)) {
            continue;
        }
        e.addr.port = 0;
        snprintf(e.name, sizeof e.name, "%s", i->ifa_name != NULL ? i->ifa_name : "");
        e.prefix = prefix_of(i->ifa_netmask, i->ifa_addr->sa_family);
        e.flags = (i->ifa_flags & IFF_LOOPBACK) ? TGG_NET_IF_LOOPBACK : 0;
        if (count < max) {
            out[count] = e;
        }
        count++;
    }
    freeifaddrs(list);
#endif
    return count;
}

const char* tgg_net_host_name(void)
{
    static char name[256];
    if (in_simulation(-1) || !started()) {
        return "";
    }
    if (gethostname(name, sizeof name) != 0) {
        name[0] = '\0';
    }
    name[sizeof name - 1] = '\0';
    char* dot = strchr(name, '.');
    if (dot != NULL) {
        *dot = '\0';
    }
    return name;
}

double tgg_net_time_ms(void)
{
    if (in_simulation(-1)) {
        return 0;
    }
#ifdef _WIN32
    static LARGE_INTEGER freq;
    if (freq.QuadPart == 0) {
        QueryPerformanceFrequency(&freq);
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (double) now.QuadPart * 1000.0 / (double) freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double) ts.tv_sec * 1000.0 + (double) ts.tv_nsec / 1e6;
#endif
}

const char* tgg_net_error(int code)
{
    switch (code) {
    case TGG_NET_OK:
        return "no error";
    case TGG_NET_EMPTY:
        return "nothing waiting";
    case TGG_NET_ERR_ARG:
        return "not a usable socket, port or address";
    case TGG_NET_ERR_NOT_FOUND:
        return "no such host";
    case TGG_NET_ERR_PORT:
        return "the port is in use or not allowed";
    case TGG_NET_ERR_TOO_MANY:
        return "too many sockets open";
    case TGG_NET_ERR_SIMULATION:
        return "not allowed in simulation code";
    case TGG_NET_ERR_UNREACHABLE:
        return "no way to that address from this machine";
    case TGG_NET_ERR_TOO_BIG:
        return "the datagram is too big";
    case TGG_NET_ERR_FULL:
        return "the send queue is full";
    case TGG_NET_ERR_SYSTEM:
        return "the system refused (see the log)";
    case TGG_NET_CLOSED:
        return "the other end closed the connection";
    case TGG_NET_ERR_REFUSED:
        return "nobody took the connection, or it was cut";
    default:
        return "unknown error";
    }
}

/* ---- Connections (TCP) ---------------------------------------------------------- */

int tgg_net_connect_(const void* self, const tgg_net_addr* addr, tgg_socket** out)
{
    const int mod = tgg_mods_of(self);
    if (out != NULL) {
        *out = NULL;
    }
    if (in_simulation(mod)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (out == NULL || addr == NULL || addr->port == 0 ||
        (addr->family != TGG_NET_IPV4 && addr->family != TGG_NET_IPV6))
    {
        return TGG_NET_ERR_ARG;
    }
    int open = 0;
    for (const tgg_socket* s = g_sockets; s != NULL; s = s->next) {
        open += s->mod == mod;
    }
    if (open >= TGG_NET_MAX_SOCKETS) {
        fprintf(stderr, "net: %s already has %d sockets open, the most a mod can have\n",
                mod_name(mod), TGG_NET_MAX_SOCKETS);
        return TGG_NET_ERR_TOO_MANY;
    }
    if (!started()) {
        return TGG_NET_ERR_SYSTEM;
    }
    const int family = addr->family == TGG_NET_IPV6 ? AF_INET6 : AF_INET;
    sock_t fd = open_socket(family, SOCK_STREAM, IPPROTO_TCP);
    if (fd == BAD_SOCK) {
        const int err = last_error();
        if (err == E_AFNOSUPPORT) {
            return TGG_NET_ERR_UNREACHABLE;
        }
        return system_error(mod, "opening a connection", err);
    }
    if (!set_nonblocking(fd)) {
        const int err = last_error();
        close_sock(fd);
        return system_error(mod, "making a connection non-blocking", err);
    }
    /* Small writes go at once: a WebSocket message shouldn't wait for more */
    int on = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (const char*) &on, sizeof on);
#ifdef SO_NOSIGPIPE
    /* macOS: a write after the other end closed is an error, not a signal */
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    struct sockaddr_storage sa;
    const socklen_t sa_len = to_sockaddr(addr, family, &sa);
    if (connect(fd, (const struct sockaddr*) &sa, sa_len) != 0) {
        const int err = last_error();
#ifdef _WIN32
        const int pending = err == WSAEWOULDBLOCK;
#else
        const int pending = err == EINPROGRESS || err == EINTR;
#endif
        if (!pending) {
            close_sock(fd);
            if (err == E_NETUNREACH || err == E_HOSTUNREACH || err == E_ADDRNOTAVAIL) {
                return TGG_NET_ERR_UNREACHABLE;
            }
            return TGG_NET_ERR_REFUSED;
        }
    }
    tgg_socket* s = calloc(1, sizeof *s);
    if (s == NULL) {
        close_sock(fd);
        return TGG_NET_ERR_SYSTEM;
    }
    s->fd = fd;
    s->mod = mod;
    s->family = family;
    s->stream = 1;
    s->next = g_sockets;
    g_sockets = s;
    *out = s;
    return TGG_NET_OK;
}

int tgg_net_connected(tgg_socket* sock)
{
    if (!valid(sock) || !sock->stream) {
        return TGG_NET_ERR_ARG;
    }
    if (in_simulation(sock->mod)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (sock->up) {
        return 1;
    }
#ifdef _WIN32
    fd_set writable, failed;
    FD_ZERO(&writable);
    FD_ZERO(&failed);
    FD_SET(sock->fd, &writable);
    FD_SET(sock->fd, &failed);
    struct timeval none = {0, 0};
    const int n = select(0, NULL, &writable, &failed, &none);
    if (n < 0) {
        return system_error(sock->mod, "checking a connection", last_error());
    }
    if (n == 0) {
        return 0;
    }
    if (FD_ISSET(sock->fd, &failed)) {
        return TGG_NET_ERR_REFUSED;
    }
#else
    struct pollfd p = {.fd = sock->fd, .events = POLLOUT};
    const int n = poll(&p, 1, 0);
    if (n < 0) {
        return errno == EINTR ? 0 : system_error(sock->mod, "checking a connection", errno);
    }
    if (n == 0) {
        return 0;
    }
#endif
    int err = 0;
    socklen_t len = sizeof err;
    if (getsockopt(sock->fd, SOL_SOCKET, SO_ERROR, (char*) &err, &len) != 0 || err != 0) {
        return TGG_NET_ERR_REFUSED;
    }
    sock->up = 1;
    return 1;
}

int tgg_net_write(tgg_socket* sock, const void* data, size_t len)
{
    if (!valid(sock) || !sock->stream || (data == NULL && len != 0)) {
        return TGG_NET_ERR_ARG;
    }
    if (in_simulation(sock->mod)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (len > (size_t) 1 << 30) {
        len = (size_t) 1 << 30;
    }
#ifdef _WIN32
    const int sent = send(sock->fd, (const char*) data, (int) len, 0);
#elif defined(MSG_NOSIGNAL)
    const ssize_t sent = send(sock->fd, data, len, MSG_NOSIGNAL);
#else
    const ssize_t sent = send(sock->fd, data, len, 0);
#endif
    if (sent >= 0) {
        if (sent > 0) {
            sock->up = 1;
        }
        return (int) sent;
    }
    const int err = last_error();
#ifndef _WIN32
    if (err == ENOTCONN) {
        return TGG_NET_ERR_FULL; /* still connecting */
    }
#else
    if (err == WSAENOTCONN) {
        return TGG_NET_ERR_FULL;
    }
#endif
    if (err == E_AGAIN || err == E_NOBUFS || err == E_INTR) {
        return TGG_NET_ERR_FULL;
    }
    return TGG_NET_ERR_REFUSED;
}

int tgg_net_read(tgg_socket* sock, void* buf, size_t cap)
{
    if (!valid(sock) || !sock->stream || (buf == NULL && cap != 0)) {
        return TGG_NET_ERR_ARG;
    }
    if (in_simulation(sock->mod)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (cap > (size_t) 1 << 30) {
        cap = (size_t) 1 << 30;
    }
    if (cap == 0) {
        return TGG_NET_EMPTY;
    }
#ifdef _WIN32
    const int n = recv(sock->fd, (char*) buf, (int) cap, 0);
#else
    const ssize_t n = recv(sock->fd, buf, cap, 0);
#endif
    if (n > 0) {
        sock->up = 1;
        return (int) n;
    }
    if (n == 0) {
        return TGG_NET_CLOSED;
    }
    const int err = last_error();
#ifdef _WIN32
    if (err == WSAENOTCONN) {
        return TGG_NET_EMPTY;
    }
#else
    if (err == ENOTCONN) {
        return TGG_NET_EMPTY;
    }
#endif
    if (err == E_AGAIN || err == E_INTR) {
        return TGG_NET_EMPTY;
    }
    return TGG_NET_ERR_REFUSED;
}

/* ---- For TLS -------------------------------------------------------------------- */

int tgg_net_random(void* buf, size_t len)
{
    if (buf == NULL && len != 0) {
        return TGG_NET_ERR_ARG;
    }
    if (in_simulation(-1)) {
        return TGG_NET_ERR_SIMULATION;
    }
#ifdef _WIN32
    unsigned char* p = buf;
    while (len > 0) {
        const ULONG n = len > 0x10000000 ? 0x10000000 : (ULONG) len;
        if (BCryptGenRandom(NULL, p, n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
            return system_error(-1, "reading secure random bytes", (int) GetLastError());
        }
        p += n;
        len -= n;
    }
    return TGG_NET_OK;
#elif defined(__APPLE__)
    arc4random_buf(buf, len);
    return TGG_NET_OK;
#else
    static int fd = -1;
    if (fd < 0) {
        fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            return system_error(-1, "opening /dev/urandom", errno);
        }
    }
    unsigned char* p = buf;
    while (len > 0) {
        const ssize_t n = read(fd, p, len);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            return system_error(-1, "reading /dev/urandom", n < 0 ? errno : EIO);
        }
        p += n;
        len -= (size_t) n;
    }
    return TGG_NET_OK;
#endif
}

static tgg_net_cert* g_roots;
static int g_n_roots = -1; /* -1 not read yet */

static void add_root(const unsigned char* der, size_t len)
{
    static int cap;
    if (g_n_roots == cap) {
        const int grown = cap > 0 ? cap * 2 : 256;
        tgg_net_cert* list = realloc(g_roots, (size_t) grown * sizeof *list);
        if (list == NULL) {
            return;
        }
        g_roots = list;
        cap = grown;
    }
    unsigned char* copy = malloc(len);
    if (copy == NULL) {
        return;
    }
    memcpy(copy, der, len);
    g_roots[g_n_roots].der = copy;
    g_roots[g_n_roots].len = len;
    g_n_roots++;
}

#ifndef _WIN32
/* The DER inside each "-----BEGIN CERTIFICATE-----" block of a PEM bundle */
static void add_pem_roots(const char* text)
{
    static const char begin[] = "-----BEGIN CERTIFICATE-----";
    static const char end[] = "-----END CERTIFICATE-----";
    for (const char* at = strstr(text, begin); at != NULL; at = strstr(at, begin)) {
        at += sizeof begin - 1;
        const char* stop = strstr(at, end);
        if (stop == NULL) {
            return;
        }
        unsigned char* der = malloc((size_t) (stop - at));
        size_t n = 0;
        unsigned bits = 0;
        int have = 0, bad = der == NULL;
        for (const char* c = at; c < stop && !bad; c++) {
            int v;
            if (*c >= 'A' && *c <= 'Z') {
                v = *c - 'A';
            } else if (*c >= 'a' && *c <= 'z') {
                v = *c - 'a' + 26;
            } else if (*c >= '0' && *c <= '9') {
                v = *c - '0' + 52;
            } else if (*c == '+') {
                v = 62;
            } else if (*c == '/') {
                v = 63;
            } else if (*c == '=' || *c == '\n' || *c == '\r' || *c == ' ' || *c == '\t') {
                continue;
            } else {
                bad = 1;
                break;
            }
            bits = bits << 6 | (unsigned) v;
            have += 6;
            if (have >= 8) {
                have -= 8;
                der[n++] = (unsigned char) (bits >> have);
            }
        }
        if (!bad && n > 0) {
            add_root(der, n);
        }
        free(der);
        at = stop + sizeof end - 1;
    }
}

static char* read_text_file(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    size_t cap = 1 << 20, n = 0;
    char* text = malloc(cap + 1);
    while (text != NULL) {
        const size_t got = fread(text + n, 1, cap - n, f);
        n += got;
        if (got == 0 || n < cap) {
            break;
        }
        if (cap >= (size_t) 16 << 20) {
            break; /* no bundle is this big */
        }
        char* grown = realloc(text, cap * 2 + 1);
        if (grown == NULL) {
            free(text);
            text = NULL;
            break;
        }
        text = grown;
        cap *= 2;
    }
    fclose(f);
    if (text != NULL) {
        text[n] = '\0';
    }
    return text;
}
#endif

int tgg_net_trust_roots(const tgg_net_cert** out)
{
    if (out == NULL) {
        return TGG_NET_ERR_ARG;
    }
    *out = NULL;
    if (in_simulation(-1)) {
        return TGG_NET_ERR_SIMULATION;
    }
    if (g_n_roots < 0) {
        g_n_roots = 0;
#ifdef _WIN32
        HCERTSTORE store = CertOpenSystemStoreW(0, L"ROOT");
        if (store != NULL) {
            for (PCCERT_CONTEXT c = CertEnumCertificatesInStore(store, NULL); c != NULL;
                 c = CertEnumCertificatesInStore(store, c))
            {
                if (c->dwCertEncodingType & X509_ASN_ENCODING) {
                    add_root(c->pbCertEncoded, c->cbCertEncoded);
                }
            }
            CertCloseStore(store, 0);
        } else {
            system_error(-1, "opening the system's root certificates", (int) GetLastError());
        }
#else
        /* SSL_CERT_FILE, else the first bundle found: Debian, Ubuntu, Arch and
         * NixOS; Fedora; Alpine and macOS (kept by the system, updated with
         * it); openSUSE */
        const char* paths[] = {getenv("SSL_CERT_FILE"), "/etc/ssl/certs/ca-certificates.crt",
                               "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/cert.pem",
                               "/etc/ssl/ca-bundle.pem"};
        for (size_t i = 0; i < sizeof paths / sizeof *paths && g_n_roots == 0; i++) {
            if (paths[i] == NULL || paths[i][0] == '\0') {
                continue;
            }
            char* text = read_text_file(paths[i]);
            if (text != NULL) {
                add_pem_roots(text);
                free(text);
            }
        }
        if (g_n_roots == 0) {
            fprintf(stderr, "net: found no root certificates. Set SSL_CERT_FILE to a bundle.\n");
        }
#endif
    }
    *out = g_roots;
    return g_n_roots;
}
