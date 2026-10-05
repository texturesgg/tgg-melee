//! What commands that walk the archives share.

use super::dwarf_path;
use anyhow::{Context, Result};
use globset::GlobSet;
use melee_dat::{
    config::{gather_files, get_config},
    dwarf::{
        TypeGraph,
        cache::TypesFile,
        canonical::Canonical,
        roots::{RootName, roots},
    },
    pack,
    walk::macros,
};
use std::{collections::BTreeMap, fs, ops::Deref, path::PathBuf};

pub use melee_dat::project::Walked;

#[derive(clap::Args)]
pub struct Check {
    /// Project config
    #[arg(default_value = "config/GALE01/dat.yml")]
    pub cfg_path: PathBuf,
    #[arg(short = 'p', long)]
    pub proj_path: Option<PathBuf>,
    /// ELF or object with DWARF [default: $MELEE_DWARF_ELF]
    #[arg(long)]
    pub dwarf: Option<PathBuf>,
    /// The compact types file from `types export`, instead of the DWARF
    #[arg(long, conflicts_with = "dwarf")]
    pub types: Option<PathBuf>,
    /// The archives' directory [default: the config's `base`]
    #[arg(long)]
    pub files: Option<PathBuf>,
}

/// The types and symbols, and where the archives are.
pub struct Project {
    pub base: PathBuf,
    pub include: Vec<String>,
    project: melee_dat::project::Project,
}

impl Deref for Project {
    type Target = melee_dat::project::Project;

    fn deref(&self) -> &Self::Target {
        &self.project
    }
}

impl Project {
    pub fn load(args: &Check) -> Result<Self> {
        let config = get_config(args.proj_path.as_ref(), &args.cfg_path)?;
        let proj = args.proj_path.clone().unwrap_or_default();
        let symbols_path = proj.join(config.symbols.as_str());
        let symbols = fs::read_to_string(&symbols_path)
            .with_context(|| format!("{}", symbols_path.display()))?;
        let types = match &args.types {
            Some(path) => TypesFile::load(path)?,
            None => {
                let graph = TypeGraph::load(dwarf_path(args.dwarf.clone())?)?;
                let canonical = Canonical::new(&graph);
                let mut root_types = BTreeMap::new();
                for root in roots(&graph, &canonical) {
                    if let (RootName::Literal(name), Some(ty)) =
                        (root.name, root.ty)
                    {
                        root_types.entry(name).or_insert(ty);
                    }
                }
                let macros = macros(&graph);
                TypesFile {
                    graph,
                    macros,
                    roots: root_types,
                }
            }
        };
        let project = melee_dat::project::Project::new(
            types.graph,
            types.macros,
            types.roots,
            &symbols,
        )
        .with_context(|| format!("{}", symbols_path.display()))?;
        Ok(Project {
            base: args
                .files
                .clone()
                .unwrap_or_else(|| proj.join(config.base.as_str())),
            include: config.include,
            project,
        })
    }

    /// Which types and symbols these are (`pack::fingerprint`): the same
    /// whether the types came from the DWARF or from the types file exported
    /// from it.
    pub fn fingerprint(args: &Check) -> Result<u64> {
        let config = get_config(args.proj_path.as_ref(), &args.cfg_path)?;
        let proj = args.proj_path.clone().unwrap_or_default();
        let symbols_path = proj.join(config.symbols.as_str());
        let symbols = fs::read_to_string(&symbols_path)
            .with_context(|| format!("{}", symbols_path.display()))?;
        let source = match &args.types {
            Some(path) => TypesFile::load(path)?.graph.source_hash,
            None => TypeGraph::load(dwarf_path(args.dwarf.clone())?)?.source_hash,
        };
        Ok(pack::fingerprint(source, symbols.as_bytes()))
    }

    /// Walk every archive whose file matches `only` (all if empty), in
    /// file order.
    pub fn walk_all(
        &self,
        only: &GlobSet,
        mut each: impl FnMut(Walked) -> Result<()>,
    ) -> Result<()> {
        let mut paths = gather_files(&self.base, &self.include)?;
        paths.sort();
        for path in paths {
            let file = path
                .strip_prefix(&self.base)?
                .to_string_lossy()
                .into_owned();
            if !only.is_empty() && !only.is_match(&file) {
                continue;
            }
            let bytes = fs::read(&path)?;
            self.walk_file(&file, &bytes, &mut each)
                .with_context(|| format!("{}", path.display()))?;
        }
        Ok(())
    }
}
