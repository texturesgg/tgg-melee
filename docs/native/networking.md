---
title: Networking
description: Use UDP sockets, TCP connections, DNS, local addresses, and TLS from native mods.
---

# Networking

A mod talks to other machines with [`tgg/net.h`](../../mods/include/tgg/net.h): UDP sockets and TCP
connections that never block, looking up a host's address, this machine's own addresses, and what
TLS needs from the system. The calls are the same on Linux, macOS and Windows, and the port links
the system's network libraries (Winsock on Windows), so a mod builds from one source everywhere
with nothing else to link.

```c
#include "tgg/events.h"
#include "tgg/net.h"

static tgg_socket* sock;

static void init(void)
{
    const int err = tgg_net_open(51000, &sock);
    if (err != TGG_NET_OK) {
        tgg_log("can't listen on 51000: %s", tgg_net_error(err));
    }
}
TGG_INIT(init);

static void on_frame(void)
{
    uint8_t buf[512];
    tgg_net_addr from;
    int n;
    while ((n = tgg_net_recv(sock, buf, sizeof buf, &from)) >= 0) {
        tgg_net_send(sock, &from, buf, (size_t) n); /* echo it back */
    }
}
TGG_ON(frame, on_frame);
```

Every call returns `TGG_NET_OK` (0) or a negative `TGG_NET_*` code, and `tgg_net_error(code)`
says it in words for the log or the screen.

## Presentation code only

What arrives from the network differs from machine to machine and from run to run, so it must
never reach the [simulation](state-and-rollback.md#simulation-and-presentation). Use these
calls from presentation code: `TGG_INIT`, the `frame`, `advance` and `quit` events,
`hud_draw`, a [screen](../guides/screens.md)'s functions. A netplay mod reads the network in `advance`
and hands the simulation the other player's input in [`pad_read`](../reference/events.md#pad_read), where
both games see the same values and a rollback's re-runs see them again.

In simulation code (hooks, sim events), the calls that reach the network or the clock refuse
with `TGG_NET_ERR_SIMULATION` (`tgg_net_time_ms` returns 0 and `tgg_net_host_name` ""), and
the log says so once.

## Sockets

| Call | Does |
|---|---|
| `tgg_net_open(port, &sock)` | opens a UDP socket on `port`, or on any free port with 0, on every address of this machine, IPv4 and IPv6 |
| `tgg_net_local_port(sock)` | the port it's on: the one the system picked for port 0 |
| `tgg_net_send(sock, &addr, data, len)` | sends one datagram to an address |
| `tgg_net_send_to(sock, "host:port", data, len)` | the same, to an address written out |
| `tgg_net_recv(sock, buf, cap, &from)` | takes the next datagram waiting: its length, and its sender in `from` |
| `tgg_net_wait(sock, ms)` | waits up to `ms` for a datagram: 1 when one is waiting, 0 when none came |
| `tgg_net_close(sock)` | closes it |

Nothing here waits for the network except `tgg_net_wait`. `tgg_net_send` returns once the
system has the datagram, and `tgg_net_recv` returns `TGG_NET_EMPTY` when nothing is waiting,
so read in a loop each frame until it returns a negative code. A datagram longer than the
buffer is dropped with `TGG_NET_ERR_TOO_BIG`, the same on every system.

UDP doesn't promise anything: a datagram can be lost, arrive twice, or arrive after a later
one. Number what you send, and send again what wasn't acknowledged. Keep datagrams under
about 1200 bytes: a bigger one is split on the way, and losing any piece loses all of it. The
most `tgg_net_send` takes is `TGG_NET_MAX_DATAGRAM` (65507) bytes.

`tgg_net_wait` holds up the game while it waits, so it's for the moments the game isn't
playing: a goodbye exchange in the `quit` event, say.

The port owns the sockets. A mod can have up to `TGG_NET_MAX_SOCKETS` (16) open at once; the
next open fails with `TGG_NET_ERR_TOO_MANY` and a line in the log. When the game exits, the
port closes every socket a mod left open, after the `quit` event, so a mod can still say
goodbye from its quit subscriber. A closed socket is refused (`TGG_NET_ERR_ARG`) rather than
used.

## Addresses

`tgg_net_addr` is a plain value: an address family (`TGG_NET_IPV4` or `TGG_NET_IPV6`), the
port, and the address's bytes. Copy it, keep it, and compare two with
`tgg_net_addr_equal`. A zeroed one is no address.

```c
tgg_net_addr peer;
int err = tgg_net_resolve(typed, 51000, &peer);    /* "192.168.1.20", "desktop:52000" */
if (err == TGG_NET_OK) {
    char text[TGG_NET_ADDR_TEXT];
    tgg_net_addr_format(&peer, text, sizeof text); /* "192.168.1.20:51000" */
}
```

- `tgg_net_resolve(text, default_port, &addr)` reads `host`, `host:port`, `[ipv6]:port` or a
  bare IPv6 address, and uses `default_port` when the text has none. A name is looked up
  through the system: DNS, the hosts file, a tailnet's MagicDNS. A name with both kinds of
  address gives its IPv4 one. It fails with `TGG_NET_ERR_ARG` for text it can't read and
  `TGG_NET_ERR_NOT_FOUND` for a name with no address.
- A numeric address returns at once. Looking up a name can take a moment, during which the
  game waits, so do it once (when the player connects) and send to the address after.
  `tgg_net_send_to` looks its text up on every send, so give it numbers.
- `tgg_net_addr_format(&addr, buf, size)` writes `192.168.1.20:51000`, `[fe80::1%3]:51000`,
  or just the address when the port is 0. `TGG_NET_ADDR_TEXT` bytes always fit.

A socket takes both families: IPv4 everywhere, and IPv6 where the machine has it. Sending to
an IPv6 address from a machine without IPv6 fails with `TGG_NET_ERR_UNREACHABLE`. An IPv4
sender always reads as an IPv4 address.

## This machine

`tgg_net_interfaces(list, max)` lists this machine's addresses on the interfaces that are up,
so a host can show the other player where to connect. Each entry has the interface's `name`,
its `addr` (port 0), the network's `prefix` length, and `flags`: `TGG_NET_IF_LOOPBACK` for
127.0.0.1 and ::1. It returns how many there are, even when more than `max`.

```c
tgg_net_interface list[32];
const int n = tgg_net_interfaces(list, 32);
for (int i = 0; i < n && i < 32; i++) {
    if (!(list[i].flags & TGG_NET_IF_LOOPBACK) && list[i].addr.family == TGG_NET_IPV4) {
        /* show it */
    }
}
```

The names are the system's own: `eth0`, `wlan0` and `tailscale0` on Linux, `en0` and
`utun4` on macOS, and on Windows the adapter's name from the network settings (`Ethernet`,
`Wi-Fi`, `Tailscale`). Compare them ignoring case. To find a VPN's address, look at both the
name and the prefix: Tailscale gives each machine an address in `100.64.0.0/10` alone on its
interface (prefix 32), while some internet providers hand out addresses in the same range
on the local network, with a shorter prefix.

`tgg_net_host_name()` is the machine's name without a domain, `desktop` rather than
`desktop.lan`.

## Time

`tgg_net_time_ms()` is milliseconds on a clock that only goes forward, the same on every
system: for timeouts, resending, and measuring a round trip. It isn't the time of day, and it
isn't the game's frames; in simulation code, count frames instead.

## Errors

| Code | Means |
|---|---|
| `TGG_NET_OK` (0) | it worked |
| `TGG_NET_EMPTY` | `tgg_net_recv`: nothing is waiting. Not a failure |
| `TGG_NET_ERR_ARG` | a NULL or closed socket, a port outside 0 to 65535, an address that can't be read |
| `TGG_NET_ERR_NOT_FOUND` | the name has no address |
| `TGG_NET_ERR_PORT` | the port is in use (by another program, or another copy of the game), or the system doesn't allow it |
| `TGG_NET_ERR_TOO_MANY` | the mod already has 16 sockets open |
| `TGG_NET_ERR_SIMULATION` | called from simulation code |
| `TGG_NET_ERR_UNREACHABLE` | this machine has no way to that address |
| `TGG_NET_ERR_TOO_BIG` | a datagram over `TGG_NET_MAX_DATAGRAM`, or one bigger than the buffer (dropped) |
| `TGG_NET_ERR_FULL` | the system's send queue is full and the datagram wasn't sent: send it again later |
| `TGG_NET_ERR_SYSTEM` | anything else the system refused; the log has the system's own words, once per kind |
| `TGG_NET_CLOSED` | a connection: the other end closed it |
| `TGG_NET_ERR_REFUSED` | a connection: nobody took it at that address, or it was cut |

## Firewalls and ports

To be reached, the player whose game listens has to let the port through: a firewall that
blocks incoming UDP drops the other side's first datagrams. Windows asks the first time a
program listens on the network; macOS asks too when its firewall is on. Over the internet,
the router also has to forward the port to the machine, unless both are on a VPN such as
Tailscale, where the VPN address reaches the machine directly. Once one side has sent a
datagram to the other, most routers let the replies back in, so the side that can't be
reached can still join the side that can.

## Connections (TCP)

For HTTPS, WebSockets and anything else on TLS, depend on the `tgg.http` mod: it does all of
this for you. These calls are what it runs on.

| Call | Does |
|---|---|
| `tgg_net_connect(&addr, &sock)` | starts a TCP connection without waiting for it |
| `tgg_net_connected(sock)` | 1 once it's up, 0 while it's being made, `TGG_NET_ERR_REFUSED` when it couldn't be |
| `tgg_net_write(sock, data, len)` | sends what the system takes now: the count, or `TGG_NET_ERR_FULL` when it took nothing |
| `tgg_net_read(sock, buf, cap)` | takes what arrived: the count, `TGG_NET_EMPTY`, or `TGG_NET_CLOSED` once the other end closed it |

A connection counts toward the 16 sockets a mod can have, and `tgg_net_close` closes it. A write
can take less than you gave it: keep the rest and send it next frame. `TGG_NET_ERR_REFUSED`
means nobody took the connection at that address, or it was cut.

## What TLS needs

A mod links nothing but the C runtime, so the two things a TLS library asks the system for come
from the port:

- `tgg_net_random(buf, len)`: bytes from the system's secure random generator. Not for the
  simulation; the game's RNG is for that.
- `tgg_net_trust_roots(&certs)`: the root certificates the system trusts, as DER, read once and
  kept. Linux and macOS read the bundle `SSL_CERT_FILE` names, else the system's own
  (`/etc/ssl/certs/ca-certificates.crt` and the like; `/etc/ssl/cert.pem` on macOS). Windows
  reads its `ROOT` store.
