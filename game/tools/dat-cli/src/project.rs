//! The port's side of the archives: the types and symbols they are walked
//! with, and the conversion of whole files, which `melee-dat convert` and
//! programs that link this crate (through `convert_file`) share.
//!
//! It walks the public symbols the way `melee-dat`'s own commands do
//! (`cmd/project.rs`): types from the loaders, then `dat_symbols.txt`, and the
//! loaders' bindings. It leaves out the aliases, which type data nothing in
//! the game reaches. On top of that, what the port needs:
//! - the English `.usd` files, which `dat_symbols.txt` doesn't list, take the
//!   entries of their `.dat` for the public symbols both have;
//! - the demo motions (`ftDemo...MotionFile...`), archives packed one after
//!   another inside a root, which the game copies out and loads one at a
//!   time, are each converted;
//! - in a file `dat_symbols.txt` doesn't list, as a mod's costume or stage
//!   file or a demo motion, a public symbol no loader types takes a type from
//!   HSD's exporter's naming (`NAMED`). A file it lists is left as upstream
//!   walks it, since a root typed out of turn would claim objects before the
//!   roots that bind their conditions reach them.

use crate::{
    convert::Converter,
    dwarf::{
        DieId, TypeGraph,
        cache::TypesFile,
        canonical::Canonical,
        render::Renderer,
        roots::{RootName, roots},
    },
    hsd::{Archive, archive_name},
    pack,
    symbols::{Count, Entry, SymbolFile},
    walk::{Walk, Walker, macros},
};
use anyhow::{Context, Result};
use std::{
    collections::{BTreeMap, HashMap},
    fs,
    path::Path,
};

/// Files that hold archives, by name: what `convert_file` converts.
pub const ARCHIVE_FILES: [&str; 2] = ["*.dat", "*.usd"];

/// Types by HSD's exporter's naming, for public symbols nothing else types:
/// a suffix, the type, and whether it runs to the next symbol. The first
/// match wins. Palettes are `HSD_TlutData`, the `DAT_BLOB` type
/// `HSD_TlutDesc::lut` gives them, so they stay big-endian whichever of the
/// two the walk reaches first.
const NAMED: [(&str, &str, bool); 9] = [
    ("_figatree", "FigaTree", false),
    ("_matanim_joint", "HSD_MatAnimJoint", false),
    ("_shapeanim_joint", "HSD_ShapeAnimJoint", false),
    ("_animjoint", "HSD_AnimJoint", false),
    ("_joint", "HSD_Joint", false),
    ("_camanim", "HSD_CameraAnim", false),
    ("_tlut_desc", "HSD_TlutDesc", false),
    ("_image", "u8", true),
    ("_tlut", "HSD_TlutData", true),
];

/// Everything a walk needs, loaded once. Walking and converting only read
/// it, so one value serves any number of threads.
pub struct Project {
    pub graph: TypeGraph,
    pub canonical: Canonical,
    pub macros: HashMap<String, String>,
    /// Types of the root names loaders record; one type per name.
    pub root_types: BTreeMap<String, DieId>,
    /// Values bound while resolving root names in loader tables.
    pub root_bindings: BTreeMap<String, Vec<(String, u64)>>,
    /// `dat_symbols.txt`: types for names no loader records, and counts
    /// for any root.
    pub symbols: SymbolFile,
    pub symbol_types: BTreeMap<String, DieId>,
    /// `NAMED`'s types, and `SisTable`.
    named_types: BTreeMap<&'static str, DieId>,
    /// The archives `dat_symbols.txt` lists.
    listed: std::collections::BTreeSet<String>,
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
        let types_bytes =
            fs::read(types).with_context(|| format!("{}", types.display()))?;
        let types_file = TypesFile::load(types)?;
        let symbols_text = fs::read_to_string(symbols)
            .with_context(|| format!("{}", symbols.display()))?;
        let fingerprint =
            pack::fingerprint(pack::hash(&types_bytes), symbols_text.as_bytes());
        let project = Self::new(
            types_file.graph,
            types_file.macros,
            types_file.roots,
            types_file.root_bindings,
            &symbols_text,
        )
        .with_context(|| format!("{}", symbols.display()))?;
        Ok((project, fingerprint))
    }

    /// From the DWARF build itself, as `melee-dat`'s own commands load it.
    /// The second value is as for `open`, from the ELF's bytes.
    pub fn open_dwarf(dwarf: &Path, symbols: &Path) -> Result<(Self, u64)> {
        let elf =
            fs::read(dwarf).with_context(|| format!("{}", dwarf.display()))?;
        let graph = TypeGraph::load(dwarf)?;
        let canonical = Canonical::new(&graph);
        let macros = macros(&graph);
        let mut root_types = BTreeMap::new();
        let mut root_bindings = BTreeMap::new();
        for root in roots(&graph, &canonical) {
            let RootName::Literal(name) = root.name else {
                continue;
            };
            if !root.bindings.is_empty() {
                root_bindings.entry(name.clone()).or_insert(root.bindings);
            }
            if let Some(ty) = root.ty {
                root_types.entry(name).or_insert(ty);
            }
        }
        let symbols_text = fs::read_to_string(symbols)
            .with_context(|| format!("{}", symbols.display()))?;
        let fingerprint =
            pack::fingerprint(pack::hash(&elf), symbols_text.as_bytes());
        let project =
            Self::new(graph, macros, root_types, root_bindings, &symbols_text)
                .with_context(|| format!("{}", symbols.display()))?;
        Ok((project, fingerprint))
    }

    pub fn new(
        graph: TypeGraph,
        macros: HashMap<String, String>,
        root_types: BTreeMap<String, DieId>,
        root_bindings: BTreeMap<String, Vec<(String, u64)>>,
        symbols: &str,
    ) -> Result<Self> {
        let canonical = Canonical::new(&graph);
        let symbols = SymbolFile::parse(symbols)?;
        let mut symbol_types = BTreeMap::new();
        for entry in symbols.entries() {
            let Some(ty) = &entry.ty else { continue };
            let die = canonical
                .lookup(&graph, ty)
                .first()
                .copied()
                .with_context(|| format!("{entry}: no type `{ty}`"))?;
            symbol_types.insert(ty.clone(), die);
        }
        let mut named_types = BTreeMap::new();
        for ty in NAMED.iter().map(|(_, ty, _)| *ty).chain(["SisTable"]) {
            let die = canonical
                .lookup(&graph, ty)
                .first()
                .copied()
                .with_context(|| format!("no type `{ty}`"))?;
            named_types.insert(ty, die);
        }
        let listed = symbols.entries().map(|e| e.archive.clone()).collect();
        Ok(Project {
            graph,
            canonical,
            macros,
            root_types,
            root_bindings,
            symbols,
            symbol_types,
            named_types,
            listed,
        })
    }

    /// Walk the archives in one file: the file itself (several, for a
    /// packed file), and the demo motions packed inside its roots.
    pub fn walk_file(
        &self,
        file: &str,
        bytes: &[u8],
        mut each: impl FnMut(Walked) -> Result<()>,
    ) -> Result<()> {
        let archives = Archive::parse_packed(bytes)?;
        for (at, archive) in &archives {
            let (rooted, result) = self.walk(file, *at, archive);
            let size = archive.header.file_size as usize;
            each(Walked {
                file,
                name: archive_name(file, *at),
                archive,
                bytes: &bytes[*at..*at + size],
                rooted,
                result,
            })?;
            for (public, symbol) in archive.named_publics() {
                let public = String::from_utf8_lossy(public);
                if !is_packed_root(&public) {
                    continue;
                }
                let Some(data) = archive.data.get(symbol.offset as usize..)
                else {
                    continue;
                };
                for (inner_at, inner) in archive_run(data) {
                    let (rooted, result) = self.walk(file, usize::MAX, &inner);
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

    /// The `dat_symbols.txt` entry for a public symbol of the archive at
    /// `at` in `file`: the one at its address, else the one of its name in
    /// the same file (a mod's version of the file), or for a `.usd` in its
    /// `.dat`. An archive packed inside a root (`at` is `usize::MAX`) has
    /// none.
    fn entry(
        &self,
        name: &str,
        file: &str,
        at: usize,
        address: u32,
    ) -> Option<&Entry> {
        if at == usize::MAX {
            return None;
        }
        let archive = archive_name(file, at);
        if let Some(entry) = self.symbols.lookup(name, &archive, address) {
            return Some(entry);
        }
        let by_name = |archive: &str| {
            self.symbols
                .entries()
                .find(|e| e.archive == archive && e.name == name)
        };
        by_name(&archive).or_else(|| {
            let dat = format!("{}.dat", file.strip_suffix(".usd")?);
            by_name(&archive_name(&dat, at))
        })
    }

    /// The type a public symbol is loaded as, and how many: from its
    /// loader, or else from `dat_symbols.txt`.
    pub fn root(
        &self,
        name: &str,
        file: &str,
        at: usize,
        address: u32,
    ) -> Option<(DieId, Count)> {
        // SISLib's text tables: glyph images, widths and NUL-ended strings,
        // which `dat_symbols.txt` gives as pointers to bytes, and the text
        // code reads to each string's end. The trophy text's are
        // `SIS_ToyDataExp`, and in English `SIS_ToyData_E` and
        // `SIS_ToyDataExp_E`.
        let sis = name.strip_suffix("_E").unwrap_or(name);
        if sis.starts_with("SIS_") && (sis.ends_with("Data") || sis.ends_with("DataExp")) {
            return Some((self.named_types["SisTable"], Count::One));
        }
        let entry = self.entry(name, file, at, address);
        let count = entry.and_then(|e| e.count).unwrap_or(Count::One);
        if let Some(&ty) = self.root_types.get(name) {
            return Some((ty, count));
        }
        if let Some(ty) = entry.and_then(|e| e.ty.as_ref()) {
            return Some((self.entry_type(name, ty), count));
        }
        if self.listed.contains(&archive_name(file, at)) {
            return None;
        }
        let (_, ty, extent) =
            NAMED.iter().find(|(suffix, _, _)| name.ends_with(suffix))?;
        let count = if *extent { Count::Unbounded } else { Count::One };
        Some((self.named_types[ty], count))
    }

    /// Walk an archive from its public symbols. `at` is where it is in
    /// `file`, or `usize::MAX` for one packed inside a root.
    pub fn walk(&self, file: &str, at: usize, archive: &Archive) -> (bool, Walk) {
        let mut walker =
            Walker::new(&self.graph, &self.canonical, &self.macros, archive);
        let mut rooted = false;
        for (name, symbol) in archive.named_publics() {
            let name = String::from_utf8_lossy(name);
            let Some((ty, count)) = self.root(&name, file, at, symbol.offset)
            else {
                continue;
            };
            let bindings = self
                .root_bindings
                .get(name.as_ref())
                .map(Vec::as_slice)
                .unwrap_or_default();
            root(&mut walker, symbol.offset, ty, count, &name, bindings);
            rooted = true;
        }
        // `dat_symbols.txt`'s aliases, entries at addresses no public symbol
        // names, type data nothing in the game reaches, for upstream's samples.
        // Converting it would only grow the archives in memory (its pointers
        // widen), which the game's heaps don't have room for.
        (rooted, walker.finish())
    }

    /// The type a `dat_symbols.txt` entry gives. Palettes stay big-endian:
    /// the entries type them as `u16`, and the game uploads them as they
    /// are, as `HSD_TlutDesc::lut` says (`HSD_TlutData`).
    fn entry_type(&self, name: &str, ty: &str) -> DieId {
        if ty == "u16" && name.ends_with("_tlut") {
            return self.named_types["HSD_TlutData"];
        }
        self.symbol_types[ty]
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

fn root(
    walker: &mut Walker,
    offset: u32,
    ty: DieId,
    count: Count,
    name: &str,
    bindings: &[(String, u64)],
) {
    match count {
        Count::One => walker.root(offset, ty, name, bindings),
        Count::Exactly(n) => {
            walker.root_array(offset, ty, Some(n), name, bindings)
        }
        Count::Unbounded => walker.root_array(offset, ty, None, name, bindings),
        Count::Terminated(value) => {
            let n = walker.terminated_count(offset, ty, value);
            walker.root_array(offset, ty, n, name, bindings)
        }
    }
}

/// Whether a root holds archives packed one after another: the demo
/// motions (`ftDemoIntroMotionFileMario` and the like).
fn is_packed_root(name: &str) -> bool {
    name.starts_with("ftDemo") && name.contains("MotionFile")
}

/// The archives packed one after another at the start of `bytes`, each at
/// a multiple of 32, up to the first thing that isn't one.
pub fn archive_run(bytes: &[u8]) -> Vec<(usize, Archive<'_>)> {
    let mut archives = Vec::new();
    let mut offset = 0;
    while offset + 4 <= bytes.len() {
        let rest = &bytes[offset..];
        let size = u32::from_be_bytes([rest[0], rest[1], rest[2], rest[3]])
            as usize;
        if size == 0 || size > rest.len() {
            break;
        }
        let Ok(archive) = Archive::parse(&rest[..size]) else {
            break;
        };
        archives.push((offset, archive));
        offset += size.next_multiple_of(32);
    }
    archives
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

    #[test]
    fn packed_roots_by_name() {
        assert!(is_packed_root("ftDemoEndingMotionFileMario"));
        assert!(!is_packed_root("ftDataMario"));
    }
}
