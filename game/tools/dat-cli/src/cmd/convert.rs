//! `melee-dat convert`: write archives in the native layout.

use super::{dwarf_path, project::Check};
use anyhow::Result;
use globset::{Glob, GlobSetBuilder};
use melee_dat::{
    config::{gather_files, get_config},
    convert::Converter,
    pack,
    project::{ARCHIVE_FILES, Project},
};
use std::{fs, path::PathBuf};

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
    /// at load time (see `melee_dat::pack`)
    #[arg(long)]
    pub pack: Option<PathBuf>,
}

pub fn run(args: Args) -> Result<()> {
    let check = &args.check;
    let config = get_config(check.proj_path.as_ref(), &check.cfg_path)?;
    let proj = check.proj_path.clone().unwrap_or_default();
    let symbols = proj.join(config.symbols.as_str());
    let (project, fingerprint) = match &check.types {
        Some(types) => Project::open(types, &symbols)?,
        None => Project::open_dwarf(&dwarf_path(check.dwarf.clone())?, &symbols)?,
    };
    let base = check
        .files
        .clone()
        .unwrap_or_else(|| proj.join(config.base.as_str()));
    let mut only = GlobSetBuilder::new();
    for glob in &args.archive {
        only.add(Glob::new(glob)?);
    }
    let only = only.build()?;
    if let Some(out) = &args.out {
        fs::create_dir_all(out)?;
    }
    let mut packed = pack::Pack::default();
    println!(
        "{:<20} {:>9} {:>9} {:>9} {:>9} {:>7} {:>7} {:>6} {:>6} {:>6} {:>6} {:>6} {:>6}",
        "archive", "typed", "raw", "untyped", "script", "ptrs", "scrptr", "rawrel",
        "inter", "unrel", "ambig", "ovrlp", "layout"
    );
    let patterns: Vec<String> = ARCHIVE_FILES.iter().map(|g| format!("**/{g}")).collect();
    let mut paths = gather_files(&base, &patterns)?;
    paths.sort();
    for path in paths {
        let file = path.strip_prefix(&base)?.to_string_lossy().into_owned();
        if !only.is_empty() && !only.is_match(&file) {
            continue;
        }
        let bytes = fs::read(&path)?;
        project.walk_file(&file, &bytes, |w| {
            if !w.rooted {
                return Ok(());
            }
            let converted =
                Converter::new(&project.graph, &project.canonical, w.archive, &w.result)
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
            let out_bytes = converted.to_bytes();
            if let Some(out) = &args.out {
                let name = w.name.replace('@', "_");
                fs::write(out.join(format!("{name}.tggn")), &out_bytes)?;
            }
            if args.pack.is_some() {
                packed.add(&w.name, pack::hash(w.bytes), w.bytes.len() as u32, out_bytes);
            }
            Ok(())
        })?;
    }
    if let Some(path) = &args.pack {
        fs::write(path, packed.to_bytes(fingerprint))?;
        eprintln!("packed {} archives into {}", packed.len(), path.display());
    }
    Ok(())
}
