// SPDX-License-Identifier: GPL-3.0-or-later
//! OS-specific socket helpers (poll/select, Winsock UDP reset suppression,
//! SIGPIPE avoidance, hostname lookup, and OS error classification).

use std::ffi::c_int;
use std::io;

use socket2::Socket;

#[cfg(unix)]
use std::os::fd::AsRawFd;
#[cfg(unix)]
use std::time::{Duration, Instant};
#[cfg(windows)]
use std::os::windows::io::AsRawSocket;

/// Ensure the platform socket subsystem is initialized (Winsock on Windows).
pub fn ensure_started() -> Result<(), io::Error> {
    #[cfg(windows)]
    {
        use std::sync::OnceLock;
        use windows_sys::Win32::Networking::WinSock::{WSADATA, WSAStartup};

        static INIT: OnceLock<Result<(), i32>> = OnceLock::new();
        let res = *INIT.get_or_init(|| {
            let mut wsa: WSADATA = unsafe { std::mem::zeroed() };
            let err = unsafe { WSAStartup(0x0202, &mut wsa) };
            if err == 0 {
                Ok(())
            } else {
                eprintln!("net: Winsock didn't start (error {err})");
                Err(err)
            }
        });
        res.map_err(io::Error::from_raw_os_error)
    }
    #[cfg(not(windows))]
    {
        Ok(())
    }
}

/// On Windows, suppress `WSAECONNRESET` on UDP `recvfrom` caused by ICMP
/// Port Unreachable responses to prior datagrams.
pub fn configure_udp_socket(sock: &Socket) {
    #[cfg(windows)]
    {
        use std::ptr;
        use windows_sys::Win32::Networking::WinSock::{SOCKET, WSAIoctl};

        // _WSAIOW(IOC_VENDOR, 12) = 0x80000000 | 0x18000000 | 12
        const SIO_UDP_CONNRESET: u32 = 0x9800_000C;
        let mut off: i32 = 0; // FALSE
        let mut unused: u32 = 0;
        unsafe {
            WSAIoctl(
                sock.as_raw_socket() as SOCKET,
                SIO_UDP_CONNRESET,
                (&mut off as *mut i32).cast(),
                std::mem::size_of::<i32>() as u32,
                ptr::null_mut(),
                0,
                &mut unused,
                ptr::null_mut(),
                None,
            );
        }
    }
    #[cfg(not(windows))]
    {
        let _ = sock;
    }
}

/// Configure a TCP stream socket (`TCP_NODELAY` and `SO_NOSIGPIPE` where available).
pub fn configure_tcp_socket(sock: &Socket) {
    let _ = sock.set_tcp_nodelay(true);
    #[cfg(any(
        target_os = "macos",
        target_os = "ios",
        target_os = "freebsd",
        target_os = "netbsd",
        target_os = "openbsd",
        target_os = "dragonfly"
    ))]
    {
        let one: c_int = 1;
        unsafe {
            libc::setsockopt(
                sock.as_raw_fd(),
                libc::SOL_SOCKET,
                libc::SO_NOSIGPIPE,
                (&one as *const c_int).cast(),
                std::mem::size_of::<c_int>() as libc::socklen_t,
            );
        }
    }
}

/// Send on a TCP stream socket without raising `SIGPIPE`.
pub fn send_stream(sock: &Socket, data: &[u8]) -> io::Result<usize> {
    #[cfg(any(target_os = "linux", target_os = "android", target_os = "freebsd"))]
    {
        sock.send_with_flags(data, libc::MSG_NOSIGNAL)
    }
    #[cfg(not(any(target_os = "linux", target_os = "android", target_os = "freebsd")))]
    {
        sock.send(data)
    }
}

/// Wait up to `timeout_ms` for a socket to become readable.
/// Returns `Ok(true)` if readable, `Ok(false)` on timeout.
pub fn wait_readable(sock: &Socket, timeout_ms: u64) -> io::Result<bool> {
    #[cfg(unix)]
    {
        let fd = sock.as_raw_fd();
        let deadline = if timeout_ms > 0 {
            Some(Instant::now() + Duration::from_millis(timeout_ms))
        } else {
            None
        };
        loop {
            let rem_ms: c_int = match deadline {
                None => 0,
                Some(dl) => {
                    let rem = dl.saturating_duration_since(Instant::now());
                    rem.as_millis().min(c_int::MAX as u128) as c_int
                }
            };
            let mut pfd = libc::pollfd {
                fd,
                events: libc::POLLIN,
                revents: 0,
            };
            let n = unsafe { libc::poll(&mut pfd, 1, rem_ms) };
            if n < 0 {
                let err = io::Error::last_os_error();
                if err.kind() == io::ErrorKind::Interrupted {
                    if deadline.is_some_and(|dl| Instant::now() >= dl) {
                        return Ok(false);
                    }
                    continue;
                }
                return Err(err);
            }
            return Ok(n > 0);
        }
    }
    #[cfg(windows)]
    {
        use std::ptr;
        use windows_sys::Win32::Networking::WinSock::{FD_SET, SOCKET, TIMEVAL, select};

        let raw = sock.as_raw_socket() as SOCKET;
        let mut readable: FD_SET = unsafe { std::mem::zeroed() };
        readable.fd_count = 1;
        readable.fd_array[0] = raw;
        let tv = TIMEVAL {
            tv_sec: (timeout_ms / 1000).min(i32::MAX as u64) as i32,
            tv_usec: ((timeout_ms % 1000) * 1000) as i32,
        };
        let n = unsafe { select(0, &mut readable, ptr::null_mut(), ptr::null_mut(), &tv) };
        if n < 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(n > 0)
    }
}

pub enum ConnectPoll {
    Pending,
    Ready,
    Refused,
}

/// Non-blocking poll of an in-progress TCP `connect()`.
pub fn poll_connected(sock: &Socket) -> io::Result<ConnectPoll> {
    #[cfg(unix)]
    {
        let mut pfd = libc::pollfd {
            fd: sock.as_raw_fd(),
            events: libc::POLLOUT,
            revents: 0,
        };
        let n = unsafe { libc::poll(&mut pfd, 1, 0) };
        if n < 0 {
            let err = io::Error::last_os_error();
            if err.kind() == io::ErrorKind::Interrupted {
                return Ok(ConnectPoll::Pending);
            }
            return Err(err);
        }
        if n == 0 {
            return Ok(ConnectPoll::Pending);
        }
    }
    #[cfg(windows)]
    {
        use std::ptr;
        use windows_sys::Win32::Networking::WinSock::{FD_SET, SOCKET, TIMEVAL, select};

        let raw = sock.as_raw_socket() as SOCKET;
        let mut writable: FD_SET = unsafe { std::mem::zeroed() };
        let mut failed: FD_SET = unsafe { std::mem::zeroed() };
        writable.fd_count = 1;
        writable.fd_array[0] = raw;
        failed.fd_count = 1;
        failed.fd_array[0] = raw;
        let tv = TIMEVAL {
            tv_sec: 0,
            tv_usec: 0,
        };
        let n = unsafe { select(0, ptr::null_mut(), &mut writable, &mut failed, &tv) };
        if n < 0 {
            return Err(io::Error::last_os_error());
        }
        if n == 0 {
            return Ok(ConnectPoll::Pending);
        }
        if failed.fd_count > 0 && failed.fd_array[0] == raw {
            return Ok(ConnectPoll::Refused);
        }
    }

    match sock.take_error() {
        Ok(None) => Ok(ConnectPoll::Ready),
        Ok(Some(_)) | Err(_) => Ok(ConnectPoll::Refused),
    }
}

/// Query this machine's short host name (stripped at the first `'.'`).
pub fn host_name() -> String {
    let mut buf = [0u8; 256];
    #[cfg(unix)]
    let ok = unsafe { libc::gethostname(buf.as_mut_ptr().cast(), buf.len()) == 0 };
    #[cfg(windows)]
    let ok = {
        if ensure_started().is_err() {
            false
        } else {
            unsafe {
                windows_sys::Win32::Networking::WinSock::gethostname(
                    buf.as_mut_ptr(),
                    buf.len() as c_int,
                ) == 0
            }
        }
    };
    if !ok {
        return String::new();
    }
    buf[255] = 0;
    let nul = buf.iter().position(|&b| b == 0).unwrap_or(buf.len());
    let mut s = String::from_utf8_lossy(&buf[..nul]).into_owned();
    if let Some(dot) = s.find('.') {
        s.truncate(dot);
    }
    s
}

// ---- OS error classification helpers ----

pub fn is_afnosupport_or_addrnotavail(e: &io::Error) -> bool {
    if e.kind() == io::ErrorKind::AddrNotAvailable {
        return true;
    }
    #[cfg(unix)]
    {
        matches!(e.raw_os_error(), Some(libc::EAFNOSUPPORT | libc::EADDRNOTAVAIL))
    }
    #[cfg(windows)]
    {
        use windows_sys::Win32::Networking::WinSock::{WSAEADDRNOTAVAIL, WSAEAFNOSUPPORT};
        matches!(e.raw_os_error(), Some(WSAEAFNOSUPPORT | WSAEADDRNOTAVAIL))
    }
}

pub fn is_afnosupport(e: &io::Error) -> bool {
    #[cfg(unix)]
    {
        e.raw_os_error() == Some(libc::EAFNOSUPPORT)
    }
    #[cfg(windows)]
    {
        use windows_sys::Win32::Networking::WinSock::WSAEAFNOSUPPORT;
        e.raw_os_error() == Some(WSAEAFNOSUPPORT)
    }
}

pub fn is_port_error(e: &io::Error) -> bool {
    matches!(
        e.kind(),
        io::ErrorKind::AddrInUse | io::ErrorKind::PermissionDenied
    )
}

pub fn is_full_error(e: &io::Error) -> bool {
    if e.kind() == io::ErrorKind::WouldBlock {
        return true;
    }
    #[cfg(unix)]
    #[allow(unreachable_patterns)]
    {
        matches!(e.raw_os_error(), Some(libc::EAGAIN | libc::EWOULDBLOCK | libc::ENOBUFS))
    }
    #[cfg(windows)]
    {
        use windows_sys::Win32::Networking::WinSock::{WSAENOBUFS, WSAEWOULDBLOCK};
        matches!(e.raw_os_error(), Some(WSAEWOULDBLOCK | WSAENOBUFS))
    }
}

pub fn is_msgsize_error(e: &io::Error) -> bool {
    #[cfg(unix)]
    {
        e.raw_os_error() == Some(libc::EMSGSIZE)
    }
    #[cfg(windows)]
    {
        use windows_sys::Win32::Networking::WinSock::WSAEMSGSIZE;
        e.raw_os_error() == Some(WSAEMSGSIZE)
    }
}

pub fn is_unreachable_error(e: &io::Error) -> bool {
    if matches!(
        e.kind(),
        io::ErrorKind::NetworkUnreachable
            | io::ErrorKind::HostUnreachable
            | io::ErrorKind::AddrNotAvailable
    ) {
        return true;
    }
    #[cfg(unix)]
    {
        matches!(
            e.raw_os_error(),
            Some(
                libc::ENETUNREACH
                    | libc::EHOSTUNREACH
                    | libc::EADDRNOTAVAIL
                    | libc::EAFNOSUPPORT
            )
        )
    }
    #[cfg(windows)]
    {
        use windows_sys::Win32::Networking::WinSock::{
            WSAEADDRNOTAVAIL, WSAEAFNOSUPPORT, WSAEHOSTUNREACH, WSAENETUNREACH,
        };
        matches!(
            e.raw_os_error(),
            Some(WSAEADDRNOTAVAIL | WSAEAFNOSUPPORT | WSAEHOSTUNREACH | WSAENETUNREACH)
        )
    }
}

pub fn is_connect_pending(e: &io::Error) -> bool {
    #[cfg(unix)]
    {
        e.kind() == io::ErrorKind::Interrupted
            || matches!(e.raw_os_error(), Some(libc::EINPROGRESS | libc::EINTR))
    }
    #[cfg(windows)]
    {
        use windows_sys::Win32::Networking::WinSock::WSAEWOULDBLOCK;
        e.kind() == io::ErrorKind::WouldBlock || e.raw_os_error() == Some(WSAEWOULDBLOCK)
    }
}

pub fn is_notconn_error(e: &io::Error) -> bool {
    if e.kind() == io::ErrorKind::NotConnected {
        return true;
    }
    #[cfg(unix)]
    {
        e.raw_os_error() == Some(libc::ENOTCONN)
    }
    #[cfg(windows)]
    {
        use windows_sys::Win32::Networking::WinSock::WSAENOTCONN;
        e.raw_os_error() == Some(WSAENOTCONN)
    }
}

pub fn is_connreset_error(e: &io::Error) -> bool {
    if e.kind() == io::ErrorKind::ConnectionReset {
        return true;
    }
    #[cfg(unix)]
    {
        e.raw_os_error() == Some(libc::ECONNRESET)
    }
    #[cfg(windows)]
    {
        use windows_sys::Win32::Networking::WinSock::WSAECONNRESET;
        e.raw_os_error() == Some(WSAECONNRESET)
    }
}
