// SPDX-License-Identifier: GPL-3.0-or-later
//! Parses `host/disc_files.inc` at build time so `host/support` shares the single
//! canonical NTSC 1.02 clean disc manifest without duplicating it.

use std::{
    env,
    fs,
    io::Write,
    path::PathBuf,
};

fn main() {
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let inc_path = manifest_dir.join("../disc_files.inc");
    println!("cargo:rerun-if-changed={}", inc_path.display());

    let text = fs::read_to_string(&inc_path)
        .unwrap_or_else(|e| panic!("failed to read {}: {e}", inc_path.display()));

    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let out_path = out_dir.join("disc_files.rs");
    let mut out = fs::File::create(&out_path)
        .unwrap_or_else(|e| panic!("failed to create {}: {e}", out_path.display()));

    writeln!(
        out,
        "pub struct CleanFile {{\n    pub path: &'static str,\n    pub c_path: &'static core::ffi::CStr,\n    pub size: u32,\n    pub sha256: &'static str,\n}}\n\npub const CLEAN_FILES: &[CleanFile] = &["
    )
    .unwrap();

    let mut count = 0usize;
    for (lineno, raw_line) in text.lines().enumerate() {
        let line = raw_line.trim();
        if !line.starts_with('{') {
            continue;
        }
        // Format: {"/DbCo.dat", 15345u, "7fe699..."},
        let inner = line
            .strip_prefix('{')
            .and_then(|s| s.strip_suffix("},").or_else(|| s.strip_suffix('}')))
            .unwrap_or_else(|| panic!("disc_files.inc:{}: malformed entry: {line}", lineno + 1));

        let parts: Vec<&str> = inner.split(',').map(str::trim).collect();
        if parts.len() != 3 {
            panic!("disc_files.inc:{}: expected 3 fields: {line}", lineno + 1);
        }

        let path = parts[0]
            .strip_prefix('"')
            .and_then(|s| s.strip_suffix('"'))
            .unwrap_or_else(|| panic!("disc_files.inc:{}: bad path: {}", lineno + 1, parts[0]));
        let size_str = parts[1].strip_suffix('u').unwrap_or(parts[1]);
        let size: u32 = size_str
            .parse()
            .unwrap_or_else(|e| panic!("disc_files.inc:{}: bad size {}: {e}", lineno + 1, parts[1]));
        let sha = parts[2]
            .strip_prefix('"')
            .and_then(|s| s.strip_suffix('"'))
            .unwrap_or_else(|| panic!("disc_files.inc:{}: bad sha: {}", lineno + 1, parts[2]));
        assert_eq!(
            sha.len(),
            64,
            "disc_files.inc:{}: expected 64 hex chars, got {}",
            lineno + 1,
            sha.len()
        );
        assert!(
            sha.bytes().all(|b| b.is_ascii_hexdigit()),
            "disc_files.inc:{}: non-hex sha256: {sha}",
            lineno + 1
        );
        assert!(
            !path.contains('\0') && !path.contains('"') && !path.contains('\\'),
            "disc_files.inc:{}: unexpected char in path: {path}",
            lineno + 1
        );

        writeln!(
            out,
            "    CleanFile {{ path: \"{path}\", c_path: c\"{path}\", size: {size}u32, sha256: \"{sha}\" }},"
        )
        .unwrap();
        count += 1;
    }

    assert!(count > 1000, "disc_files.inc parsed too few entries: {count}");
    writeln!(out, "];").unwrap();
}
