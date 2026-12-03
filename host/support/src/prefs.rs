// SPDX-License-Identifier: GPL-3.0-or-later
//! Port-level user preferences JSON load/save (`host/prefs.c`).

use std::{ffi::c_char, fs, path::Path};

use serde::Serialize;

use crate::{cstr_to_opt, write_file_atomic};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Prefs {
    pub fullscreen: bool,
    pub volume: i32,
}

impl Default for Prefs {
    fn default() -> Self {
        Self {
            fullscreen: false,
            volume: 100,
        }
    }
}

pub fn clamp_volume(v: i32) -> i32 {
    v.clamp(0, 100)
}

pub fn parse_prefs(text: &str) -> Option<Prefs> {
    let val: serde_json::Value = serde_json::from_str(text).ok()?;
    let obj = val.as_object()?;
    let mut prefs = Prefs::default();
    if let Some(fs_val) = obj.get("fullscreen").and_then(|v| v.as_bool()) {
        prefs.fullscreen = fs_val;
    }
    if let Some(vol_val) = obj.get("volume").and_then(|v| v.as_i64()) {
        prefs.volume = clamp_volume(vol_val.clamp(i32::MIN as i64, i32::MAX as i64) as i32);
    }
    Some(prefs)
}

pub fn load_prefs_file(path: &Path) -> Option<Prefs> {
    let text = fs::read_to_string(path).ok()?;
    parse_prefs(&text)
}

#[derive(Serialize)]
struct PrefsJson {
    fullscreen: bool,
    volume: i32,
}

pub fn save_prefs_file(path: &Path, prefs: Prefs) -> std::io::Result<()> {
    let doc = PrefsJson {
        fullscreen: prefs.fullscreen,
        volume: clamp_volume(prefs.volume),
    };
    let mut json = serde_json::to_string_pretty(&doc)
        .map_err(|e| std::io::Error::new(std::io::ErrorKind::InvalidData, e))?;
    json.push('\n');
    write_file_atomic(path, json.as_bytes())
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_prefs_load(
    path: *const c_char,
    out_fullscreen: *mut i32,
    out_volume: *mut i32,
) -> bool {
    let mut prefs = Prefs::default();
    let ok = if let Some(p) = unsafe { cstr_to_opt(path) }
        && !p.is_empty()
        && let Some(loaded) = load_prefs_file(Path::new(&p))
    {
        prefs = loaded;
        true
    } else {
        false
    };
    if !out_fullscreen.is_null() {
        unsafe { *out_fullscreen = i32::from(prefs.fullscreen) };
    }
    if !out_volume.is_null() {
        unsafe { *out_volume = prefs.volume };
    }
    ok
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_prefs_save(
    path: *const c_char,
    fullscreen: i32,
    volume: i32,
) -> bool {
    let Some(p) = (unsafe { cstr_to_opt(path) }) else {
        return false;
    };
    if p.is_empty() {
        return false;
    }
    let prefs = Prefs {
        fullscreen: fullscreen != 0,
        volume: clamp_volume(volume),
    };
    save_prefs_file(Path::new(&p), prefs).is_ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn roundtrip_and_clamping() {
        let dir = std::env::temp_dir().join(format!("tgg-support-prefs-{}", std::process::id()));
        let path = dir.join("nested/prefs.json");
        let _ = fs::remove_dir_all(&dir);

        save_prefs_file(
            &path,
            Prefs {
                fullscreen: true,
                volume: 250,
            },
        )
        .unwrap();
        let loaded = load_prefs_file(&path).unwrap();
        assert_eq!(
            loaded,
            Prefs {
                fullscreen: true,
                volume: 100,
            }
        );

        // Negative volume clamps to 0; unknown fields & UTF-8 strings ignored cleanly.
        let parsed =
            parse_prefs(r#"{"fullscreen":false,"volume":-42,"extra":"日本語\u00e9"}"#).unwrap();
        assert_eq!(
            parsed,
            Prefs {
                fullscreen: false,
                volume: 0,
            }
        );

        // Malformed JSON returns None (caller keeps defaults).
        assert!(parse_prefs("{not valid json").is_none());
        assert!(parse_prefs("[1, 2, 3]").is_none());

        let _ = fs::remove_dir_all(&dir);
    }
}
