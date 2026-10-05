//! The types and symbols archives are walked with, and the conversion of
//! whole files: what `melee-dat convert` and programs that link this crate
//! (through `convert_file`) share.

use crate::{
    convert::Converter,
    dwarf::{
        DieId, TypeGraph,
        cache::TypesFile,
        canonical::Canonical,
        expr::Expr,
        render::Renderer,
    },
    hsd::Archive,
    pack,
    symbols::{Count, SymbolFile, TypeSpec},
    walk::{Walk, Walker},
};
use anyhow::{Context, Result};
use std::{
    collections::{BTreeMap, HashMap},
    fs,
    path::Path,
};

/// Files that hold archives, by name: what `convert_file` converts.
pub const ARCHIVE_FILES: [&str; 2] = ["*.dat", "*.usd"];

/// Everything a walk needs, loaded once. Walking and converting only read
/// it, so one value serves any number of threads.
pub struct Project {
    pub graph: TypeGraph,
    pub canonical: Canonical,
    pub macros: HashMap<String, String>,
    /// Types of the root names loaders record; one type per name.
    pub root_types: BTreeMap<String, DieId>,
    /// `dat_symbols.txt`, for names no loader records.
    pub symbols: SymbolFile,
    pub symbol_types: BTreeMap<String, DieId>,
}

/// One archive's walk: a whole file, or one of a packed file's archives.
pub struct Walked<'a> {
    /// The file relative to the base, e.g. `PlMr.dat`.
    pub file: &'a str,
    /// `file`, with `@0xOFFSET` for packed archives after the first.
    pub name: String,
    pub archive: &'a Archive<'a>,
    /// The archive's bytes as they are on the disc.
    pub bytes: &'a [u8],
    /// Whether any root was found in it.
    pub rooted: bool,
    pub result: Walk,
}

/// A converted archive.
pub struct NativeArchive {
    /// As `Walked::name`.
    pub name: String,
    /// `pack::hash` of the archive's bytes on the disc.
    pub hash: u64,
    /// The archive's size on the disc.
    pub disc_size: u32,
    /// The archive in the native layout.
    pub bytes: Vec<u8>,
    pub quality: Quality,
}

/// What the conversion could not do for an archive (`convert::Stats`).
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct Quality {
    /// Relocated words outside anything typed, copied as they are.
    pub raw_relocs: u64,
    /// Pointers into the middle of an object.
    pub interior: u64,
    /// Non-zero pointer fields that aren't relocated.
    pub unrelocated: u64,
    pub ambiguous_unions: u64,
    pub overlaps: u64,
    /// Bytes read as wider scalars that nothing typed.
    pub untyped_bytes: u64,
}

impl Quality {
    /// How many places the conversion left as they were.
    pub fn problems(&self) -> u64 {
        self.raw_relocs
            + self.interior
            + self.unrelocated
            + self.ambiguous_unions
            + self.overlaps
    }
}

impl Project {
    /// From the compact types file and `dat_symbols.txt`. The second value
    /// says which types and symbols these are (`pack::fingerprint`).
    pub fn open(types: &Path, symbols: &Path) -> Result<(Self, u64)> {
        let types_file = TypesFile::load(types)?;
        let symbols_text = fs::read_to_string(symbols)
            .with_context(|| format!("{}", symbols.display()))?;
        let fingerprint = pack::fingerprint(
            types_file.graph.source_hash,
            symbols_text.as_bytes(),
        );
        let project = Self::new(
            types_file.graph,
            types_file.macros,
            types_file.roots,
            &symbols_text,
        )
        .with_context(|| format!("{}", symbols.display()))?;
        Ok((project, fingerprint))
    }

    pub fn new(
        graph: TypeGraph,
        macros: HashMap<String, String>,
        root_types: BTreeMap<String, DieId>,
        symbols: &str,
    ) -> Result<Self> {
        let canonical = Canonical::new(&graph);
        let symbols = SymbolFile::parse(symbols)?;
        let mut symbol_types = BTreeMap::new();
        for entry in &symbols.entries {
            let Some(spec) = &entry.ty else { continue };
            let die = canonical
                .lookup(&graph, &spec.name)
                .first()
                .copied()
                .with_context(|| {
                    format!("{entry}: no type `{}`", spec.name)
                })?;
            symbol_types.insert(spec.name.clone(), die);
        }
        Ok(Project {
            graph,
            canonical,
            macros,
            root_types,
            symbols,
            symbol_types,
        })
    }

    /// Walk the archives in one file: the file itself (several, for a
    /// packed file), and the ones inside it that `dat_symbols.txt` marks
    /// `packed`.
    pub fn walk_file(
        &self,
        file: &str,
        bytes: &[u8],
        mut each: impl FnMut(Walked) -> Result<()>,
    ) -> Result<()> {
        let archives = Archive::parse_packed(bytes)?;
        for (at, archive) in &archives {
            let name = match at {
                0 => file.to_owned(),
                _ => format!("{file}@{at:#X}"),
            };
            let (rooted, result) = self.walk(file, archive);
            let size = archive.header.file_size as usize;
            each(Walked {
                file,
                name,
                archive,
                bytes: &bytes[*at..*at + size],
                rooted,
                result,
            })?;
            // `packed`: a root whose data is more archives, which the game
            // copies out and loads one at a time
            for (public, symbol) in archive.named_publics() {
                let public = String::from_utf8_lossy(public);
                let packed = self
                    .symbols
                    .lookup(&public, file)
                    .is_some_and(|e| e.other.iter().any(|a| a == "packed"));
                let Some(data) = archive.data.get(symbol.offset as usize..)
                else {
                    continue;
                };
                if !packed {
                    continue;
                }
                for (inner_at, inner) in Archive::parse_run(data) {
                    let (rooted, result) = self.walk(file, &inner);
                    let size = inner.header.file_size as usize;
                    each(Walked {
                        file,
                        name: format!("{file}:{public}@{inner_at:#X}"),
                        archive: &inner,
                        bytes: &data[inner_at..inner_at + size],
                        rooted,
                        result,
                    })?;
                }
            }
        }
        Ok(())
    }

    /// Convert the archives in a file to the native layout. `name` is the
    /// file's path on the disc, e.g. `PlMr.dat` or `/PlMr.dat`; a file that
    /// holds no archives (by its name) converts to nothing, and one that
    /// can't be parsed is an error.
    pub fn convert_file(
        &self,
        name: &str,
        bytes: &[u8],
    ) -> Result<Vec<NativeArchive>> {
        let name = name.trim_start_matches('/');
        if !is_archive_file(name) {
            return Ok(Vec::new());
        }
        let mut converted = Vec::new();
        self.walk_file(name, bytes, |w| {
            if w.rooted {
                let archive = Converter::new(
                    &self.graph,
                    &self.canonical,
                    w.archive,
                    &w.result,
                )
                .convert();
                let s = &archive.stats;
                let quality = Quality {
                    raw_relocs: s.raw_relocs as u64,
                    interior: s.interior as u64,
                    unrelocated: s.unrelocated as u64,
                    ambiguous_unions: s.ambiguous_unions as u64,
                    overlaps: s.overlaps as u64,
                    untyped_bytes: s.untyped_bytes,
                };
                converted.push(NativeArchive {
                    name: w.name,
                    hash: pack::hash(w.bytes),
                    disc_size: w.bytes.len() as u32,
                    bytes: archive.to_bytes(),
                    quality,
                });
            }
            Ok(())
        })
        .with_context(|| format!("{name}"))?;
        Ok(converted)
    }

    pub fn walk(&self, file: &str, archive: &Archive) -> (bool, Walk) {
        let mut walker =
            Walker::new(&self.graph, &self.canonical, &self.macros, archive);
        let mut rooted = false;
        for (name, symbol) in archive.named_publics() {
            let name = String::from_utf8_lossy(name);
            // `bind:NAME=VALUE`: names the root's data refers to but doesn't
            // hold, such as the fighter kind of a fighter's archive
            walker.unbind_roots();
            if let Some(entry) = self.symbols.lookup(&name, file) {
                for attr in &entry.other {
                    if let Some((bound, value)) = attr
                        .strip_prefix("bind:")
                        .and_then(|b| b.split_once('='))
                        && let Some(value) = Expr::parse(value)
                    {
                        walker.bind_root(bound, &value);
                    }
                }
            }
            if let Some(&ty) = self.root_types.get(name.as_ref()) {
                // The loader gives the type; `dat_symbols.txt` may give how
                // many there are, for a root that is a table
                let count =
                    self.symbols.lookup(&name, file).and_then(|e| e.count);
                match count {
                    None | Some(Count::One) => {
                        walker.root(symbol.offset, ty, &name)
                    }
                    Some(Count::Exactly(n)) => {
                        walker.root_array(symbol.offset, ty, Some(n), &name)
                    }
                    Some(Count::Unbounded) => {
                        walker.root_array(symbol.offset, ty, None, &name)
                    }
                }
                rooted = true;
            } else if let Some(TypeSpec { name: ty, count }) =
                self.symbols.lookup(&name, file).and_then(|e| e.ty.as_ref())
            {
                let ty = self.symbol_types[ty];
                let offset = symbol.offset;
                match *count {
                    Count::One => walker.root(offset, ty, &name),
                    Count::Exactly(n) => {
                        walker.root_array(offset, ty, Some(n), &name)
                    }
                    Count::Unbounded => {
                        walker.root_array(offset, ty, None, &name)
                    }
                }
                rooted = true;
            }
        }
        (rooted, walker.finish())
    }

    /// The type of the object at `offset`, for display.
    pub fn object_type(&self, walk: &Walk, offset: u32) -> String {
        let renderer = Renderer::new(&self.graph, &self.canonical);
        walk.objects
            .get(&offset)
            .and_then(|types| types.first())
            .map_or_else(
                || "?".to_owned(),
                |&id| renderer.declare(Some(self.canonical.get(id).rep), ""),
            )
    }
}

/// Whether a file of this name holds archives (`ARCHIVE_FILES`): what
/// `Project::convert_file` converts.
pub fn is_archive_file(name: &str) -> bool {
    ARCHIVE_FILES.iter().any(|glob| archive_glob(glob, name))
}

/// Whether `name` matches `glob`, a `*` followed by a suffix.
fn archive_glob(glob: &str, name: &str) -> bool {
    glob.strip_prefix('*').is_some_and(|suffix| name.ends_with(suffix))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn archives_by_name() {
        assert!(is_archive_file("PlMrNr.dat"));
        assert!(is_archive_file("sub/GrTe.usd"));
        assert!(!is_archive_file("smash2.sem"));
        assert!(!is_archive_file("MvOpen.thp"));
    }
}
