// SPDX-License-Identifier: GPL-3.0-or-later
//! Clean NTSC 1.02 disc verification, clean copy cache, and disc overlay merge
//! (`host/clean.c`).

use std::{
    collections::{HashMap, HashSet},
    ffi::{CString, c_char, c_void},
    fs,
    path::{Path, PathBuf},
    slice,
    sync::{Mutex, OnceLock},
    time::UNIX_EPOCH,
};

use sha2::{Digest, Sha256};

use crate::{cstr_to_opt, paths, write_file_atomic};

include!(concat!(env!("OUT_DIR"), "/disc_files.rs"));

const CHECK_FORMAT: u32 = 1;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TggCleanOverlayFile {
    pub disc_path: *const c_char,
    pub host_path: *const c_char,
    pub size: usize,
}

pub type TggCleanReadFileFn =
    unsafe extern "C" fn(path: *const c_char, size: *mut usize) -> *mut u8;
pub type TggCleanFreeBufFn = unsafe extern "C" fn(ptr: *mut c_void);
pub type TggCleanIsFreePathFn = unsafe extern "C" fn(disc_path: *const c_char) -> bool;
pub type TggCleanSetOverlayFn =
    unsafe extern "C" fn(files: *const TggCleanOverlayFile, count: usize);
pub type TggCleanAddCountedFn = unsafe extern "C" fn(path: *const c_char, sha256: *const u8);

#[repr(C)]
pub struct TggCleanHooks {
    pub read_disc_file: Option<TggCleanReadFileFn>,
    pub free_buf: Option<TggCleanFreeBufFn>,
    pub is_free_path: Option<TggCleanIsFreePathFn>,
    pub set_overlay: Option<TggCleanSetOverlayFn>,
    pub add_counted: Option<TggCleanAddCountedFn>,
}

struct OwnedOverlayEntry {
    disc_path: &'static CleanFile,
    host_path: CString,
}

struct CountedEntry {
    path: &'static CleanFile,
    sha256: [u8; 32],
}

#[derive(Default)]
struct CleanState {
    overlay: Vec<OwnedOverlayEntry>,
    counted: Vec<CountedEntry>,
}

fn clean_state() -> &'static Mutex<CleanState> {
    static STATE: OnceLock<Mutex<CleanState>> = OnceLock::new();
    STATE.get_or_init(|| Mutex::new(CleanState::default()))
}

fn clean_index() -> &'static HashMap<&'static str, usize> {
    static INDEX: OnceLock<HashMap<&'static str, usize>> = OnceLock::new();
    INDEX.get_or_init(|| {
        CLEAN_FILES
            .iter()
            .enumerate()
            .map(|(i, f)| (f.path, i))
            .collect()
    })
}

/// Files skins replace, kept when clean: costumes (`PlXxYy.dat`/`.usd`),
/// stages (`Gr*.dat`), and effects (`Ef*.dat`) in the disc's root.
pub fn is_kept_kind(path: &str) -> bool {
    let Some(name) = path.strip_prefix('/') else {
        return false;
    };
    if name.contains('/') {
        return false;
    }
    let bytes = name.as_bytes();
    let costume = name.len() == 10
        && bytes[..2].eq_ignore_ascii_case(b"Pl")
        && (bytes[6..].eq_ignore_ascii_case(b".dat") || bytes[6..].eq_ignore_ascii_case(b".usd"));
    costume
        || (bytes.len() >= 2
            && (bytes[..2].eq_ignore_ascii_case(b"Gr") || bytes[..2].eq_ignore_ascii_case(b"Ef")))
}

pub fn decode_sha256_hex(hex: &str) -> Option<[u8; 32]> {
    let bytes = hex.as_bytes();
    if bytes.len() != 64 {
        return None;
    }
    let mut out = [0u8; 32];
    for (i, pair) in bytes.chunks_exact(2).enumerate() {
        let hi = hex_nibble(pair[0])?;
        let lo = hex_nibble(pair[1])?;
        out[i] = (hi << 4) | lo;
    }
    Some(out)
}

fn hex_nibble(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

fn sha256_hex(bytes: &[u8]) -> String {
    let digest = Sha256::digest(bytes);
    let mut out = String::with_capacity(64);
    for b in digest {
        use std::fmt::Write as _;
        let _ = write!(&mut out, "{b:02x}");
    }
    out
}

fn cache_key_for_iso(iso: &Path) -> Option<String> {
    let meta = fs::metadata(iso).ok()?;
    let size = meta.len();
    let mtime = match meta.modified() {
        Ok(t) => match t.duration_since(UNIX_EPOCH) {
            Ok(d) => d.as_secs() as i64,
            Err(e) => -(e.duration().as_secs() as i64),
        },
        Err(_) => return None,
    };
    Some(format!("format {CHECK_FORMAT} size {size} time {mtime}"))
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct EditedFile {
    pub index: usize,
    pub sha256: String,
}

/// Parse a cached `disc-check.txt` if its header matches `expected_key`.
/// Deduplicates entries and ignores unknown/malformed lines cleanly.
pub fn parse_cache_text(text: &str, expected_key: &str) -> Option<Vec<EditedFile>> {
    let mut lines = text.lines();
    let first = lines.next()?;
    if first != expected_key {
        return None;
    }
    let index = clean_index();
    let mut seen = HashSet::new();
    let mut edited = Vec::new();
    for line in lines {
        let mut parts = line.split_whitespace();
        let Some(path) = parts.next() else {
            continue;
        };
        let sha_raw = parts.next().unwrap_or("");
        let Some(&idx) = index.get(path) else {
            continue;
        };
        if !seen.insert(idx) {
            continue;
        }
        let sha256 = if sha_raw == "-" {
            String::new()
        } else {
            sha_raw.chars().take(64).collect()
        };
        edited.push(EditedFile { index: idx, sha256 });
    }
    Some(edited)
}

pub fn format_cache_text(key: &str, edited: &[EditedFile]) -> String {
    let mut out = String::with_capacity(key.len() + 1 + edited.len() * 84);
    out.push_str(key);
    out.push('\n');
    for e in edited {
        out.push_str(CLEAN_FILES[e.index].path);
        out.push(' ');
        if e.sha256.is_empty() {
            out.push('-');
        } else {
            out.push_str(&e.sha256);
        }
        out.push('\n');
    }
    out
}

fn clean_copy_path(data_dir: &Path, sha256: &str) -> PathBuf {
    data_dir.join("clean").join(sha256)
}

fn compare_disc(
    iso: &Path,
    data_dir: &Path,
    read_file: &mut dyn FnMut(&'static CleanFile) -> Option<Vec<u8>>,
) -> Vec<EditedFile> {
    let key = cache_key_for_iso(iso);
    let cache_path = data_dir.join("disc-check.txt");

    if let Some(ref k) = key
        && let Ok(text) = fs::read_to_string(&cache_path)
        && let Some(cached) = parse_cache_text(&text, k)
    {
        return cached;
    }

    let mut edited = Vec::new();
    let mut kept = 0usize;
    for (idx, c) in CLEAN_FILES.iter().enumerate() {
        let bytes = read_file(c);
        let sha = bytes.as_deref().map(sha256_hex).unwrap_or_default();
        let matches = bytes
            .as_deref()
            .is_some_and(|b| b.len() == c.size as usize && sha == c.sha256);
        if !matches {
            edited.push(EditedFile {
                index: idx,
                sha256: sha,
            });
        } else if is_kept_kind(c.path)
            && let Some(raw) = bytes.as_deref()
        {
            let copy = clean_copy_path(data_dir, c.sha256);
            let have_ok = fs::metadata(&copy).is_ok_and(|m| m.len() == u64::from(c.size));
            if !have_ok && write_file_atomic(&copy, raw).is_ok() {
                kept += 1;
            }
        }
    }

    if kept != 0 {
        println!(
            "disc: kept {kept} clean costume, stage and effects files for when the disc changes"
        );
    }

    if let Some(ref k) = key {
        let text = format_cache_text(k, &edited);
        let _ = write_file_atomic(&cache_path, text.as_bytes());
    }

    edited
}

fn push_merged_overlay(
    clean_entries: &[OwnedOverlayEntry],
    extra: &[TggCleanOverlayFile],
    set_overlay: TggCleanSetOverlayFn,
) {
    let mut all = Vec::with_capacity(clean_entries.len() + extra.len());
    for entry in clean_entries {
        let replaced = extra.iter().any(|f| {
            if f.disc_path.is_null() {
                return false;
            }
            let other = unsafe { std::ffi::CStr::from_ptr(f.disc_path) }.to_bytes();
            other.eq_ignore_ascii_case(entry.disc_path.path.as_bytes())
        });
        if !replaced {
            all.push(TggCleanOverlayFile {
                disc_path: entry.disc_path.c_path.as_ptr(),
                host_path: entry.host_path.as_ptr(),
                size: entry.disc_path.size as usize,
            });
        }
    }
    all.extend_from_slice(extra);
    unsafe { set_overlay(all.as_ptr(), all.len()) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_disc_clean(iso: *const c_char, hooks: *const TggCleanHooks) {
    let Some(iso_str) = (unsafe { cstr_to_opt(iso) }) else {
        return;
    };
    if hooks.is_null() {
        return;
    }
    let hooks = unsafe { &*hooks };
    let data_dir = paths::data_dir_path();

    let mut read_fn = |c: &'static CleanFile| -> Option<Vec<u8>> {
        let read_cb = hooks.read_disc_file?;
        let mut size = 0usize;
        let ptr = unsafe { read_cb(c.c_path.as_ptr(), &mut size) };
        if ptr.is_null() {
            return None;
        }
        let vec = if size == 0 {
            Vec::new()
        } else {
            unsafe { slice::from_raw_parts(ptr, size) }.to_vec()
        };
        if let Some(free_cb) = hooks.free_buf {
            unsafe { free_cb(ptr.cast::<c_void>()) };
        }
        Some(vec)
    };

    let edited = compare_disc(Path::new(&iso_str), &data_dir, &mut read_fn);

    let mut new_overlay = Vec::new();
    let mut new_counted = Vec::new();

    if edited.is_empty() {
        let mut st = clean_state().lock().unwrap_or_else(|e| e.into_inner());
        st.overlay = new_overlay;
        st.counted = new_counted;
        return;
    }

    if edited.len() == CLEAN_FILES.len() {
        println!("disc: this isn't a Melee NTSC 1.02 disc, and tgg-melee needs one");
        let mut st = clean_state().lock().unwrap_or_else(|e| e.into_inner());
        st.overlay = new_overlay;
        st.counted = new_counted;
        return;
    }

    let mut served = 0usize;
    let mut menus = 0usize;
    let mut names = String::new();

    for e in &edited {
        let c = &CLEAN_FILES[e.index];
        let copy = clean_copy_path(&data_dir, c.sha256);
        let have_copy = fs::metadata(&copy).is_ok_and(|m| m.len() == u64::from(c.size));
        if have_copy
            && let Some(copy_str) = copy.to_str()
            && let Ok(host_c) = CString::new(copy_str)
        {
            new_overlay.push(OwnedOverlayEntry {
                disc_path: c,
                host_path: host_c,
            });
            served += 1;
            continue;
        }

        let is_free = hooks
            .is_free_path
            .is_some_and(|cb| unsafe { cb(c.c_path.as_ptr()) });
        if is_free {
            menus += 1;
            continue;
        }

        if e.sha256.is_empty() {
            continue;
        }

        let digest = decode_sha256_hex(&e.sha256).unwrap_or([0u8; 32]);
        new_counted.push(CountedEntry {
            path: c,
            sha256: digest,
        });
        if names.len() < 260 {
            if !names.is_empty() {
                names.push_str(", ");
            }
            names.push_str(c.path.trim_start_matches('/'));
        }
    }

    let counted_len = new_counted.len();
    println!(
        "disc: {} files differ from a clean NTSC 1.02 disc: {} played from clean copies, \
         {} menu or trophy files played as they are, {} counted for netplay{}{}",
        edited.len(),
        served,
        menus,
        counted_len,
        if counted_len != 0 { ": " } else { "" },
        names
    );

    let has_overlay = !new_overlay.is_empty();
    {
        let mut st = clean_state().lock().unwrap_or_else(|e| e.into_inner());
        st.overlay = new_overlay;
        st.counted = new_counted;
    }

    if has_overlay && let Some(set_overlay) = hooks.set_overlay {
        let st = clean_state().lock().unwrap_or_else(|e| e.into_inner());
        push_merged_overlay(&st.overlay, &[], set_overlay);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_disc_overlay(
    files: *const TggCleanOverlayFile,
    count: usize,
    set_overlay: Option<TggCleanSetOverlayFn>,
) {
    let Some(set_overlay) = set_overlay else {
        return;
    };
    let extra = if count > 0 && !files.is_null() {
        unsafe { slice::from_raw_parts(files, count) }
    } else {
        &[]
    };
    let st = clean_state().lock().unwrap_or_else(|e| e.into_inner());
    push_merged_overlay(&st.overlay, extra, set_overlay);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_disc_add_counted(add_counted: Option<TggCleanAddCountedFn>) {
    let Some(cb) = add_counted else {
        return;
    };
    let st = clean_state().lock().unwrap_or_else(|e| e.into_inner());
    for entry in &st.counted {
        unsafe { cb(entry.path.c_path.as_ptr(), entry.sha256.as_ptr()) };
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn kept_kind_matches_costumes_stages_effects() {
        assert!(is_kept_kind("/PlFxNr.dat"));
        assert!(is_kept_kind("/PlFxBu.usd"));
        assert!(is_kept_kind("/GrNBa.dat"));
        assert!(is_kept_kind("/EfFxData.dat"));
        assert!(!is_kept_kind("/PlFx.dat")); // 8 chars, not 10
        assert!(!is_kept_kind("/MnSlChr.usd"));
        assert!(!is_kept_kind("/sub/PlFxNr.dat"));
    }

    #[test]
    fn cache_parser_deduplicates_and_handles_excess_lines() {
        let key = "format 1 size 1234 time 5678";
        let mut text = format!("{key}\n");
        for _ in 0..2500 {
            text.push_str(
                "/PlFx.dat 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n",
            );
        }
        text.push_str("/NotAFile.dat 1111111111111111111111111111111111111111111111111111111111111111\n");
        text.push_str("/DbCo.dat -\n");

        let parsed = parse_cache_text(&text, key).unwrap();
        assert_eq!(parsed.len(), 2);
        assert_eq!(CLEAN_FILES[parsed[0].index].path, "/PlFx.dat");
        assert_eq!(
            parsed[0].sha256,
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
        );
        assert_eq!(CLEAN_FILES[parsed[1].index].path, "/DbCo.dat");
        assert_eq!(parsed[1].sha256, "");

        // Wrong key invalidates cache
        assert!(parse_cache_text(&text, "format 1 size 999 time 5678").is_none());

        // Roundtrip formatted cache
        let formatted = format_cache_text(key, &parsed);
        let reparsed = parse_cache_text(&formatted, key).unwrap();
        assert_eq!(reparsed, parsed);
    }

    #[test]
    fn hex_decode_validates_strictly() {
        let bytes = decode_sha256_hex(
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
        )
        .unwrap();
        assert_eq!(bytes[0], 0x01);
        assert_eq!(bytes[1], 0x23);
        assert_eq!(bytes[7], 0xef);
        assert!(decode_sha256_hex("short").is_none());
        assert!(decode_sha256_hex(&"z".repeat(64)).is_none());
    }

    #[test]
    fn compare_disc_writes_and_reuses_cache() {
        let dir = std::env::temp_dir().join(format!("tgg-support-clean-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let iso = dir.join("fake.iso");
        fs::write(&iso, b"fake-iso-data").unwrap();

        let mut read_calls = 0usize;
        let first = compare_disc(&iso, &dir, &mut |_c| {
            read_calls += 1;
            None
        });
        assert_eq!(read_calls, CLEAN_FILES.len());
        assert_eq!(first.len(), CLEAN_FILES.len());
        assert!(dir.join("disc-check.txt").is_file());

        // Second call with unchanged iso hits disc-check.txt cache (0 disc reads!)
        let mut second_reads = 0usize;
        let second = compare_disc(&iso, &dir, &mut |_c| {
            second_reads += 1;
            None
        });
        assert_eq!(second_reads, 0);
        assert_eq!(second, first);

        let _ = fs::remove_dir_all(&dir);
    }
}
