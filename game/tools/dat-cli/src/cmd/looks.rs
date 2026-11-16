//! `melee-dat looks`: whether a stage, effect or HUD file differs from the
//! disc's only in what cannot affect play.

use anyhow::{Context, Result};
use melee_dat::{
    looks::{Verdict, check},
    project::Project,
};
use std::{fs, path::PathBuf};

#[derive(clap::Args)]
pub struct Args {
    /// The types file (`types.bin` from the port's build)
    pub types: PathBuf,
    /// `dat_symbols.txt`
    pub symbols: PathBuf,
    /// The disc's file
    pub vanilla: PathBuf,
    /// The mod's file
    pub modded: PathBuf,
}

pub fn run(args: Args) -> Result<()> {
    let read =
        |p: &PathBuf| fs::read(p).with_context(|| format!("{}", p.display()));
    let (project, _) = Project::open(&args.types, &args.symbols)?;
    let name = args
        .vanilla
        .file_name()
        .and_then(|n| n.to_str())
        .context("the disc file's name")?;
    match check(&project, name, &read(&args.vanilla)?, &read(&args.modded)?) {
        Verdict::Free => println!("free"),
        Verdict::Counted(why) => println!("counted: {why}"),
    }
    Ok(())
}
