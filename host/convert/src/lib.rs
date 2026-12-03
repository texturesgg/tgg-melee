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

unsafe fn path<'a>(p: *const c_char) -> Option<&'a Path> {
    if p.is_null() {
        return None;
    }
    Some(Path::new(
        unsafe { CStr::from_ptr(p) }.to_str().unwrap_or_default(),
    ))
}

unsafe fn c_slice<'a>(ptr: *const u8, len: usize) -> Option<&'a [u8]> {
    if len == 0 {
        Some(&[])
    } else if ptr.is_null() {
        None
    } else {
        Some(unsafe { slice::from_raw_parts(ptr, len) })
    }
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
    let (Some(types), Some(symbols)) = (unsafe { path(types_path) }, unsafe { path(symbols_path) })
    else {
        unsafe { report(err, err_len, "null path") };
        return std::ptr::null_mut();
    };
    let opened = Project::open(types, symbols);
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
    if ctx.is_null() {
        return 0;
    }
    unsafe { &*ctx }.fingerprint
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_convert_file(
    ctx: *const TggConvert,
    name: *const c_char,
    bytes: *const u8,
    len: usize,
    callback: Option<ArchiveFn>,
    user: *mut c_void,
    err: *mut c_char,
    err_len: usize,
) -> i64 {
    if ctx.is_null() || name.is_null() {
        unsafe { report(err, err_len, "null argument") };
        return -1;
    }
    let Some(callback) = callback else {
        unsafe { report(err, err_len, "null callback") };
        return -1;
    };
    let Some(bytes) = (unsafe { c_slice(bytes, len) }) else {
        unsafe { report(err, err_len, "null input buffer") };
        return -1;
    };
    let ctx = unsafe { &*ctx };
    let name = unsafe { CStr::from_ptr(name) }.to_string_lossy().into_owned();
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
    if name.is_null() {
        return false;
    }
    melee_dat::project::is_archive_file(&unsafe { CStr::from_ptr(name) }.to_string_lossy())
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_hash(bytes: *const u8, len: usize) -> u64 {
    let Some(bytes) = (unsafe { c_slice(bytes, len) }) else {
        return 0;
    };
    pack::hash(bytes)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_sha256_hex(
    bytes: *const u8,
    len: usize,
    out: *mut c_char,
) {
    if out.is_null() {
        return;
    }
    let Some(bytes) = (unsafe { c_slice(bytes, len) }) else {
        unsafe { report(out, 65, "") };
        return;
    };
    let digest = Sha256::digest(bytes);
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
    if pack.is_null() || name.is_null() {
        return;
    }
    let Some(bytes) = (unsafe { c_slice(native, native_size) }) else {
        return;
    };
    let name = unsafe { CStr::from_ptr(name) }.to_string_lossy();
    let bytes = bytes.to_vec();
    let pack = unsafe { &*pack };
    pack.0
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .add(&name, hash, disc_size, bytes);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_pack_count(pack: *const TggPack) -> usize {
    if pack.is_null() {
        return 0;
    }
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
    if pack.is_null() || ctx.is_null() {
        unsafe { report(err, err_len, "null argument") };
        return false;
    }
    let Some(out) = (unsafe { path(out) }) else {
        unsafe { report(err, err_len, "null output path") };
        return false;
    };
    let bytes = unsafe { &*pack }
        .0
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .to_bytes(unsafe { &*ctx }.fingerprint);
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
    let (Some(vanilla), Some(modded)) = (
        unsafe { c_slice(vanilla, vanilla_len) },
        unsafe { c_slice(modded, modded_len) },
    ) else {
        unsafe { report(why, why_len, "null buffer") };
        return 0;
    };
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
    let (Some(vanilla), Some(modded)) = (
        unsafe { c_slice(vanilla, vanilla_len) },
        unsafe { c_slice(modded, modded_len) },
    ) else {
        unsafe { report(why, why_len, "null buffer") };
        return 0;
    };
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ffi_null_guards_do_not_ub_or_panic() {
        let mut err = [0 as c_char; 128];
        unsafe {
            assert!(
                tgg_convert_open(std::ptr::null(), std::ptr::null(), err.as_mut_ptr(), err.len())
                    .is_null()
            );
            assert_eq!(tgg_convert_fingerprint(std::ptr::null()), 0);
            assert_eq!(
                tgg_convert_file(
                    std::ptr::null(),
                    std::ptr::null(),
                    std::ptr::null(),
                    0,
                    None,
                    std::ptr::null_mut(),
                    err.as_mut_ptr(),
                    err.len(),
                ),
                -1
            );
            assert!(!tgg_convert_is_archive_name(std::ptr::null()));
            assert_eq!(tgg_hash(std::ptr::null(), 0), pack::hash(&[]));
            assert_eq!(tgg_hash(std::ptr::null(), 16), 0);

            let mut hex = [0 as c_char; 65];
            tgg_sha256_hex(std::ptr::null(), 0, hex.as_mut_ptr());
            let empty_sha = CStr::from_ptr(hex.as_ptr()).to_str().unwrap();
            assert_eq!(
                empty_sha,
                "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
            );
            tgg_sha256_hex(std::ptr::null(), 8, hex.as_mut_ptr());
            assert_eq!(CStr::from_ptr(hex.as_ptr()).to_str().unwrap(), "");
            tgg_sha256_hex(std::ptr::null(), 0, std::ptr::null_mut());

            tgg_pack_add(std::ptr::null_mut(), std::ptr::null(), 0, 0, std::ptr::null(), 0);
            let pack = tgg_pack_new();
            tgg_pack_add(pack, c"empty".as_ptr(), 1, 0, std::ptr::null(), 0);
            assert_eq!(tgg_pack_count(pack), 1);
            tgg_pack_add(pack, c"bad".as_ptr(), 2, 16, std::ptr::null(), 16);
            assert_eq!(tgg_pack_count(pack), 1);
            assert_eq!(tgg_pack_count(std::ptr::null()), 0);
            assert!(!tgg_pack_write(
                pack,
                std::ptr::null(),
                std::ptr::null(),
                err.as_mut_ptr(),
                err.len(),
            ));
            tgg_pack_free(pack);

            assert_eq!(
                tgg_costume_check(
                    std::ptr::null(),
                    8,
                    std::ptr::null(),
                    0,
                    err.as_mut_ptr(),
                    err.len(),
                ),
                0
            );
            assert_eq!(
                tgg_looks_check(
                    std::ptr::null(),
                    std::ptr::null(),
                    std::ptr::null(),
                    8,
                    std::ptr::null(),
                    0,
                    err.as_mut_ptr(),
                    err.len(),
                ),
                0
            );
        }
    }
}
