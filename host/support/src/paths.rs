// SPDX-License-Identifier: GPL-3.0-or-later
//! Cross-platform path resolution and directory creation (`host/paths.c`).

use std::{
    env,
    ffi::c_char,
    fs,
    path::{Path, PathBuf},
};

use crate::{cstr_to_opt, intern_cstr};

fn env_non_empty(name: &str) -> Option<String> {
    env::var(name).ok().filter(|v| !v.is_empty())
}

fn home_dir() -> PathBuf {
    if let Some(h) = env_non_empty("HOME") {
        return PathBuf::from(h);
    }
    #[cfg(windows)]
    if let Some(h) = env_non_empty("USERPROFILE") {
        return PathBuf::from(h);
    }
    PathBuf::from(".")
}

/// Platform data directory without trailing separator:
/// `$XDG_DATA_HOME/tgg-melee`, else `%LOCALAPPDATA%\tgg-melee` (Windows),
/// `~/Library/Application Support/tgg-melee` (macOS), or
/// `~/.local/share/tgg-melee` (Linux/other).
pub fn data_dir_path() -> PathBuf {
    if let Some(xdg) = env_non_empty("XDG_DATA_HOME") {
        return PathBuf::from(xdg).join("tgg-melee");
    }
    #[cfg(windows)]
    if let Some(local) = env_non_empty("LOCALAPPDATA") {
        return PathBuf::from(local).join("tgg-melee");
    }
    #[cfg(target_os = "macos")]
    {
        return home_dir().join("Library/Application Support/tgg-melee");
    }
    #[cfg(not(target_os = "macos"))]
    {
        home_dir().join(".local/share/tgg-melee")
    }
}

pub fn data_dir_string_with_slash() -> String {
    let mut s = data_dir_path().to_string_lossy().into_owned();
    if !s.ends_with('/') && !s.ends_with('\\') {
        s.push('/');
    }
    s
}

pub fn data_dir_string_no_slash() -> String {
    let mut s = data_dir_path().to_string_lossy().into_owned();
    while s.len() > 1 && (s.ends_with('/') || s.ends_with('\\')) {
        #[cfg(windows)]
        if s.len() == 3 && s.as_bytes()[1] == b':' {
            break;
        }
        s.pop();
    }
    s
}

pub fn exe_dir() -> Option<PathBuf> {
    env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(Path::to_path_buf))
}

fn sibling_string(name: &str) -> String {
    match exe_dir() {
        Some(dir) => dir.join(name).to_string_lossy().into_owned(),
        None => name.to_owned(),
    }
}

pub fn cache_dir_path() -> PathBuf {
    if let Some(v) = env_non_empty("TGG_CACHE_DIR") {
        return PathBuf::from(v);
    }
    if let Some(xdg) = env_non_empty("XDG_CACHE_HOME") {
        return PathBuf::from(xdg).join("tgg-melee");
    }
    #[cfg(windows)]
    if let Some(local) = env_non_empty("LOCALAPPDATA") {
        return PathBuf::from(local).join("tgg-melee").join("cache");
    }
    #[cfg(target_os = "macos")]
    if env_non_empty("HOME").is_some() {
        return home_dir().join("Library/Caches/tgg-melee");
    }
    home_dir().join(".cache/tgg-melee")
}

pub fn pack_filename(version: u32, fingerprint: u64) -> String {
    format!("native-{version}-{fingerprint:016x}.pack")
}

pub fn pack_path_string(version: u32, fingerprint: u64) -> String {
    if let Some(v) = env_non_empty("TGG_NATIVE_PACK") {
        return v;
    }
    data_dir_path()
        .join(pack_filename(version, fingerprint))
        .to_string_lossy()
        .into_owned()
}

pub fn prune_packs_in(dir: &Path, keep_filename: &str) -> usize {
    let Ok(entries) = fs::read_dir(dir) else {
        return 0;
    };
    let mut removed = 0;
    for entry in entries.flatten() {
        let Ok(ft) = entry.file_type() else {
            continue;
        };
        if ft.is_dir() {
            continue;
        }
        let name = entry.file_name();
        let Some(name_str) = name.to_str() else {
            continue;
        };
        let is_pack =
            name_str.len() > 5 && name_str.starts_with("native") && name_str.ends_with(".pack");
        if !is_pack || name_str == keep_filename {
            continue;
        }
        if fs::remove_file(entry.path()).is_ok() {
            println!("archives: removed {name_str}, made by another converter or types");
            removed += 1;
        }
    }
    removed
}

pub fn mkdirs(path: &Path) -> bool {
    if path.as_os_str().is_empty() {
        return false;
    }
    fs::create_dir_all(path).is_ok()
}

pub fn mkdirs_for(file: &Path) -> bool {
    match file.parent() {
        Some(parent) if !parent.as_os_str().is_empty() => fs::create_dir_all(parent).is_ok(),
        _ => true,
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_types_path() -> *const c_char {
    let s = env_non_empty("TGG_TYPES").unwrap_or_else(|| sibling_string("types.bin"));
    intern_cstr(&s)
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_symbols_path() -> *const c_char {
    let s = env_non_empty("TGG_SYMBOLS").unwrap_or_else(|| sibling_string("dat_symbols.txt"));
    intern_cstr(&s)
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_pack_path(version: u32, fingerprint: u64) -> *const c_char {
    intern_cstr(&pack_path_string(version, fingerprint))
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_pack_default() -> bool {
    env_non_empty("TGG_NATIVE_PACK").is_none()
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_packs_prune(version: u32, fingerprint: u64) {
    if !tgg_support_pack_default() {
        return;
    }
    let keep = pack_filename(version, fingerprint);
    let _ = prune_packs_in(&data_dir_path(), &keep);
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_mods_dir() -> *const c_char {
    let s = env_non_empty("TGG_MODS_DIR")
        .unwrap_or_else(|| data_dir_path().join("mods").to_string_lossy().into_owned());
    intern_cstr(&s)
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_cache_dir() -> *const c_char {
    intern_cstr(&cache_dir_path().to_string_lossy())
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_data_dir() -> *const c_char {
    intern_cstr(&data_dir_string_with_slash())
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_data_dir_no_slash() -> *const c_char {
    intern_cstr(&data_dir_string_no_slash())
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_settings_path() -> *const c_char {
    let s = env_non_empty("TGG_SETTINGS").unwrap_or_else(|| {
        data_dir_path()
            .join("settings.json")
            .to_string_lossy()
            .into_owned()
    });
    intern_cstr(&s)
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_prefs_path() -> *const c_char {
    let s = env_non_empty("TGG_PREFS").unwrap_or_else(|| {
        data_dir_path()
            .join("prefs.json")
            .to_string_lossy()
            .into_owned()
    });
    intern_cstr(&s)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_mkdirs(path: *const c_char) -> bool {
    let Some(s) = (unsafe { cstr_to_opt(path) }) else {
        return false;
    };
    mkdirs(Path::new(&s))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_mkdirs_for(file: *const c_char) -> bool {
    let Some(s) = (unsafe { cstr_to_opt(file) }) else {
        return false;
    };
    mkdirs_for(Path::new(&s))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::write_file_atomic;

    fn temp_dir(name: &str) -> PathBuf {
        let dir = env::temp_dir().join(format!(
            "tgg-support-paths-{name}-{}-{}",
            std::process::id(),
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn mkdirs_and_mkdirs_for_edge_cases() {
        assert!(!mkdirs(Path::new("")));
        assert!(mkdirs_for(Path::new("bare_filename.txt")));
        unsafe {
            assert!(!tgg_support_mkdirs(std::ptr::null()));
            assert!(!tgg_support_mkdirs(c"".as_ptr()));
            assert!(!tgg_support_mkdirs_for(std::ptr::null()));
        }

        let tmp = temp_dir("mkdirs");
        let file = tmp.join("deep/nested/dir/file.json");
        assert!(mkdirs_for(&file));
        assert!(tmp.join("deep/nested/dir").is_dir());
        let _ = fs::remove_dir_all(&tmp);
    }

    #[test]
    fn write_file_atomic_creates_parents_and_replaces_existing() {
        let tmp = temp_dir("atomic");
        let target = tmp.join("sub/dir/data.bin");
        write_file_atomic(&target, b"first").unwrap();
        assert_eq!(fs::read(&target).unwrap(), b"first");
        write_file_atomic(&target, b"second-longer").unwrap();
        assert_eq!(fs::read(&target).unwrap(), b"second-longer");

        // Ensure no leftover .tmp files exist beside target
        let leftover: Vec<_> = fs::read_dir(target.parent().unwrap())
            .unwrap()
            .flatten()
            .filter(|e| e.file_name().to_string_lossy().ends_with(".tmp"))
            .collect();
        assert!(leftover.is_empty());
        let _ = fs::remove_dir_all(&tmp);
    }

    #[test]
    fn prune_packs_keeps_current_and_non_packs() {
        let tmp = temp_dir("prune");
        let keep = pack_filename(3, 0x0123456789abcdef);
        let old = "native-2-deadbeef00000000.pack";
        let other = "custom.pack";
        let dir_pack = "native-dir.pack";

        fs::write(tmp.join(&keep), b"keep").unwrap();
        fs::write(tmp.join(old), b"old").unwrap();
        fs::write(tmp.join(other), b"other").unwrap();
        fs::create_dir(tmp.join(dir_pack)).unwrap();

        let removed = prune_packs_in(&tmp, &keep);
        assert_eq!(removed, 1);
        assert!(tmp.join(&keep).exists());
        assert!(!tmp.join(old).exists());
        assert!(tmp.join(other).exists());
        assert!(tmp.join(dir_pack).is_dir());
        let _ = fs::remove_dir_all(&tmp);
    }
}
