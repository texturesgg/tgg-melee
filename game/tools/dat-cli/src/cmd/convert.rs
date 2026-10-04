//! `melee-dat convert`: write archives in the native layout.

use super::project::{Check, Project};
use anyhow::Result;
use globset::{Glob, GlobSetBuilder};
use melee_dat::convert::Converter;
use std::{fs, path::PathBuf};

#[derive(clap::Args)]
pub struct Args {
    #[command(flatten)]
    pub check: Check,
    /// Only archives whose file matches (glob; repeatable)
    #[arg(short, long)]
    pub archive: Vec<String>,
    /// Where to write the converted archives; nothing is written without it
    #[arg(short, long)]
    pub out: Option<PathBuf>,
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
        if let Some(out) = &args.out {
            let name = w.name.replace('@', "_");
            fs::write(out.join(format!("{name}.tggn")), converted.to_bytes())?;
        }
        Ok(())
    })
}
