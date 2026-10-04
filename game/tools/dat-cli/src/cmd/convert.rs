//! `melee-dat convert`: write archives in the native layout.

use super::project::{Check, Project};
use anyhow::Result;
use globset::{Glob, GlobSetBuilder};
use melee_dat::convert::Converter;
use std::{collections::BTreeMap, fs, path::PathBuf};

#[derive(clap::Args)]
pub struct Args {
    #[command(flatten)]
    pub check: Check,
    /// Only archives whose file matches (glob; repeatable)
    #[arg(short, long)]
    pub archive: Vec<String>,
    /// Write each converted archive to this directory
    #[arg(short, long)]
    pub out: Option<PathBuf>,
    /// Write every converted archive to one pack file, which the game reads
    /// at load time (see `pack`)
    #[arg(long)]
    pub pack: Option<PathBuf>,
}

pub fn run(args: Args) -> Result<()> {
    let project = Project::load(&args.check)?;
    let mut only = GlobSetBuilder::new();
    for glob in &args.archive {
        only.add(Glob::new(glob)?);
    }
    let only = only.build()?;
    if let Some(out) = &args.out {
        fs::create_dir_all(out)?;
    }
    let mut packed: BTreeMap<u64, (u32, Vec<u8>)> = BTreeMap::new();
    println!(
        "{:<20} {:>9} {:>9} {:>9} {:>9} {:>7} {:>7} {:>6} {:>6} {:>6} {:>6} {:>6} {:>6}",
        "archive", "typed", "raw", "untyped", "script", "ptrs", "scrptr", "rawrel",
        "inter", "unrel", "ambig", "ovrlp", "layout"
    );
    project.walk_all(&only, |w| {
        if !w.rooted {
            return Ok(());
        }
        let converted = Converter::new(
            &project.graph,
            &project.canonical,
            w.archive,
            &w.result,
        )
        .convert();
        let s = &converted.stats;
        println!(
            "{:<20} {:>9} {:>9} {:>9} {:>9} {:>7} {:>7} {:>6} {:>6} {:>6} {:>6} {:>6} {:>6}",
            w.name, s.typed_bytes, s.raw_bytes, s.untyped_bytes, s.script_bytes, s.pointers,
            s.script_pointers, s.raw_relocs, s.interior, s.unrelocated,
            s.ambiguous_unions, s.overlaps, s.layout_mismatches.len()
        );
        for (ty, why) in &s.layout_mismatches {
            println!("  layout: {ty}: {why}");
        }
        let bytes = converted.to_bytes();
        if let Some(out) = &args.out {
            let name = w.name.replace('@', "_");
            fs::write(out.join(format!("{name}.tggn")), &bytes)?;
        }
        if args.pack.is_some() {
            packed.insert(pack::hash(w.bytes), (w.bytes.len() as u32, bytes));
        }
        Ok(())
    })?;
    if let Some(path) = &args.pack {
        fs::write(path, pack::write(&packed))?;
        eprintln!("packed {} archives into {}", packed.len(), path.display());
    }
    Ok(())
}

/// The pack the game reads converted archives from, keyed by a hash of each
/// archive as it is on the disc, so an archive converts wherever it's
/// loaded from: a file, a packed animation file's slice, or a mod's file.
///
/// Little-endian: "TGGP", the version (1), the entry count, a reserved
/// word, then per entry, sorted by hash, the hash (u64), the original size
/// (u32), a reserved word, and the converted archive's offset and size in
/// the pack (u64 each); then the converted archives, each 32-byte aligned.
mod pack {
    use std::collections::BTreeMap;

    /// 64-bit FNV-1a.
    pub fn hash(bytes: &[u8]) -> u64 {
        let mut h: u64 = 0xcbf2_9ce4_8422_2325;
        for &b in bytes {
            h ^= u64::from(b);
            h = h.wrapping_mul(0x0000_0100_0000_01b3);
        }
        h
    }

    pub fn write(entries: &BTreeMap<u64, (u32, Vec<u8>)>) -> Vec<u8> {
        let header = 16 + 32 * entries.len();
        let mut out = Vec::new();
        for word in [
            u32::from_le_bytes(*b"TGGP"),
            1,
            entries.len() as u32,
            0,
        ] {
            out.extend_from_slice(&word.to_le_bytes());
        }
        let mut at = header.next_multiple_of(32) as u64;
        for (hash, (size, bytes)) in entries {
            out.extend_from_slice(&hash.to_le_bytes());
            out.extend_from_slice(&size.to_le_bytes());
            out.extend_from_slice(&0u32.to_le_bytes());
            out.extend_from_slice(&at.to_le_bytes());
            out.extend_from_slice(&(bytes.len() as u64).to_le_bytes());
            at = (at + bytes.len() as u64).next_multiple_of(32);
        }
        for (_, bytes) in entries.values() {
            out.resize(out.len().next_multiple_of(32), 0);
            out.extend_from_slice(bytes);
        }
        out
    }
}
