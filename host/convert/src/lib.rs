//! The C interface to the converter (`tgg_convert.h`).

pub mod mep2 {
    melee_status::export_c_api!();
}

use melee_dat::{
    pack::{self, Pack},
    project::{NativeArchive, Project},
};
use sha2::{Digest, Sha256};
use tgg_hsd::safety::{SafetyVerdict, check_archive, check_costume};
use std::{
    ffi::{CStr, c_char, c_void},
    fs,
    panic::{AssertUnwindSafe, catch_unwind},
    path::Path,
    slice,
    sync::Mutex,
};

pub struct TggConvert {
    project: Project,
    fingerprint: u64,
}

pub struct TggPack(Mutex<Pack>);

#[repr(C)]
pub struct TggQuality {
    raw_relocs: u64,
    interior: u64,
    unrelocated: u64,
    ambiguous_unions: u64,
    overlaps: u64,
    untyped_bytes: u64,
}

type ArchiveFn = unsafe extern "C" fn(
    user: *mut c_void,
    name: *const c_char,
    hash: u64,
    disc_size: u32,
    native: *const u8,
    native_size: usize,
    quality: *const TggQuality,
);

/// Copy `message` into the caller's buffer, cut to fit.
unsafe fn report(err: *mut c_char, len: usize, message: &str) {
    if err.is_null() || len == 0 {
        return;
    }
    let mut n = message.len().min(len - 1);
    while !message.is_char_boundary(n) {
        n -= 1;
    }
    unsafe {
        std::ptr::copy_nonoverlapping(message.as_ptr(), err.cast::<u8>(), n);
        *err.add(n) = 0;
    }
}

unsafe fn path<'a>(p: *const c_char) -> &'a Path {
    Path::new(unsafe { CStr::from_ptr(p) }.to_str().unwrap_or_default())
}

/// What a panic carried, for a message.
fn panic_message(payload: &(dyn std::any::Any + Send)) -> String {
    payload
        .downcast_ref::<&str>()
        .map(|s| (*s).to_owned())
        .or_else(|| payload.downcast_ref::<String>().cloned())
        .unwrap_or_else(|| "unknown panic".to_owned())
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_convert_open(
    types_path: *const c_char,
    symbols_path: *const c_char,
    err: *mut c_char,
    err_len: usize,
) -> *mut TggConvert {
    let opened = unsafe { Project::open(path(types_path), path(symbols_path)) };
    match opened {
        Ok((project, fingerprint)) => {
            Box::into_raw(Box::new(TggConvert { project, fingerprint }))
        }
        Err(e) => {
            unsafe { report(err, err_len, &format!("{e:#}")) };
            std::ptr::null_mut()
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_convert_close(ctx: *mut TggConvert) {
    if !ctx.is_null() {
        drop(unsafe { Box::from_raw(ctx) });
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_convert_version() -> u32 {
    pack::CONVERTER_VERSION
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_convert_fingerprint(ctx: *const TggConvert) -> u64 {
    unsafe { &*ctx }.fingerprint
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_convert_file(
    ctx: *const TggConvert,
    name: *const c_char,
    bytes: *const u8,
    len: usize,
    callback: ArchiveFn,
    user: *mut c_void,
    err: *mut c_char,
    err_len: usize,
) -> i64 {
    let ctx = unsafe { &*ctx };
    let name = unsafe { CStr::from_ptr(name) }.to_string_lossy().into_owned();
    let bytes = unsafe { slice::from_raw_parts(bytes, len) };
    let converted = catch_unwind(AssertUnwindSafe(|| {
        ctx.project.convert_file(&name, bytes)
    }));
    let archives: Vec<NativeArchive> = match converted {
        Ok(Ok(archives)) => archives,
        Ok(Err(e)) => {
            unsafe { report(err, err_len, &format!("{e:#}")) };
            return -1;
        }
        Err(payload) => {
            let message =
                format!("{name}: conversion panicked: {}", panic_message(&*payload));
            unsafe { report(err, err_len, &message) };
            return -1;
        }
    };
    for a in &archives {
        let q = TggQuality {
            raw_relocs: a.quality.raw_relocs,
            interior: a.quality.interior,
            unrelocated: a.quality.unrelocated,
            ambiguous_unions: a.quality.ambiguous_unions,
            overlaps: a.quality.overlaps,
            untyped_bytes: a.quality.untyped_bytes,
        };
        let archive_name = std::ffi::CString::new(a.name.replace('\0', "?"))
            .unwrap_or_default();
        unsafe {
            callback(
                user,
                archive_name.as_ptr(),
                a.hash,
                a.disc_size,
                a.bytes.as_ptr(),
                a.bytes.len(),
                &q,
            );
        }
    }
    archives.len() as i64
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_convert_is_archive_name(name: *const c_char) -> bool {
    melee_dat::project::is_archive_file(&unsafe { CStr::from_ptr(name) }.to_string_lossy())
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_hash(bytes: *const u8, len: usize) -> u64 {
    pack::hash(unsafe { slice::from_raw_parts(bytes, len) })
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_sha256_hex(
    bytes: *const u8,
    len: usize,
    out: *mut c_char,
) {
    let digest = Sha256::digest(unsafe { slice::from_raw_parts(bytes, len) });
    let mut text = String::with_capacity(65);
    for b in digest {
        text.push_str(&format!("{b:02x}"));
    }
    unsafe { report(out, 65, &text) };
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_pack_new() -> *mut TggPack {
    Box::into_raw(Box::new(TggPack(Mutex::new(Pack::default()))))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_pack_free(pack: *mut TggPack) {
    if !pack.is_null() {
        drop(unsafe { Box::from_raw(pack) });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_pack_add(
    pack: *mut TggPack,
    name: *const c_char,
    hash: u64,
    disc_size: u32,
    native: *const u8,
    native_size: usize,
) {
    let name = unsafe { CStr::from_ptr(name) }.to_string_lossy();
    let bytes = unsafe { slice::from_raw_parts(native, native_size) }.to_vec();
    let pack = unsafe { &*pack };
    pack.0
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .add(&name, hash, disc_size, bytes);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_pack_count(pack: *const TggPack) -> usize {
    unsafe { &*pack }
        .0
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .len()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_pack_write(
    pack: *const TggPack,
    ctx: *const TggConvert,
    out: *const c_char,
    err: *mut c_char,
    err_len: usize,
) -> bool {
    let bytes = unsafe { &*pack }
        .0
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .to_bytes(unsafe { &*ctx }.fingerprint);
    let out = unsafe { path(out) };
    // Written beside the pack and renamed over it, so a game that has the
    // old one mapped keeps it. The name is this process's own: two games
    // making the pack at once would otherwise write into one file.
    let mut temporary = out.as_os_str().to_owned();
    temporary.push(format!(".{}.tmp", std::process::id()));
    let temporary = Path::new(&temporary);
    let written = fs::write(temporary, &bytes).and_then(|()| {
        fs::rename(temporary, out).or_else(|e| {
            // Windows won't replace a pack another game has mapped. The pack
            // is named after the converter and its types, so one there already
            // is the same pack another game just made: use that one.
            if out.exists() {
                let _ = fs::remove_file(temporary);
                Ok(())
            } else {
                Err(e)
            }
        })
    });
    match written {
        Ok(()) => true,
        Err(e) => {
            let _ = fs::remove_file(temporary);
            unsafe {
                report(err, err_len, &format!("{}: {e}", out.display()))
            };
            false
        }
    }
}

fn format_safety_reason(reason: &str, path: Option<&str>) -> String {
    match path {
        Some(path) => format!("{path} ({reason})"),
        None => reason.to_owned(),
    }
}

/// 1: the mod's costume differs from the disc's only in what cannot affect
/// play. 0: it may affect play (`why` says what differs). -1: the disc's file
/// isn't a costume.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_costume_check(
    vanilla: *const u8,
    vanilla_len: usize,
    modded: *const u8,
    modded_len: usize,
    why: *mut c_char,
    why_len: usize,
) -> i32 {
    let vanilla = unsafe { slice::from_raw_parts(vanilla, vanilla_len) };
    let modded = unsafe { slice::from_raw_parts(modded, modded_len) };
    let verdict = catch_unwind(AssertUnwindSafe(|| check_costume(vanilla, modded)))
        .unwrap_or_else(|_| SafetyVerdict::Gameplay {
            reason: "layout (unreadable)".to_owned(),
            path: None,
        });
    match verdict {
        SafetyVerdict::Cosmetic => 1,
        SafetyVerdict::Gameplay { reason, path } => {
            let msg = match path {
                Some(path) => format!("{reason} ({path})"),
                None => reason,
            };
            unsafe { report(why, why_len, &msg) };
            0
        }
        SafetyVerdict::NotApplicable => -1,
    }
}

/// 1: the mod's stage, effect or HUD file differs from the disc's file
/// `name` (`vanilla`) only in what cannot affect play. 0: it may affect play
/// (`why` says what differs).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_looks_check(
    _ctx: *const TggConvert,
    _name: *const c_char,
    vanilla: *const u8,
    vanilla_len: usize,
    modded: *const u8,
    modded_len: usize,
    why: *mut c_char,
    why_len: usize,
) -> i32 {
    let vanilla = unsafe { slice::from_raw_parts(vanilla, vanilla_len) };
    let modded = unsafe { slice::from_raw_parts(modded, modded_len) };
    let verdict = catch_unwind(AssertUnwindSafe(|| check_archive(vanilla, modded)))
        .unwrap_or_else(|_| SafetyVerdict::Gameplay {
            reason: "layout (unreadable)".to_owned(),
            path: None,
        });
    match verdict {
        SafetyVerdict::Cosmetic => 1,
        SafetyVerdict::Gameplay { reason, path } => {
            let msg = format_safety_reason(&reason, path.as_deref());
            unsafe { report(why, why_len, &msg) };
            0
        }
        SafetyVerdict::NotApplicable => {
            unsafe { report(why, why_len, "layout (not applicable)") };
            0
        }
    }
}
