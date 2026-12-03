// SPDX-License-Identifier: GPL-3.0-or-later
//! Address conversion, parsing, formatting, and DNS resolution for `tgg/net.h`.

use std::ffi::c_int;
use std::net::{IpAddr, Ipv4Addr, Ipv6Addr, SocketAddr, SocketAddrV4, SocketAddrV6, ToSocketAddrs};

use socket2::SockAddr;

use crate::{
    TGG_NET_ERR_ARG, TGG_NET_ERR_NOT_FOUND, TGG_NET_IPV4, TGG_NET_IPV6, TGG_NET_OK, TggNetAddr,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SocketFamily {
    Ipv4,
    Ipv6,
}

/// Convert a `std::net::SocketAddr` into a `TggNetAddr`, unmapping IPv4-mapped
/// IPv6 addresses (`::ffff:a.b.c.d`) back to `TGG_NET_IPV4`.
pub fn from_socket_addr(sa: SocketAddr) -> TggNetAddr {
    let mut out = TggNetAddr::default();
    match sa {
        SocketAddr::V4(v4) => {
            out.family = TGG_NET_IPV4;
            out.port = v4.port();
            out.ip[..4].copy_from_slice(&v4.ip().octets());
        }
        SocketAddr::V6(v6) => {
            out.port = v6.port();
            if let Some(mapped) = v6.ip().to_ipv4_mapped() {
                out.family = TGG_NET_IPV4;
                out.ip[..4].copy_from_slice(&mapped.octets());
            } else {
                out.family = TGG_NET_IPV6;
                out.ip.copy_from_slice(&v6.ip().octets());
                out.scope = v6.scope_id();
            }
        }
    }
    out
}

/// Convert a `socket2::SockAddr` into a `TggNetAddr`.
pub fn from_sockaddr(sa: &SockAddr) -> Option<TggNetAddr> {
    sa.as_socket().map(from_socket_addr)
}

/// Convert a `TggNetAddr` into a `socket2::SockAddr` suitable for a socket of
/// `family`. Returns `None` if the socket cannot reach that family (e.g. an
/// IPv6 destination on an IPv4-only socket) or if `a.family` is invalid.
pub fn to_sockaddr(a: &TggNetAddr, family: SocketFamily) -> Option<SockAddr> {
    match family {
        SocketFamily::Ipv6 => match a.family {
            TGG_NET_IPV4 => {
                let v4 = Ipv4Addr::new(a.ip[0], a.ip[1], a.ip[2], a.ip[3]);
                let v6 = v4.to_ipv6_mapped();
                Some(SockAddr::from(SocketAddrV6::new(v6, a.port, 0, 0)))
            }
            TGG_NET_IPV6 => {
                let v6 = Ipv6Addr::from(a.ip);
                Some(SockAddr::from(SocketAddrV6::new(v6, a.port, 0, a.scope)))
            }
            _ => None,
        },
        SocketFamily::Ipv4 => {
            if a.family != TGG_NET_IPV4 {
                return None;
            }
            let v4 = Ipv4Addr::new(a.ip[0], a.ip[1], a.ip[2], a.ip[3]);
            Some(SockAddr::from(SocketAddrV4::new(v4, a.port)))
        }
    }
}

pub fn addr_equal(a: &TggNetAddr, b: &TggNetAddr) -> bool {
    if a.family != b.family || a.port != b.port {
        return false;
    }
    if a.family == TGG_NET_IPV4 {
        a.ip[..4] == b.ip[..4]
    } else {
        a.ip == b.ip && a.scope == b.scope
    }
}

pub fn format_addr(addr: Option<&TggNetAddr>) -> String {
    let Some(a) = addr else {
        return String::new();
    };
    match a.family {
        TGG_NET_IPV4 => {
            let ip = Ipv4Addr::new(a.ip[0], a.ip[1], a.ip[2], a.ip[3]);
            if a.port == 0 {
                ip.to_string()
            } else {
                format!("{ip}:{}", a.port)
            }
        }
        TGG_NET_IPV6 => {
            let ip = Ipv6Addr::from(a.ip);
            let ip_text = if a.scope != 0 {
                format!("{ip}%{}", a.scope)
            } else {
                ip.to_string()
            };
            if a.port == 0 {
                ip_text
            } else {
                format!("[{ip_text}]:{}", a.port)
            }
        }
        _ => String::new(),
    }
}

/// Splits `"host"`, `"host:port"`, `"[v6]:port"`, `"[v6]"` or a bare IPv6
/// address. Returns `None` on malformed input.
pub fn split_host(text: &str) -> Option<(&str, Option<u16>)> {
    let (host, port_text) = if let Some(rest) = text.strip_prefix('[') {
        let close = rest.find(']')?;
        let host = &rest[..close];
        let after = &rest[close + 1..];
        let port_text = if after.is_empty() {
            None
        } else if let Some(p) = after.strip_prefix(':') {
            Some(p)
        } else {
            return None;
        };
        (host, port_text)
    } else if let Some(colon) = text.find(':') {
        let after = &text[colon + 1..];
        if after.contains(':') {
            // Bare IPv6 address (two or more colons, no port)
            (text, None)
        } else {
            (&text[..colon], Some(after))
        }
    } else {
        (text, None)
    };

    if host.is_empty() || host.len() >= 256 {
        return None;
    }

    let port = match port_text {
        None => None,
        Some(p) => {
            if p.is_empty() || !p.bytes().all(|b| b.is_ascii_digit()) {
                return None;
            }
            let parsed: u32 = p.parse().ok()?;
            if parsed > 65535 {
                return None;
            }
            Some(parsed as u16)
        }
    };

    Some((host, port))
}

fn try_parse_numeric(host: &str, port: u16) -> Option<TggNetAddr> {
    if let Ok(v4) = host.parse::<Ipv4Addr>() {
        return Some(from_socket_addr(SocketAddr::V4(SocketAddrV4::new(v4, port))));
    }
    if let Ok(v6) = host.parse::<Ipv6Addr>() {
        return Some(from_socket_addr(SocketAddr::V6(SocketAddrV6::new(v6, port, 0, 0))));
    }
    if let Some((ip_part, scope_part)) = host.split_once('%')
        && let Ok(v6) = ip_part.parse::<Ipv6Addr>()
        && let Ok(scope) = scope_part.parse::<u32>()
    {
        return Some(from_socket_addr(SocketAddr::V6(SocketAddrV6::new(v6, port, 0, scope))));
    }
    None
}

pub fn resolve_host(text: &str, default_port: c_int) -> Result<TggNetAddr, c_int> {
    if !(0..=65535).contains(&default_port) {
        return Err(TGG_NET_ERR_ARG);
    }
    let Some((host, explicit_port)) = split_host(text) else {
        return Err(TGG_NET_ERR_ARG);
    };
    let port = explicit_port.unwrap_or(default_port as u16);

    if let Some(addr) = try_parse_numeric(host, port) {
        return Ok(addr);
    }

    let iter = (host, port)
        .to_socket_addrs()
        .map_err(|_| TGG_NET_ERR_NOT_FOUND)?;

    let mut pick: Option<SocketAddr> = None;
    for sa in iter {
        match sa.ip() {
            IpAddr::V4(_) => {
                pick = Some(sa);
                break;
            }
            IpAddr::V6(_) => {
                if pick.is_none() {
                    pick = Some(sa);
                }
            }
        }
    }

    match pick {
        Some(sa) => {
            let mut out = from_socket_addr(sa);
            out.port = port;
            Ok(out)
        }
        None => Err(TGG_NET_ERR_NOT_FOUND),
    }
}

pub fn ok_or_err(res: Result<TggNetAddr, c_int>, out: &mut TggNetAddr) -> c_int {
    match res {
        Ok(addr) => {
            *out = addr;
            TGG_NET_OK
        }
        Err(code) => code,
    }
}
