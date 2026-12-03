// SPDX-License-Identifier: GPL-3.0-or-later
//! Host support library (`tgg-support`) for `tgg-melee`:
//! - CLI subprocess line streaming + JSON events for account & restart (`cli`)
//! - Small JSON extract/encode helpers for C host code (`json`)
//! - Content saves JSON load/save preserving unknown mods (`saves`)
//! - Port preferences JSON load/save (`prefs`)
//! - Cross-platform path resolution & directory creation (`paths`)
//! - NTSC 1.02 clean disc verification & overlay cache (`clean`)
//! - GX RGBA8 4x4 texture encoding via `gx-texture` (`gx_tex`)

pub mod clean;
pub mod cli;
pub mod gx_tex;
pub mod json;
pub mod paths;
pub mod prefs;
pub mod saves;

use std::{
    ffi::{CStr, CString, c_char},
    fs,
    io::{self, Write},
    path::{Path, PathBuf},
    sync::{
        Mutex, OnceLock,
        atomic::{AtomicU64, Ordering},
    },
};

/// Convert a nullable C string to `Option<String>` (lossy UTF-8).
pub(crate) unsafe fn cstr_to_opt(ptr: *const c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }
    Some(unsafe { CStr::from_ptr(ptr) }.to_string_lossy().into_owned())
}

/// Copy a UTF-8 string into a fixed C char buffer, truncating cleanly on a
/// UTF-8 character boundary and always NUL-terminating if `cap > 0`.
pub(crate) unsafe fn copy_cstr_utf8(dst: *mut c_char, cap: usize, src: &str) {
    if dst.is_null() || cap == 0 {
        return;
    }
    let clean: String;
    let s = if src.as_bytes().contains(&0) {
        clean = src.replace('\0', "");
        clean.as_str()
    } else {
        src
    };
    let mut n = s.len().min(cap - 1);
    while !s.is_char_boundary(n) {
        n -= 1;
    }
    unsafe {
        std::ptr::copy_nonoverlapping(s.as_ptr(), dst.cast::<u8>(), n);
        *dst.add(n) = 0;
    }
}

/// Intern a C string for the lifetime of the process so returned `const char*`
/// pointers remain valid across subsequent calls and environment changes.
pub(crate) fn intern_cstr(s: &str) -> *const c_char {
    static POOL: OnceLock<Mutex<Vec<CString>>> = OnceLock::new();
    let pool = POOL.get_or_init(|| Mutex::new(Vec::new()));
    let mut guard = pool.lock().unwrap_or_else(|e| e.into_inner());
    let sanitized = if s.as_bytes().contains(&0) {
        s.replace('\0', "")
    } else {
        s.to_owned()
    };
    if let Some(existing) = guard.iter().find(|c| c.as_bytes() == sanitized.as_bytes()) {
        return existing.as_ptr();
    }
    let cstr = CString::new(sanitized).unwrap_or_default();
    let ptr = cstr.as_ptr();
    guard.push(cstr);
    ptr
}

/// Atomically write `bytes` to `path` via a unique sibling temp file and rename.
/// Creates parent directories automatically.
pub(crate) fn write_file_atomic(path: &Path, bytes: &[u8]) -> io::Result<()> {
    if let Some(parent) = path.parent()
        && !parent.as_os_str().is_empty()
    {
        fs::create_dir_all(parent)?;
    }
    static COUNTER: AtomicU64 = AtomicU64::new(0);
    let seq = COUNTER.fetch_add(1, Ordering::Relaxed);
    let mut tmp_os = path.as_os_str().to_os_string();
    tmp_os.push(format!(".{}.{seq}.tmp", std::process::id()));
    let tmp = PathBuf::from(tmp_os);

    let write_res = (|| -> io::Result<()> {
        let mut f = fs::File::create(&tmp)?;
        f.write_all(bytes)?;
        f.flush()?;
        Ok(())
    })();

    if let Err(e) = write_res {
        let _ = fs::remove_file(&tmp);
        return Err(e);
    }

    if let Err(e) = fs::rename(&tmp, path) {
        #[cfg(windows)]
        {
            // Fallback if target exists and direct rename failed on Windows.
            if path.exists() {
                let _ = fs::remove_file(path);
                if fs::rename(&tmp, path).is_ok() {
                    return Ok(());
                }
            }
        }
        let _ = fs::remove_file(&tmp);
        return Err(e);
    }

    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn copy_cstr_utf8_truncates_on_char_boundary_and_strips_nul() {
        // "aé日" = 1 + 2 + 3 = 6 bytes
        let mut buf = [0 as c_char; 5]; // max 4 payload bytes + NUL -> must keep "aé" (3 bytes), not split '日'
        unsafe { copy_cstr_utf8(buf.as_mut_ptr(), buf.len(), "aé日") };
        let s = unsafe { CStr::from_ptr(buf.as_ptr()) }.to_str().unwrap();
        assert_eq!(s, "aé");

        let mut buf2 = [0 as c_char; 16];
        unsafe { copy_cstr_utf8(buf2.as_mut_ptr(), buf2.len(), "hi\0there") };
        let s2 = unsafe { CStr::from_ptr(buf2.as_ptr()) }.to_str().unwrap();
        assert_eq!(s2, "hithere");
    }
}
