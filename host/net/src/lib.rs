// SPDX-License-Identifier: GPL-3.0-or-later
//! Host networking subsystem for mods (`mods/include/tgg/net.h`).
//!
//! Replaces `host/net.c` with a cross-platform Rust implementation backed by:
//! - `socket2` (dual-stack non-blocking UDP/TCP, automatic `CLOEXEC` & `SO_NOSIGPIPE`)
//! - `getrandom` (OS CSPRNG for `tgg_net_random`)
//! - `rustls-native-certs` (OS root CA store including macOS Keychain & `SSL_CERT_DIR`)
//! - `if-addrs` (safe cross-platform network interface enumeration)
//! - Generational opaque socket handles (prevents ABA handle reuse) + thread safety.

mod addr;
mod sys;

use std::cell::RefCell;
use std::ffi::{CStr, CString, c_char, c_int, c_void};
use std::io;
use std::mem::MaybeUninit;
use std::net::{Ipv4Addr, Ipv6Addr, SocketAddrV4, SocketAddrV6};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::ptr;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, LazyLock, Mutex, OnceLock};
use std::time::Instant;

use socket2::{Domain, Protocol, SockAddr, Socket, Type};

use crate::addr::{SocketFamily, addr_equal, format_addr, from_sockaddr, resolve_host, to_sockaddr};

// ---- C ABI constants (matching mods/include/tgg/net.h) ----

pub const TGG_NET_OK: c_int = 0;
pub const TGG_NET_EMPTY: c_int = -1;
pub const TGG_NET_ERR_ARG: c_int = -2;
pub const TGG_NET_ERR_NOT_FOUND: c_int = -3;
pub const TGG_NET_ERR_PORT: c_int = -4;
pub const TGG_NET_ERR_TOO_MANY: c_int = -5;
pub const TGG_NET_ERR_SIMULATION: c_int = -6;
pub const TGG_NET_ERR_UNREACHABLE: c_int = -7;
pub const TGG_NET_ERR_TOO_BIG: c_int = -8;
pub const TGG_NET_ERR_FULL: c_int = -9;
pub const TGG_NET_ERR_SYSTEM: c_int = -10;
pub const TGG_NET_CLOSED: c_int = -11;
pub const TGG_NET_ERR_REFUSED: c_int = -12;

pub const TGG_NET_MAX_SOCKETS: usize = 16;
pub const TGG_NET_MAX_DATAGRAM: usize = 65507;

pub const TGG_NET_IPV4: u8 = 4;
pub const TGG_NET_IPV6: u8 = 6;

pub const TGG_NET_IF_LOOPBACK: u32 = 0x1;

// ---- C ABI structs (verified against host/tests/sizes.c) ----

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct TggNetAddr {
    pub family: u8,
    pub unused_: u8,
    pub port: u16,
    pub ip: [u8; 16],
    pub scope: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TggNetInterface {
    pub name: [c_char; 64],
    pub addr: TggNetAddr,
    pub prefix: c_int,
    pub flags: u32,
    pub reserved: [u32; 4],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TggNetCert {
    pub der: *const u8,
    pub len: usize,
}

/// Opaque socket handle type exposed to C as `tgg_socket*`.
/// Never dereferenced: carries a non-zero generational handle value.
#[repr(C)]
pub struct TggSocket {
    _opaque: [u8; 0],
}

const _: () = assert!(std::mem::size_of::<TggNetAddr>() == 24);
const _: () = assert!(std::mem::size_of::<TggNetInterface>() == 112);

// ---- Host hooks (simulation-frame guard & mod identification) ----

pub type TggNetModsOfFn = unsafe extern "C" fn(*const c_void) -> c_int;
pub type TggNetModsIdFn = unsafe extern "C" fn(c_int) -> *const c_char;

struct Hooks {
    in_logic_frame: *const c_int,
    mods_of: Option<TggNetModsOfFn>,
    mods_id: Option<TggNetModsIdFn>,
}

// Raw pointer points to the host's static `int host_in_logic_frame`.
unsafe impl Send for Hooks {}

static HOOKS: Mutex<Hooks> = Mutex::new(Hooks {
    in_logic_frame: ptr::null(),
    mods_of: None,
    mods_id: None,
});

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_set_hooks(
    in_logic_frame: *const c_int,
    mods_of: Option<TggNetModsOfFn>,
    mods_id: Option<TggNetModsIdFn>,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Ok(mut h) = HOOKS.lock() {
            h.in_logic_frame = in_logic_frame;
            h.mods_of = mods_of;
            h.mods_id = mods_id;
        }
    }));
}

fn mod_of(self_ptr: *const c_void) -> c_int {
    let cb = HOOKS.lock().ok().and_then(|h| h.mods_of);
    match cb {
        Some(f) => unsafe { f(self_ptr) },
        None => -1,
    }
}

fn mod_name(mod_id: c_int) -> String {
    if mod_id < 0 {
        return "a mod".to_string();
    }
    let cb = HOOKS.lock().ok().and_then(|h| h.mods_id);
    if let Some(f) = cb {
        let p = unsafe { f(mod_id) };
        if !p.is_null() {
            let s = unsafe { CStr::from_ptr(p) }.to_string_lossy();
            if !s.is_empty() {
                return s.into_owned();
            }
        }
    }
    "a mod".to_string()
}

static SIM_WARNED: AtomicBool = AtomicBool::new(false);

fn in_simulation(mod_id: c_int) -> bool {
    let flag_ptr = HOOKS
        .lock()
        .ok()
        .map(|h| h.in_logic_frame)
        .unwrap_or(ptr::null());
    if flag_ptr.is_null() {
        return false;
    }
    let active = unsafe { flag_ptr.read_volatile() != 0 };
    if !active {
        return false;
    }
    if !SIM_WARNED.swap(true, Ordering::AcqRel) {
        eprintln!(
            "net: {} used tgg/net.h in simulation code, which isn't allowed \
             (see https://textures.gg/docs/mods/latest/native/networking)",
            mod_name(mod_id)
        );
    }
    true
}

// ---- Error deduplication log ----

static SEEN_ERRORS: Mutex<Vec<i32>> = Mutex::new(Vec::new());

fn system_error(mod_id: c_int, doing: &str, err: &io::Error) -> c_int {
    let code = err.raw_os_error().unwrap_or(-1);
    if let Ok(mut seen) = SEEN_ERRORS.lock() {
        if seen.contains(&code) {
            return TGG_NET_ERR_SYSTEM;
        }
        if seen.len() < 16 {
            seen.push(code);
        }
    }
    eprintln!("net: {}: {}: {}", mod_name(mod_id), doing, err);
    TGG_NET_ERR_SYSTEM
}

// ---- Generational opaque socket table ----

struct SocketEntry {
    socket: Socket,
    mod_id: c_int,
    family: SocketFamily,
    is_stream: bool,
    up: AtomicBool,
}

struct Slot {
    generation: u32,
    entry: Option<Arc<SocketEntry>>,
}

struct SocketTable {
    slots: Vec<Slot>,
}

impl SocketTable {
    const fn new() -> Self {
        Self { slots: Vec::new() }
    }

    fn count_for_mod(&self, mod_id: c_int) -> usize {
        self.slots
            .iter()
            .filter(|s| s.entry.as_ref().is_some_and(|e| e.mod_id == mod_id))
            .count()
    }

    fn insert(&mut self, entry: Arc<SocketEntry>) -> *mut TggSocket {
        for (idx, slot) in self.slots.iter_mut().enumerate() {
            if slot.entry.is_none() {
                slot.entry = Some(entry);
                return encode_handle(idx, slot.generation);
            }
        }
        let idx = self.slots.len();
        self.slots.push(Slot {
            generation: 1,
            entry: Some(entry),
        });
        encode_handle(idx, 1)
    }

    fn get(&self, handle: *const TggSocket) -> Option<Arc<SocketEntry>> {
        let (idx, generation) = decode_handle(handle)?;
        let slot = self.slots.get(idx)?;
        if slot.generation != generation {
            return None;
        }
        slot.entry.as_ref().map(Arc::clone)
    }

    fn remove(&mut self, handle: *const TggSocket) -> Option<Arc<SocketEntry>> {
        let (idx, generation) = decode_handle(handle)?;
        let slot = self.slots.get_mut(idx)?;
        if slot.generation != generation {
            return None;
        }
        let taken = slot.entry.take();
        if taken.is_some() {
            slot.generation = next_generation(slot.generation);
        }
        taken
    }

    fn close_all(&mut self) -> Vec<Arc<SocketEntry>> {
        let mut closed = Vec::new();
        for slot in &mut self.slots {
            if let Some(entry) = slot.entry.take() {
                slot.generation = next_generation(slot.generation);
                closed.push(entry);
            }
        }
        closed
    }
}

fn next_generation(generation: u32) -> u32 {
    let next = generation.wrapping_add(1);
    if next == 0 { 1 } else { next }
}

#[cfg(target_pointer_width = "64")]
fn encode_handle(slot: usize, generation: u32) -> *mut TggSocket {
    debug_assert!(generation != 0);
    let raw = ((generation as usize) << 32) | ((slot + 1) & 0xFFFF_FFFF);
    ptr::without_provenance_mut(raw)
}

#[cfg(target_pointer_width = "64")]
fn decode_handle(ptr: *const TggSocket) -> Option<(usize, u32)> {
    let raw = ptr.addr();
    if raw == 0 {
        return None;
    }
    let generation = (raw >> 32) as u32;
    let slot_plus_1 = raw & 0xFFFF_FFFF;
    if generation == 0 || slot_plus_1 == 0 {
        return None;
    }
    Some((slot_plus_1 - 1, generation))
}

#[cfg(not(target_pointer_width = "64"))]
fn encode_handle(slot: usize, generation: u32) -> *mut TggSocket {
    let gen16 = (generation & 0xFFFF).max(1) as usize;
    let raw = (gen16 << 16) | ((slot + 1) & 0xFFFF);
    ptr::without_provenance_mut(raw)
}

#[cfg(not(target_pointer_width = "64"))]
fn decode_handle(ptr: *const TggSocket) -> Option<(usize, u32)> {
    let raw = ptr.addr();
    if raw == 0 {
        return None;
    }
    let generation = (raw >> 16) as u32;
    let slot_plus_1 = raw & 0xFFFF;
    if generation == 0 || slot_plus_1 == 0 {
        return None;
    }
    Some((slot_plus_1 - 1, generation))
}

static SOCKETS: Mutex<SocketTable> = Mutex::new(SocketTable::new());

thread_local! {
    static RX_BUF: RefCell<Box<[MaybeUninit<u8>]>> =
        RefCell::new(vec![MaybeUninit::uninit(); 65536].into_boxed_slice());
}

// ---- Monotonic clock, hostname, and root CA cache ----

static CLOCK_EPOCH: LazyLock<Instant> = LazyLock::new(Instant::now);

static HOST_NAME: OnceLock<CString> = OnceLock::new();

struct RootStore {
    _owned_ders: Vec<Box<[u8]>>,
    entries: Vec<TggNetCert>,
}

// Immutable after construction inside `OnceLock`.
unsafe impl Send for RootStore {}
unsafe impl Sync for RootStore {}

static TRUST_ROOTS: OnceLock<RootStore> = OnceLock::new();

fn load_trust_roots() -> &'static RootStore {
    TRUST_ROOTS.get_or_init(|| {
        let result = rustls_native_certs::load_native_certs();
        let mut owned_ders: Vec<Box<[u8]>> = Vec::with_capacity(result.certs.len());
        let mut entries: Vec<TggNetCert> = Vec::with_capacity(result.certs.len());
        for cert in result.certs {
            let bytes: Box<[u8]> = cert.as_ref().to_vec().into_boxed_slice();
            if bytes.is_empty() {
                continue;
            }
            entries.push(TggNetCert {
                der: bytes.as_ptr(),
                len: bytes.len(),
            });
            owned_ders.push(bytes);
        }
        if entries.is_empty() {
            if let Some(first_err) = result.errors.first() {
                eprintln!("net: error loading root certificates: {first_err}");
            }
            eprintln!("net: found no root certificates. Set SSL_CERT_FILE to a bundle.");
        }
        RootStore {
            _owned_ders: owned_ders,
            entries,
        }
    })
}

// ---- Dual-stack UDP bind helper ----

fn open_bound_udp(port: u16) -> Result<(Socket, SocketFamily), io::Error> {
    if let Ok(sock) = Socket::new(Domain::IPV6, Type::DGRAM, Some(Protocol::UDP))
        && sock.set_only_v6(false).is_ok()
    {
        let any6 = SockAddr::from(SocketAddrV6::new(Ipv6Addr::UNSPECIFIED, port, 0, 0));
        match sock.bind(&any6) {
            Ok(()) => return Ok((sock, SocketFamily::Ipv6)),
            Err(e) if sys::is_afnosupport_or_addrnotavail(&e) => {
                // Fall back to IPv4-only below
            }
            Err(e) => return Err(e),
        }
    }

    let sock = Socket::new(Domain::IPV4, Type::DGRAM, Some(Protocol::UDP))?;
    let any4 = SockAddr::from(SocketAddrV4::new(Ipv4Addr::UNSPECIFIED, port));
    sock.bind(&any4)?;
    Ok((sock, SocketFamily::Ipv4))
}

fn copy_cstr_truncated(src: &str, dst: &mut [c_char]) {
    if dst.is_empty() {
        return;
    }
    let max = dst.len() - 1;
    let mut len = src.len().min(max);
    while len > 0 && !src.is_char_boundary(len) {
        len -= 1;
    }
    for (i, &b) in src.as_bytes()[..len].iter().enumerate() {
        dst[i] = b as c_char;
    }
    dst[len] = 0;
}

// ---- Exported C ABI (mods/include/tgg/net.h + host_net_close_all) ----

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_open_(
    self_ptr: *const c_void,
    port: c_int,
    out: *mut *mut TggSocket,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let mod_id = mod_of(self_ptr);
        if !out.is_null() {
            unsafe { *out = ptr::null_mut() };
        }
        if in_simulation(mod_id) {
            return TGG_NET_ERR_SIMULATION;
        }
        if out.is_null() || !(0..=65535).contains(&port) {
            return TGG_NET_ERR_ARG;
        }
        {
            let Ok(table) = SOCKETS.lock() else {
                return TGG_NET_ERR_SYSTEM;
            };
            if table.count_for_mod(mod_id) >= TGG_NET_MAX_SOCKETS {
                eprintln!(
                    "net: {} already has {} sockets open, the most a mod can have",
                    mod_name(mod_id),
                    TGG_NET_MAX_SOCKETS
                );
                return TGG_NET_ERR_TOO_MANY;
            }
        }
        if sys::ensure_started().is_err() {
            return TGG_NET_ERR_SYSTEM;
        }
        let (sock, family) = match open_bound_udp(port as u16) {
            Ok(pair) => pair,
            Err(e) => {
                if sys::is_port_error(&e) {
                    return TGG_NET_ERR_PORT;
                }
                return system_error(mod_id, "opening a socket", &e);
            }
        };
        if let Err(e) = sock.set_nonblocking(true) {
            return system_error(mod_id, "making a socket non-blocking", &e);
        }
        sys::configure_udp_socket(&sock);

        let entry = Arc::new(SocketEntry {
            socket: sock,
            mod_id,
            family,
            is_stream: false,
            up: AtomicBool::new(false),
        });

        let Ok(mut table) = SOCKETS.lock() else {
            return TGG_NET_ERR_SYSTEM;
        };
        if table.count_for_mod(mod_id) >= TGG_NET_MAX_SOCKETS {
            eprintln!(
                "net: {} already has {} sockets open, the most a mod can have",
                mod_name(mod_id),
                TGG_NET_MAX_SOCKETS
            );
            return TGG_NET_ERR_TOO_MANY;
        }
        let handle = table.insert(entry);
        unsafe { *out = handle };
        TGG_NET_OK
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_close(sock: *mut TggSocket) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if sock.is_null() {
            return;
        }
        // Closing takes nothing from the network, so simulation code may too.
        let removed = SOCKETS.lock().ok().and_then(|mut t| t.remove(sock));
        drop(removed);
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn host_net_close_all() {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let closed = SOCKETS
            .lock()
            .ok()
            .map(|mut t| t.close_all())
            .unwrap_or_default();
        drop(closed);
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_local_port(sock: *const TggSocket) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(entry) = SOCKETS.lock().ok().and_then(|t| t.get(sock)) else {
            return TGG_NET_ERR_ARG;
        };
        if in_simulation(entry.mod_id) {
            return TGG_NET_ERR_SIMULATION;
        }
        match entry.socket.local_addr() {
            Ok(sa) => match from_sockaddr(&sa) {
                Some(a) => a.port as c_int,
                None => TGG_NET_ERR_SYSTEM,
            },
            Err(e) => system_error(entry.mod_id, "reading a socket's port", &e),
        }
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_send(
    sock: *mut TggSocket,
    to: *const TggNetAddr,
    data: *const c_void,
    len: usize,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(entry) = SOCKETS.lock().ok().and_then(|t| t.get(sock)) else {
            return TGG_NET_ERR_ARG;
        };
        if entry.is_stream {
            return TGG_NET_ERR_ARG;
        }
        if in_simulation(entry.mod_id) {
            return TGG_NET_ERR_SIMULATION;
        }
        if to.is_null() || (data.is_null() && len != 0) {
            return TGG_NET_ERR_ARG;
        }
        if len > TGG_NET_MAX_DATAGRAM {
            return TGG_NET_ERR_TOO_BIG;
        }
        let dest = unsafe { *to };
        if dest.family != TGG_NET_IPV4 && dest.family != TGG_NET_IPV6 {
            return TGG_NET_ERR_ARG;
        }
        let Some(sa) = to_sockaddr(&dest, entry.family) else {
            return TGG_NET_ERR_UNREACHABLE;
        };
        let bytes: &[u8] = if len == 0 {
            &[]
        } else {
            unsafe { std::slice::from_raw_parts(data.cast::<u8>(), len) }
        };
        loop {
            match entry.socket.send_to(bytes, &sa) {
                Ok(_) => return TGG_NET_OK,
                Err(e) if e.kind() == io::ErrorKind::Interrupted => continue,
                Err(e) => {
                    if sys::is_full_error(&e) {
                        return TGG_NET_ERR_FULL;
                    }
                    if sys::is_msgsize_error(&e) {
                        return TGG_NET_ERR_TOO_BIG;
                    }
                    if sys::is_unreachable_error(&e) {
                        return TGG_NET_ERR_UNREACHABLE;
                    }
                    return system_error(entry.mod_id, "sending", &e);
                }
            }
        }
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_recv(
    sock: *mut TggSocket,
    buf: *mut c_void,
    cap: usize,
    from: *mut TggNetAddr,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(entry) = SOCKETS.lock().ok().and_then(|t| t.get(sock)) else {
            return TGG_NET_ERR_ARG;
        };
        if entry.is_stream {
            return TGG_NET_ERR_ARG;
        }
        if in_simulation(entry.mod_id) {
            return TGG_NET_ERR_SIMULATION;
        }
        if buf.is_null() && cap != 0 {
            return TGG_NET_ERR_ARG;
        }
        RX_BUF.with(|cell| {
            let mut rx = cell.borrow_mut();
            loop {
                match entry.socket.recv_from(&mut rx[..]) {
                    Ok((n, sa)) => {
                        let Some(sender) = from_sockaddr(&sa) else {
                            continue;
                        };
                        if !from.is_null() {
                            unsafe { *from = sender };
                        }
                        if n > cap {
                            return TGG_NET_ERR_TOO_BIG;
                        }
                        if n > 0 {
                            unsafe {
                                ptr::copy_nonoverlapping(
                                    rx.as_ptr().cast::<u8>(),
                                    buf.cast::<u8>(),
                                    n,
                                );
                            }
                        }
                        return n as c_int;
                    }
                    Err(e) => {
                        if e.kind() == io::ErrorKind::WouldBlock {
                            return TGG_NET_EMPTY;
                        }
                        if e.kind() == io::ErrorKind::Interrupted || sys::is_connreset_error(&e) {
                            continue;
                        }
                        return system_error(entry.mod_id, "receiving", &e);
                    }
                }
            }
        })
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_wait(sock: *mut TggSocket, timeout_ms: c_int) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(entry) = SOCKETS.lock().ok().and_then(|t| t.get(sock)) else {
            return TGG_NET_ERR_ARG;
        };
        if in_simulation(entry.mod_id) {
            return TGG_NET_ERR_SIMULATION;
        }
        let ms = if timeout_ms < 0 { 0 } else { timeout_ms as u64 };
        match sys::wait_readable(&entry.socket, ms) {
            Ok(ready) => ready as c_int,
            Err(e) => system_error(entry.mod_id, "waiting for a datagram", &e),
        }
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_resolve(
    host: *const c_char,
    default_port: c_int,
    out: *mut TggNetAddr,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        if !out.is_null() {
            unsafe { *out = TggNetAddr::default() };
        }
        if in_simulation(-1) {
            return TGG_NET_ERR_SIMULATION;
        }
        if host.is_null() || out.is_null() {
            return TGG_NET_ERR_ARG;
        }
        let Ok(text) = unsafe { CStr::from_ptr(host) }.to_str() else {
            return TGG_NET_ERR_ARG;
        };
        if sys::ensure_started().is_err() {
            return TGG_NET_ERR_SYSTEM;
        }
        let out_ref = unsafe { &mut *out };
        addr::ok_or_err(resolve_host(text, default_port), out_ref)
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_addr_format(
    addr_ptr: *const TggNetAddr,
    buf: *mut c_char,
    size: usize,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let addr_opt = if addr_ptr.is_null() {
            None
        } else {
            Some(unsafe { &*addr_ptr })
        };
        let text = format_addr(addr_opt);
        if !buf.is_null() && size > 0 {
            let copy_len = text.len().min(size - 1);
            unsafe {
                ptr::copy_nonoverlapping(text.as_ptr(), buf.cast::<u8>(), copy_len);
                *buf.cast::<u8>().add(copy_len) = 0;
            }
        }
        text.len() as c_int
    }))
    .unwrap_or(0)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_addr_equal(
    a: *const TggNetAddr,
    b: *const TggNetAddr,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        if a.is_null() || b.is_null() {
            return 0;
        }
        let (a_ref, b_ref) = unsafe { (&*a, &*b) };
        addr_equal(a_ref, b_ref) as c_int
    }))
    .unwrap_or(0)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_interfaces(out: *mut TggNetInterface, max: c_int) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        if in_simulation(-1) {
            return TGG_NET_ERR_SIMULATION;
        }
        if max < 0 || (out.is_null() && max != 0) {
            return TGG_NET_ERR_ARG;
        }
        if sys::ensure_started().is_err() {
            return TGG_NET_ERR_SYSTEM;
        }
        let ifaces = match if_addrs::get_if_addrs() {
            Ok(list) => list,
            Err(e) => return system_error(-1, "listing this machine's addresses", &e),
        };
        let mut count: c_int = 0;
        for iface in ifaces {
            if !iface.is_oper_up() {
                continue;
            }
            let mut entry = TggNetInterface {
                name: [0; 64],
                addr: TggNetAddr::default(),
                prefix: 0,
                flags: if iface.is_loopback() {
                    TGG_NET_IF_LOOPBACK
                } else {
                    0
                },
                reserved: [0; 4],
            };
            #[cfg(windows)]
            let name_str = if iface.name.is_empty() {
                &iface.adapter_name
            } else {
                &iface.name
            };
            #[cfg(not(windows))]
            let name_str = &iface.name;
            copy_cstr_truncated(name_str, &mut entry.name);

            match &iface.addr {
                if_addrs::IfAddr::V4(v4) => {
                    entry.addr.family = TGG_NET_IPV4;
                    entry.addr.port = 0;
                    entry.addr.ip[..4].copy_from_slice(&v4.ip.octets());
                    entry.prefix = v4.prefixlen as c_int;
                }
                if_addrs::IfAddr::V6(v6) => {
                    entry.addr.family = TGG_NET_IPV6;
                    entry.addr.port = 0;
                    entry.addr.ip.copy_from_slice(&v6.ip.octets());
                    entry.addr.scope = if v6.is_link_local() {
                        iface.index.unwrap_or(0)
                    } else {
                        0
                    };
                    entry.prefix = v6.prefixlen as c_int;
                }
            }

            if count < max {
                unsafe { *out.add(count as usize) = entry };
            }
            count = count.saturating_add(1);
        }
        count
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_host_name() -> *const c_char {
    catch_unwind(AssertUnwindSafe(|| {
        if in_simulation(-1) {
            return c"".as_ptr();
        }
        let cached = HOST_NAME.get_or_init(|| {
            let name = sys::host_name();
            CString::new(name).unwrap_or_default()
        });
        cached.as_ptr()
    }))
    .unwrap_or_else(|_| c"".as_ptr())
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_time_ms() -> f64 {
    catch_unwind(AssertUnwindSafe(|| {
        if in_simulation(-1) {
            return 0.0;
        }
        // Offset by 1.0ms so the very first call is strictly > 0.0 even on
        // coarse timers, matching CLOCK_MONOTONIC / QPC uptime semantics.
        1.0 + CLOCK_EPOCH.elapsed().as_secs_f64() * 1000.0
    }))
    .unwrap_or(0.0)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_error(code: c_int) -> *const c_char {
    let msg = match code {
        TGG_NET_OK => c"no error",
        TGG_NET_EMPTY => c"nothing waiting",
        TGG_NET_ERR_ARG => c"not a usable socket, port or address",
        TGG_NET_ERR_NOT_FOUND => c"no such host",
        TGG_NET_ERR_PORT => c"the port is in use or not allowed",
        TGG_NET_ERR_TOO_MANY => c"too many sockets open",
        TGG_NET_ERR_SIMULATION => c"not allowed in simulation code",
        TGG_NET_ERR_UNREACHABLE => c"no way to that address from this machine",
        TGG_NET_ERR_TOO_BIG => c"the datagram is too big",
        TGG_NET_ERR_FULL => c"the send queue is full",
        TGG_NET_ERR_SYSTEM => c"the system refused (see the log)",
        TGG_NET_CLOSED => c"the other end closed the connection",
        TGG_NET_ERR_REFUSED => c"nobody took the connection, or it was cut",
        _ => c"unknown error",
    };
    msg.as_ptr()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_connect_(
    self_ptr: *const c_void,
    addr_ptr: *const TggNetAddr,
    out: *mut *mut TggSocket,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let mod_id = mod_of(self_ptr);
        if !out.is_null() {
            unsafe { *out = ptr::null_mut() };
        }
        if in_simulation(mod_id) {
            return TGG_NET_ERR_SIMULATION;
        }
        if out.is_null() || addr_ptr.is_null() {
            return TGG_NET_ERR_ARG;
        }
        let dest = unsafe { *addr_ptr };
        if dest.port == 0 || (dest.family != TGG_NET_IPV4 && dest.family != TGG_NET_IPV6) {
            return TGG_NET_ERR_ARG;
        }
        {
            let Ok(table) = SOCKETS.lock() else {
                return TGG_NET_ERR_SYSTEM;
            };
            if table.count_for_mod(mod_id) >= TGG_NET_MAX_SOCKETS {
                eprintln!(
                    "net: {} already has {} sockets open, the most a mod can have",
                    mod_name(mod_id),
                    TGG_NET_MAX_SOCKETS
                );
                return TGG_NET_ERR_TOO_MANY;
            }
        }
        if sys::ensure_started().is_err() {
            return TGG_NET_ERR_SYSTEM;
        }

        let (domain, family) = if dest.family == TGG_NET_IPV6 {
            (Domain::IPV6, SocketFamily::Ipv6)
        } else {
            (Domain::IPV4, SocketFamily::Ipv4)
        };
        let sock = match Socket::new(domain, Type::STREAM, Some(Protocol::TCP)) {
            Ok(s) => s,
            Err(e) => {
                if sys::is_afnosupport(&e) {
                    return TGG_NET_ERR_UNREACHABLE;
                }
                return system_error(mod_id, "opening a connection", &e);
            }
        };
        if let Err(e) = sock.set_nonblocking(true) {
            return system_error(mod_id, "making a connection non-blocking", &e);
        }
        sys::configure_tcp_socket(&sock);

        let Some(sa) = to_sockaddr(&dest, family) else {
            return TGG_NET_ERR_ARG;
        };
        let connected_now = match sock.connect(&sa) {
            Ok(()) => true,
            Err(e) if sys::is_connect_pending(&e) => false,
            Err(e) => {
                if sys::is_unreachable_error(&e) {
                    return TGG_NET_ERR_UNREACHABLE;
                }
                return TGG_NET_ERR_REFUSED;
            }
        };

        let entry = Arc::new(SocketEntry {
            socket: sock,
            mod_id,
            family,
            is_stream: true,
            up: AtomicBool::new(connected_now),
        });

        let Ok(mut table) = SOCKETS.lock() else {
            return TGG_NET_ERR_SYSTEM;
        };
        if table.count_for_mod(mod_id) >= TGG_NET_MAX_SOCKETS {
            eprintln!(
                "net: {} already has {} sockets open, the most a mod can have",
                mod_name(mod_id),
                TGG_NET_MAX_SOCKETS
            );
            return TGG_NET_ERR_TOO_MANY;
        }
        let handle = table.insert(entry);
        unsafe { *out = handle };
        TGG_NET_OK
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_connected(sock: *mut TggSocket) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(entry) = SOCKETS.lock().ok().and_then(|t| t.get(sock)) else {
            return TGG_NET_ERR_ARG;
        };
        if !entry.is_stream {
            return TGG_NET_ERR_ARG;
        }
        if in_simulation(entry.mod_id) {
            return TGG_NET_ERR_SIMULATION;
        }
        if entry.up.load(Ordering::Acquire) {
            return 1;
        }
        match sys::poll_connected(&entry.socket) {
            Ok(sys::ConnectPoll::Pending) => 0,
            Ok(sys::ConnectPoll::Ready) => {
                entry.up.store(true, Ordering::Release);
                1
            }
            Ok(sys::ConnectPoll::Refused) => TGG_NET_ERR_REFUSED,
            Err(e) => system_error(entry.mod_id, "checking a connection", &e),
        }
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_write(
    sock: *mut TggSocket,
    data: *const c_void,
    mut len: usize,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(entry) = SOCKETS.lock().ok().and_then(|t| t.get(sock)) else {
            return TGG_NET_ERR_ARG;
        };
        if !entry.is_stream || (data.is_null() && len != 0) {
            return TGG_NET_ERR_ARG;
        }
        if in_simulation(entry.mod_id) {
            return TGG_NET_ERR_SIMULATION;
        }
        if len > (1usize << 30) {
            len = 1usize << 30;
        }
        let bytes: &[u8] = if len == 0 {
            &[]
        } else {
            unsafe { std::slice::from_raw_parts(data.cast::<u8>(), len) }
        };
        match sys::send_stream(&entry.socket, bytes) {
            Ok(n) => {
                if n > 0 {
                    entry.up.store(true, Ordering::Release);
                }
                n as c_int
            }
            Err(e) => {
                if sys::is_notconn_error(&e)
                    || sys::is_full_error(&e)
                    || e.kind() == io::ErrorKind::Interrupted
                {
                    return TGG_NET_ERR_FULL;
                }
                TGG_NET_ERR_REFUSED
            }
        }
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_read(
    sock: *mut TggSocket,
    buf: *mut c_void,
    mut cap: usize,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(entry) = SOCKETS.lock().ok().and_then(|t| t.get(sock)) else {
            return TGG_NET_ERR_ARG;
        };
        if !entry.is_stream || (buf.is_null() && cap != 0) {
            return TGG_NET_ERR_ARG;
        }
        if in_simulation(entry.mod_id) {
            return TGG_NET_ERR_SIMULATION;
        }
        if cap > (1usize << 30) {
            cap = 1usize << 30;
        }
        if cap == 0 {
            return TGG_NET_EMPTY;
        }
        let dst = unsafe { std::slice::from_raw_parts_mut(buf.cast::<MaybeUninit<u8>>(), cap) };
        match entry.socket.recv(dst) {
            Ok(0) => TGG_NET_CLOSED,
            Ok(n) => {
                entry.up.store(true, Ordering::Release);
                n as c_int
            }
            Err(e) => {
                if sys::is_notconn_error(&e)
                    || e.kind() == io::ErrorKind::WouldBlock
                    || e.kind() == io::ErrorKind::Interrupted
                {
                    return TGG_NET_EMPTY;
                }
                TGG_NET_ERR_REFUSED
            }
        }
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_random(buf: *mut c_void, len: usize) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        if buf.is_null() && len != 0 {
            return TGG_NET_ERR_ARG;
        }
        if in_simulation(-1) {
            return TGG_NET_ERR_SIMULATION;
        }
        if len == 0 {
            return TGG_NET_OK;
        }
        let dst = unsafe { std::slice::from_raw_parts_mut(buf.cast::<MaybeUninit<u8>>(), len) };
        match getrandom::fill_uninit(dst) {
            Ok(_) => TGG_NET_OK,
            Err(e) => {
                let io_err = io::Error::other(e.to_string());
                system_error(-1, "reading secure random bytes", &io_err)
            }
        }
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_net_trust_roots(out: *mut *const TggNetCert) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        if out.is_null() {
            return TGG_NET_ERR_ARG;
        }
        unsafe { *out = ptr::null() };
        if in_simulation(-1) {
            return TGG_NET_ERR_SIMULATION;
        }
        let store = load_trust_roots();
        if store.entries.is_empty() {
            return 0;
        }
        unsafe { *out = store.entries.as_ptr() };
        store.entries.len() as c_int
    }))
    .unwrap_or(TGG_NET_ERR_SYSTEM)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpListener;
    use std::sync::Mutex as StdMutex;

    // Serialize FFI tests that touch the global socket table or hooks.
    static TEST_LOCK: StdMutex<()> = StdMutex::new(());

    #[test]
    fn generational_handle_rejects_aba_reuse() {
        let _guard = TEST_LOCK.lock().unwrap();
        unsafe { host_net_close_all() };

        let mut s1: *mut TggSocket = ptr::null_mut();
        assert_eq!(unsafe { tgg_net_open_(ptr::null(), 0, &mut s1) }, TGG_NET_OK);
        assert!(!s1.is_null());
        let port1 = unsafe { tgg_net_local_port(s1) };
        assert!(port1 > 0);

        // Close s1; slot 0's generation bumps.
        unsafe { tgg_net_close(s1) };
        assert_eq!(unsafe { tgg_net_local_port(s1) }, TGG_NET_ERR_ARG);

        // Open s2; reuses slot 0 with a new generation.
        let mut s2: *mut TggSocket = ptr::null_mut();
        assert_eq!(unsafe { tgg_net_open_(ptr::null(), 0, &mut s2) }, TGG_NET_OK);
        assert!(!s2.is_null());
        assert_ne!(s1, s2, "reused slot must carry a distinct generational handle");

        // Stale handle s1 MUST be rejected and MUST NOT close s2!
        assert_eq!(unsafe { tgg_net_local_port(s1) }, TGG_NET_ERR_ARG);
        unsafe { tgg_net_close(s1) };
        assert!(unsafe { tgg_net_local_port(s2) } > 0);

        unsafe { host_net_close_all() };
        assert_eq!(unsafe { tgg_net_local_port(s2) }, TGG_NET_ERR_ARG);
    }

    #[test]
    fn udp_nonblocking_roundtrip() {
        let _guard = TEST_LOCK.lock().unwrap();
        unsafe { host_net_close_all() };

        let mut a: *mut TggSocket = ptr::null_mut();
        let mut b: *mut TggSocket = ptr::null_mut();
        assert_eq!(unsafe { tgg_net_open_(ptr::null(), 0, &mut a) }, TGG_NET_OK);
        assert_eq!(unsafe { tgg_net_open_(ptr::null(), 0, &mut b) }, TGG_NET_OK);
        let port_a = unsafe { tgg_net_local_port(a) };
        let port_b = unsafe { tgg_net_local_port(b) };
        assert!(port_a > 0 && port_b > 0 && port_a != port_b);

        let mut buf = [0u8; 64];
        let mut from = TggNetAddr::default();
        assert_eq!(
            unsafe { tgg_net_recv(b, buf.as_mut_ptr().cast(), buf.len(), &mut from) },
            TGG_NET_EMPTY
        );

        let mut dest = TggNetAddr::default();
        assert_eq!(
            unsafe { tgg_net_resolve(c"127.0.0.1".as_ptr(), port_b, &mut dest) },
            TGG_NET_OK
        );
        let payload = b"ping-rust";
        assert_eq!(
            unsafe { tgg_net_send(a, &dest, payload.as_ptr().cast(), payload.len()) },
            TGG_NET_OK
        );
        assert_eq!(unsafe { tgg_net_wait(b, 2000) }, 1);
        let n = unsafe { tgg_net_recv(b, buf.as_mut_ptr().cast(), buf.len(), &mut from) };
        assert_eq!(n, payload.len() as c_int);
        assert_eq!(&buf[..payload.len()], payload);
        assert_eq!(from.family, TGG_NET_IPV4);
        assert_eq!(from.port, port_a as u16);

        unsafe { host_net_close_all() };
    }

    #[test]
    fn tcp_nonblocking_roundtrip() {
        let _guard = TEST_LOCK.lock().unwrap();
        unsafe { host_net_close_all() };

        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let port = listener.local_addr().unwrap().port();

        let mut to = TggNetAddr::default();
        assert_eq!(
            unsafe { tgg_net_resolve(c"127.0.0.1".as_ptr(), port as c_int, &mut to) },
            TGG_NET_OK
        );

        let mut sock: *mut TggSocket = ptr::null_mut();
        assert_eq!(unsafe { tgg_net_connect_(ptr::null(), &to, &mut sock) }, TGG_NET_OK);

        let deadline = Instant::now() + std::time::Duration::from_secs(2);
        let mut up = 0;
        while up == 0 && Instant::now() < deadline {
            up = unsafe { tgg_net_connected(sock) };
        }
        assert_eq!(up, 1);

        let (mut peer, _) = listener.accept().unwrap();
        assert_eq!(unsafe { tgg_net_write(sock, b"hello".as_ptr().cast(), 5) }, 5);
        let mut rbuf = [0u8; 5];
        peer.read_exact(&mut rbuf).unwrap();
        assert_eq!(&rbuf, b"hello");

        peer.write_all(b"world").unwrap();
        let mut got = [0u8; 16];
        let mut n = TGG_NET_EMPTY;
        while n == TGG_NET_EMPTY && Instant::now() < deadline {
            n = unsafe { tgg_net_read(sock, got.as_mut_ptr().cast(), got.len()) };
        }
        assert_eq!(n, 5);
        assert_eq!(&got[..5], b"world");

        drop(peer);
        let mut eof = TGG_NET_EMPTY;
        while eof == TGG_NET_EMPTY && Instant::now() < deadline {
            eof = unsafe { tgg_net_read(sock, got.as_mut_ptr().cast(), got.len()) };
        }
        assert_eq!(eof, TGG_NET_CLOSED);

        unsafe { tgg_net_close(sock) };
    }

    #[test]
    fn trust_roots_and_random_and_interfaces() {
        let _guard = TEST_LOCK.lock().unwrap();

        let mut a = [0u8; 32];
        let mut b = [0u8; 32];
        assert_eq!(unsafe { tgg_net_random(a.as_mut_ptr().cast(), a.len()) }, TGG_NET_OK);
        assert_eq!(unsafe { tgg_net_random(b.as_mut_ptr().cast(), b.len()) }, TGG_NET_OK);
        assert_ne!(a, b);
        assert_ne!(a, [0u8; 32]);

        let mut roots: *const TggNetCert = ptr::null();
        let n_roots = unsafe { tgg_net_trust_roots(&mut roots) };
        assert!(n_roots > 0, "expected OS root certificates, got {n_roots}");
        assert!(!roots.is_null());
        for i in 0..(n_roots as usize) {
            let cert = unsafe { *roots.add(i) };
            assert!(cert.len > 100);
            assert_eq!(unsafe { *cert.der }, 0x30);
        }

        let total = unsafe { tgg_net_interfaces(ptr::null_mut(), 0) };
        assert!(total >= 1);
        let mut list = vec![
            TggNetInterface {
                name: [0; 64],
                addr: TggNetAddr::default(),
                prefix: 0,
                flags: 0,
                reserved: [0; 4],
            };
            total as usize
        ];
        let got = unsafe { tgg_net_interfaces(list.as_mut_ptr(), list.len() as c_int) };
        assert_eq!(got, total);
        assert!(list.iter().any(|i| (i.flags & TGG_NET_IF_LOOPBACK) != 0));
    }

    #[test]
    fn simulation_guard_and_addr_helpers() {
        let _guard = TEST_LOCK.lock().unwrap();
        let in_sim = std::sync::atomic::AtomicI32::new(1);
        unsafe { tgg_net_set_hooks(in_sim.as_ptr(), None, None) };

        let mut sock: *mut TggSocket = ptr::null_mut();
        assert_eq!(
            unsafe { tgg_net_open_(ptr::null(), 0, &mut sock) },
            TGG_NET_ERR_SIMULATION
        );
        assert_eq!(unsafe { tgg_net_time_ms() }, 0.0);
        assert_eq!(unsafe { CStr::from_ptr(tgg_net_host_name()) }.to_str().unwrap(), "");

        in_sim.store(0, Ordering::SeqCst);
        assert!(unsafe { tgg_net_time_ms() } > 0.0);
        unsafe { tgg_net_set_hooks(ptr::null(), None, None) };

        let mut a = TggNetAddr::default();
        assert_eq!(
            unsafe { tgg_net_resolve(c"[fe80::1%3]:51000".as_ptr(), 0, &mut a) },
            TGG_NET_OK
        );
        assert_eq!(a.family, TGG_NET_IPV6);
        assert_eq!(a.port, 51000);
        assert_eq!(a.scope, 3);
        let mut text = [0 as c_char; 64];
        let n = unsafe { tgg_net_addr_format(&a, text.as_mut_ptr(), text.len()) };
        assert_eq!(n, 17);
        assert_eq!(
            unsafe { CStr::from_ptr(text.as_ptr()) }.to_str().unwrap(),
            "[fe80::1%3]:51000"
        );
    }
}
