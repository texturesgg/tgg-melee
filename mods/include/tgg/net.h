/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Networking: UDP sockets and TCP connections that never block, looking up a
 * host's address, this machine's own addresses, and what TLS needs from the
 * system (secure random bytes, the root certificates). The same calls work
 * on Linux, macOS and Windows; the port links the system's network
 * libraries, so a mod needs nothing else.
 *
 *     static tgg_socket* sock;
 *
 *     static void init(void)
 *     {
 *         const int err = tgg_net_open(51000, &sock);
 *         if (err != TGG_NET_OK) {
 *             tgg_log("can't listen: %s", tgg_net_error(err));
 *         }
 *     }
 *     TGG_INIT(init);
 *
 *     static void on_frame(void)
 *     {
 *         uint8_t buf[512];
 *         tgg_net_addr from;
 *         int n;
 *         while ((n = tgg_net_recv(sock, buf, sizeof buf, &from)) >= 0) {
 *             tgg_net_send(sock, &from, buf, (size_t) n); // echo it back
 *         }
 *     }
 *     TGG_ON(frame, on_frame);
 *
 * Use it only from presentation code: TGG_INIT, the frame, advance and quit
 * events, hud_draw, a screen's functions (tgg/screen.h). What arrives from the
 * network differs from machine to machine and from run to run, so it must
 * never reach the simulation: netplay hands the other player's input to the
 * simulation through the pad_read event, where both games see the same
 * values. In simulation code the calls that reach the network or the clock
 * refuse: they return TGG_NET_ERR_SIMULATION (tgg_net_time_ms returns 0,
 * tgg_net_host_name ""), and the log says so once.
 *
 * The port owns the sockets: it closes every socket a mod left open when the
 * game exits, after the quit event, so a mod can still say goodbye from its
 * quit subscriber.
 *
 * Docs: https://textures.gg/docs/mods/latest/networking
 */
#ifndef TGG_NET_H
#define TGG_NET_H

#include "tgg/mod.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** What the calls return: 0, or one of these negative codes. tgg_net_error
 * says each in words. */
enum {
    TGG_NET_OK = 0,
    /** tgg_net_recv: no datagram is waiting. Not a failure. */
    TGG_NET_EMPTY = -1,
    /** A NULL or closed socket, a port outside 0 to 65535, or an address
     * that can't be read. */
    TGG_NET_ERR_ARG = -2,
    /** The host name has no address. */
    TGG_NET_ERR_NOT_FOUND = -3,
    /** The port is in use by another program or socket, or the system
     * doesn't allow it. */
    TGG_NET_ERR_PORT = -4,
    /** The mod already has TGG_NET_MAX_SOCKETS sockets open. */
    TGG_NET_ERR_TOO_MANY = -5,
    /** Called from simulation code. */
    TGG_NET_ERR_SIMULATION = -6,
    /** This machine has no way to that address (no network, or an IPv6
     * address where this machine has no IPv6). */
    TGG_NET_ERR_UNREACHABLE = -7,
    /** The datagram is bigger than TGG_NET_MAX_DATAGRAM, or bigger than the
     * buffer it arrived for (it is dropped). */
    TGG_NET_ERR_TOO_BIG = -8,
    /** The system's send queue is full: the datagram wasn't sent. */
    TGG_NET_ERR_FULL = -9,
    /** Anything else the system refused; the log has its own words. */
    TGG_NET_ERR_SYSTEM = -10,
    /** A connection: the other end closed it. Close the socket. */
    TGG_NET_CLOSED = -11,
    /** A connection: nobody answered or took it at that address, or it was
     * cut. Close the socket. */
    TGG_NET_ERR_REFUSED = -12,
};

/** The most sockets one mod can have open at once. */
#define TGG_NET_MAX_SOCKETS 16

/** The biggest datagram tgg_net_send sends. Datagrams over about 1200 bytes
 * are split by the network into pieces, and the loss of any piece loses the
 * whole datagram, so keep them small. */
#define TGG_NET_MAX_DATAGRAM 65507

/** An address's family. */
enum {
    TGG_NET_IPV4 = 4,
    TGG_NET_IPV6 = 6,
};

/** An address and port. A plain value: copy it, keep it, compare it with
 * tgg_net_addr_equal. Zeroed, it is no address. */
typedef struct tgg_net_addr {
    /** TGG_NET_IPV4 or TGG_NET_IPV6, 0 for none. */
    uint8_t family;
    uint8_t unused_;
    /** The port, 0 for none. */
    uint16_t port;
    /** The address in network byte order: an IPv4 address is the first four
     * bytes ({ 192, 168, 1, 20 }). */
    uint8_t ip[16];
    /** IPv6 only: the interface a link-local address (fe80::) is on. */
    uint32_t scope;
} tgg_net_addr;

/** A UDP socket the port keeps for the mod. */
typedef struct tgg_socket tgg_socket;

/**
 * Opens a UDP socket on `port` (0: any free port; tgg_net_local_port says
 * which) on every address of this machine, IPv4 and IPv6, that never blocks.
 * On success sets `*out` and returns TGG_NET_OK; otherwise `*out` is NULL.
 */
#define tgg_net_open(port, out) tgg_net_open_(&tgg_self_, (port), (out))
int tgg_net_open_(const void* self, int port, tgg_socket** out);

/** Closes a socket. NULL does nothing. */
void tgg_net_close(tgg_socket* sock);

/** The port a socket is on, or a negative TGG_NET_ERR_*. */
int tgg_net_local_port(const tgg_socket* sock);

/**
 * Sends one datagram of `len` bytes (0 to TGG_NET_MAX_DATAGRAM) to `to`. It
 * doesn't wait: TGG_NET_OK means the system took it, not that it arrived.
 * UDP can lose, repeat and reorder datagrams.
 */
int tgg_net_send(tgg_socket* sock, const tgg_net_addr* to, const void* data, size_t len);

/**
 * tgg_net_send to "host:port", looked up with tgg_net_resolve each time. A
 * numeric address ("192.168.1.20:51000", "[fe80::1%eth0]:51000") costs
 * nothing to read; a name waits for the system to look it up, so look a
 * name up once with tgg_net_resolve and send to the address.
 */
int tgg_net_send_to(tgg_socket* sock, const char* host_port, const void* data, size_t len);

/**
 * Takes the next datagram waiting, without waiting for one: copies it to
 * `buf` and returns its length (0 is a datagram with nothing in it), with its
 * sender in `*from` (NULL to ignore). Returns TGG_NET_EMPTY when none is
 * waiting. A datagram longer than `cap` is dropped, with
 * TGG_NET_ERR_TOO_BIG. Call it until it returns a negative code to take all
 * that arrived since the last frame.
 */
int tgg_net_recv(tgg_socket* sock, void* buf, size_t cap, tgg_net_addr* from);

/**
 * Waits up to `timeout_ms` milliseconds for a datagram to arrive on the
 * socket: 1 when one is waiting, 0 when none came in time, or a negative
 * TGG_NET_ERR_*. Waiting holds up the game, so this is for the moments it
 * isn't running: a goodbye exchange in the quit event, say. 0 only checks.
 */
int tgg_net_wait(tgg_socket* sock, int timeout_ms);

/**
 * Reads "host", "host:port", "[ipv6]:port" or a bare IPv6 address into
 * `*out`, looking up a name through the system (DNS, the hosts file, a
 * tailnet's MagicDNS). Without a port in the text, the port is
 * `default_port` (0 to 65535). A name with both kinds of address gives its
 * IPv4 one. A numeric address returns at once; a name can take a moment, so
 * look it up once, when connecting, rather than every frame.
 */
int tgg_net_resolve(const char* host, int default_port, tgg_net_addr* out);

/**
 * Writes an address as text: "192.168.1.20:51000", "[fe80::1%3]:51000", or
 * without the port when it is 0 ("192.168.1.20"). Always ends `buf` with a
 * '\0' (cutting the text if it doesn't fit) and returns the text's full
 * length, as snprintf does. TGG_NET_ADDR_TEXT always fits.
 */
int tgg_net_addr_format(const tgg_net_addr* addr, char* buf, size_t size);
#define TGG_NET_ADDR_TEXT 64

/** Nonzero when two addresses are the same address and port. */
int tgg_net_addr_equal(const tgg_net_addr* a, const tgg_net_addr* b);

/** What tgg_net_interfaces says about an address. */
enum {
    /** On the loopback interface (127.0.0.1, ::1): only this machine
     * reaches it. */
    TGG_NET_IF_LOOPBACK = 0x1,
};

/** One address of this machine's, as tgg_net_interfaces lists it. */
typedef struct tgg_net_interface {
    /** The interface's name: "eth0", "wlan0", "tailscale0" on Linux, "en0",
     * "utun4" on macOS; on Windows the adapter's name as the network
     * settings show it ("Ethernet", "Wi-Fi", "Tailscale"). */
    char name[64];
    /** The address, with port 0. */
    tgg_net_addr addr;
    /** The length of the network's prefix: 24 for 192.168.1.20/24, 32 for
     * an IPv4 address alone on its interface, like a VPN's. */
    int prefix;
    /** TGG_NET_IF_* */
    uint32_t flags;
} tgg_net_interface;

/**
 * This machine's addresses on the interfaces that are up, loopback
 * included (flagged TGG_NET_IF_LOOPBACK), in the order the system lists
 * them. Writes up to `max` to `out` and returns how many there are in all
 * (more than `max` when they didn't fit), or a negative TGG_NET_ERR_*.
 */
int tgg_net_interfaces(tgg_net_interface* out, int max);

/** This machine's name ("desktop"), without a domain; "" if the system
 * doesn't say. */
const char* tgg_net_host_name(void);

/** Milliseconds on a clock that only goes forward, for timeouts and round
 * trips: not the time of day, and not the game's frames. */
double tgg_net_time_ms(void);

/** What a TGG_NET_* code means, in words ("the port is in use"). */
const char* tgg_net_error(int code);

/* ---- Connections (TCP) ------------------------------------------------------- */

/**
 * Starts a TCP connection to `addr` without waiting for it: sets `*out` to
 * the new socket and returns TGG_NET_OK, and tgg_net_connected says when it
 * is up. It counts toward TGG_NET_MAX_SOCKETS like a UDP socket, and
 * tgg_net_close closes it. For TLS, HTTPS and WebSockets on top, depend on
 * the tgg.http mod.
 */
#define tgg_net_connect(addr, out) tgg_net_connect_(&tgg_self_, (addr), (out))
int tgg_net_connect_(const void* self, const tgg_net_addr* addr, tgg_socket** out);

/**
 * Whether a connection is up: 1 when it is, 0 while it is still being made,
 * or TGG_NET_ERR_REFUSED (or another negative code) when it couldn't be made.
 */
int tgg_net_connected(tgg_socket* sock);

/**
 * Sends bytes on a connection without waiting: how many the system took (up
 * to `len`; send the rest later), TGG_NET_ERR_FULL when it took none, or
 * another negative code when the connection is gone.
 */
int tgg_net_write(tgg_socket* sock, const void* data, size_t len);

/**
 * Takes bytes that arrived on a connection without waiting: how many it
 * copied to `buf` (up to `cap`), TGG_NET_EMPTY when none are waiting,
 * TGG_NET_CLOSED once the other end has closed it and everything it sent has
 * been read, or another negative code.
 */
int tgg_net_read(tgg_socket* sock, void* buf, size_t cap);

/* ---- For TLS and other security code ------------------------------------------ */

/**
 * Fills `buf` with `len` bytes from the system's secure random generator,
 * for keys and anything else that mustn't be guessable. TGG_NET_OK, or a
 * negative code. Not for the simulation: the game's RNG is for that.
 */
int tgg_net_random(void* buf, size_t len);

/** One certificate, as DER. */
typedef struct tgg_net_cert {
    const uint8_t* der;
    size_t len;
} tgg_net_cert;

/**
 * The certificates this system trusts to sign others (its root store), for
 * checking a TLS server: sets `*out` to the list, which the port keeps for as
 * long as the game runs, and returns how many there are (0 when none could
 * be read), or a negative code. Linux and macOS: the bundle SSL_CERT_FILE
 * names, else the system's own (/etc/ssl/certs/ca-certificates.crt and the
 * like; /etc/ssl/cert.pem on macOS). Windows: the system's ROOT store.
 */
int tgg_net_trust_roots(const tgg_net_cert** out);

#ifdef __cplusplus
}
#endif

#endif
