//! `melee-dat convert`: write archives in the native layout.

use super::project::{Check, Project};
use anyhow::Result;
use globset::{Glob, GlobSetBuilder};
use melee_dat::{convert::Converter, pack};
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
    let project = Project::load(&args.check)?;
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
            packed.add(&w.name, pack::hash(w.bytes), w.bytes.len() as u32, bytes);
        }
        Ok(())
    })?;
    if let Some(path) = &args.pack {
        let fingerprint = Project::fingerprint(&args.check)?;
        fs::write(path, packed.to_bytes(fingerprint))?;
        eprintln!("packed {} archives into {}", packed.len(), path.display());
    }
    Ok(())
}
