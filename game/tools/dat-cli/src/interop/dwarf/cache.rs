//! A compact, derived form of a [`TypeGraph`] for tools that run many times
//! against the same DWARF.
//!
//! The DWARF repeats every header's types in every unit, and deduplicating
//! them takes seconds and gigabytes. The cache keeps one DIE per canonical
//! type, with every type reference pointing to those, plus what is
//! otherwise computed from the rest of the DWARF: the macros, the types
//! the loaders load each root name as, and the globals annotation
//! expressions read.

use super::{
    DieId, Global, Type, TypeGraph, TypeKind,
    canonical::Canonical,
    roots::{RootName, roots},
};
use crate::walk::macros;
use anyhow::{Context, Result};
use serde::{Deserialize, Serialize};
use std::{
    collections::{BTreeMap, BTreeSet, HashMap},
    fs,
    path::Path,
};

#[derive(Serialize, Deserialize)]
pub struct TypesFile {
    /// Only the canonical types' representatives; no variables, and only the
    /// globals (with their contents) that annotation expressions read.
    pub graph: TypeGraph,
    /// Macros and enum constants, for annotation expressions.
    #[serde(with = "crate::serde::sorted_map")]
    pub macros: HashMap<String, String>,
    /// The type each root name is loaded as, by the loaders the DWARF
    /// records.
    pub roots: BTreeMap<String, DieId>,
}

impl TypesFile {
    /// `symbols` is the text of `dat_symbols.txt`, whose attributes are
    /// expressions too.
    pub fn build(graph: &TypeGraph, symbols: &str) -> Self {
        let canonical = Canonical::new(graph);
        let rep = |die: DieId| {
            canonical.of(die).map_or(die, |id| canonical.get(id).rep)
        };
        let mut roots_by_name = BTreeMap::new();
        for root in roots(graph, &canonical) {
            if let (RootName::Literal(name), Some(ty)) = (root.name, root.ty) {
                roots_by_name.entry(name).or_insert(rep(ty));
            }
        }
        // The globals annotation expressions read from the code: the tables
        // of command lengths `DAT_SCRIPT`s use, and counts like
        // `CostumeListsForeachCharacter[ftData::kind].numCostumes`
        let mut globals = HashMap::new();
        let mut sections: Vec<(u64, Vec<u8>)> = Vec::new();
        for name in expression_names(graph, symbols) {
            let Some(name) = graph.strings.get(&name) else {
                continue;
            };
            let Some(global) = graph.globals.get(&name) else {
                continue;
            };
            let size = global.ty.and_then(|ty| canonical.byte_size(graph, ty));
            let bytes = size.and_then(|size| graph.bytes(global.address, size as usize));
            if let Some(bytes) = bytes
                && !sections.iter().any(|(at, _)| *at == global.address)
            {
                sections.push((global.address, bytes.to_vec()));
            }
            globals.insert(
                name,
                Global {
                    ty: global.ty.map(rep),
                    address: global.address,
                },
            );
        }
        let types = canonical
            .types
            .iter()
            .map(|t| {
                let mut ty = graph.types[&t.rep].clone();
                remap(&mut ty, &rep);
                (t.rep, ty)
            })
            .collect();
        let compact = TypeGraph {
            strings: graph.strings.clone(),
            units: graph
                .units
                .iter()
                .map(|u| super::Unit {
                    name: u.name,
                    address_size: u.address_size,
                    macros: Vec::new(),
                })
                .collect(),
            types,
            globals,
            source_hash: graph.source_hash,
            sections,
            ..TypeGraph::default()
        };
        TypesFile {
            graph: compact,
            macros: macros(graph),
            roots: roots_by_name,
        }
    }

    pub fn load(path: &Path) -> Result<Self> {
        let bytes =
            fs::read(path).with_context(|| format!("{}", path.display()))?;
        postcard::from_bytes(&bytes)
            .with_context(|| format!("{}", path.display()))
    }

    /// The file's contents. Equal types give equal bytes.
    pub fn to_bytes(&self) -> Result<Vec<u8>> {
        Ok(postcard::to_stdvec(self)?)
    }

    pub fn save(&self, path: &Path) -> Result<()> {
        fs::write(path, self.to_bytes()?)
            .with_context(|| format!("{}", path.display()))
    }
}

/// Every identifier the annotation expressions mention, directly or through
/// the macros they use: the candidates for globals of the code.
fn expression_names(graph: &TypeGraph, symbols: &str) -> BTreeSet<String> {
    let mut text = Vec::new();
    for ty in graph.types.values() {
        let members = match &ty.kind {
            TypeKind::Record { members, .. } => members.as_slice(),
            _ => &[],
        };
        let annotations = ty
            .annotations
            .iter()
            .chain(members.iter().flat_map(|m| &m.annotations));
        text.extend(
            annotations.filter_map(|a| Some(graph.str(a.value?).to_owned())),
        );
    }
    // `dat_symbols.txt` attributes follow `//` on a line
    text.extend(symbols.lines().filter_map(|l| {
        l.split_once("//").map(|(_, attrs)| attrs.to_owned())
    }));
    let macros = macros(graph);
    let mut names = BTreeSet::new();
    while let Some(next) = text.pop() {
        for name in identifiers(&next) {
            if names.insert(name.to_owned())
                && let Some(body) = macros.get(name)
            {
                text.push(body.clone());
            }
        }
    }
    names
}

fn identifiers(text: &str) -> impl Iterator<Item = &str> {
    text.split(|c: char| !(c.is_ascii_alphanumeric() || c == '_'))
        .filter(|w| w.starts_with(|c: char| c.is_ascii_alphabetic() || c == '_'))
}

/// Point every type reference of `ty` at its representative.
fn remap(ty: &mut Type, rep: &impl Fn(DieId) -> DieId) {
    let one = |die: &mut Option<DieId>| {
        if let Some(d) = die {
            *d = rep(*d);
        }
    };
    match &mut ty.kind {
        TypeKind::Pointer { target }
        | TypeKind::Typedef { target }
        | TypeKind::Const { target }
        | TypeKind::Volatile { target }
        | TypeKind::Restrict { target } => one(target),
        TypeKind::Array { element, .. } => one(element),
        TypeKind::Record { members, .. } => {
            for member in members {
                one(&mut member.ty);
            }
        }
        TypeKind::Enum { underlying, .. } => one(underlying),
        TypeKind::Subroutine { ret, params, .. } => {
            one(ret);
            for param in params {
                one(param);
            }
        }
        TypeKind::Base { .. } | TypeKind::Unspecified => {}
    }
}
