//! `melee-dat costume`: whether a costume file differs from the disc's only
//! in what cannot affect play.

use anyhow::{Context, Result};
use melee_dat::costume::{Verdict, check};
use std::{fs, path::PathBuf};

#[derive(clap::Args)]
pub struct Args {
    /// The disc's file
    pub vanilla: PathBuf,
    /// The mod's file
    pub modded: PathBuf,
}

pub fn run(args: Args) -> Result<()> {
    let read = |p: &PathBuf| {
        fs::read(p).with_context(|| format!("{}", p.display()))
    };
    match check(&read(&args.vanilla)?, &read(&args.modded)?) {
        Verdict::Free => println!("free"),
        Verdict::Counted(why) => println!("counted: {why}"),
        Verdict::NotCostume => println!("not a costume"),
    }
    Ok(())
}
