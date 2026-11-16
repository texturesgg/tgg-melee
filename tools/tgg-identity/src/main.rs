// SPDX-License-Identifier: GPL-3.0-or-later
//! tgg-identity: the game's names, joined on what doesn't change when the
//! decomp renames something, so hooks and mods written against an old name
//! still find the function or variable under its new one.
//!
//!   tgg-identity export --symbols <SDK symbols.txt> --dwarf <melee.elf> -o <identity.json>
//!   tgg-identity map <old identity.json> <new identity.json> -o <map.json>
//!
//! A function, variable or static is its console address (symbols.txt's
//! `addr=`). A field is its record plus its console offset and bit. An enum
//! constant is its enum plus its value. A record or enum is its display name:
//! its own name, else the typedef naming it, else the member path it was
//! declared at (`Fighter::u`), as melee-dat's canonical types name them.
//!
//! `map` joins two identity files and lists every rename, and what a rename
//! can't describe: `changed` (a field's type changed) and `gone` (the
//! identity is no longer there). Nobody writes the map by hand.

use anyhow::{bail, Context, Result};
use melee_dat::dwarf::canonical::{CanonId, Canonical};
use melee_dat::dwarf::{TypeGraph, TypeKind};
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::path::PathBuf;

#[derive(Serialize, Deserialize, Default)]
struct Identity {
    /// Name ("name", or "file.c:name" for a static) to console address
    functions: BTreeMap<String, u32>,
    variables: BTreeMap<String, u32>,
    /// Record display name to its fields, by name
    records: BTreeMap<String, BTreeMap<String, Field>>,
    /// Enum display name to its constants, by name
    enums: BTreeMap<String, BTreeMap<String, i64>>,
}

#[derive(Serialize, Deserialize, Clone, PartialEq)]
struct Field {
    offset: u64,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    bits: Option<(u64, u64)>,
    #[serde(rename = "type")]
    ty: String,
}

#[derive(Serialize, Default)]
struct Map {
    functions: Vec<Renamed>,
    variables: Vec<Renamed>,
    fields: Vec<FieldRenamed>,
    enum_constants: Vec<ConstantRenamed>,
    /// Identities whose meaning a rename can't carry: a field's type changed
    changed: Vec<String>,
    /// Identities the new build doesn't have
    gone: Vec<String>,
}

#[derive(Serialize)]
struct Renamed {
    old: String,
    new: String,
    addr: String,
}

#[derive(Serialize)]
struct FieldRenamed {
    record: String,
    old: String,
    new: String,
    offset: u64,
}

#[derive(Serialize)]
struct ConstantRenamed {
    #[serde(rename = "enum")]
    enum_: String,
    old: String,
    new: String,
    value: i64,
}

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let get = |flag: &str| -> Option<PathBuf> {
        args.iter().position(|a| a == flag).and_then(|i| args.get(i + 1)).map(PathBuf::from)
    };
    match args.first().map(String::as_str) {
        Some("export") => {
            let (Some(symbols), Some(dwarf), Some(out)) = (get("--symbols"), get("--dwarf"), get("-o"))
            else {
                bail!("usage: tgg-identity export --symbols <symbols.txt> --dwarf <melee.elf> -o <identity.json>");
            };
            let identity = export(&symbols, &dwarf)?;
            write(&out, &identity)
        }
        Some("aliases") => {
            let (Some(map), Some(list)) = (args.get(1), args.get(2)) else {
                bail!("usage: tgg-identity aliases <map.json> <aliases.txt>");
            };
            aliases(map, list)
        }
        Some("map") => {
            let (Some(old), Some(new), Some(out)) = (args.get(1), args.get(2), get("-o")) else {
                bail!("usage: tgg-identity map <old identity.json> <new identity.json> -o <map.json>");
            };
            let map = map(&read(old)?, &read(new)?);
            write(&out, &map)
        }
        _ => bail!("usage: tgg-identity export ... | map ... | aliases ..."),
    }
}

fn read(path: &str) -> Result<Identity> {
    let text = std::fs::read_to_string(path).with_context(|| path.to_owned())?;
    serde_json::from_str(&text).with_context(|| path.to_owned())
}

fn write(path: &PathBuf, value: &impl Serialize) -> Result<()> {
    let mut text = serde_json::to_string_pretty(value)?;
    text.push('\n');
    std::fs::write(path, text).with_context(|| format!("{}", path.display()))
}

fn export(symbols: &PathBuf, dwarf: &PathBuf) -> Result<Identity> {
    let mut identity = Identity::default();

    // Functions and variables, from the SDK's symbols.txt and its addr= column
    let text = std::fs::read_to_string(symbols).with_context(|| format!("{}", symbols.display()))?;
    for line in text.lines() {
        let mut words = line.split_whitespace();
        let (Some(kind), Some(name)) = (words.next(), words.next()) else { continue };
        let Some(addr) = words.find_map(|w| w.strip_prefix("addr=0x")) else { continue };
        let addr = u32::from_str_radix(addr, 16).with_context(|| line.to_owned())?;
        match kind {
            "func" => identity.functions.insert(name.to_owned(), addr),
            "data" => identity.variables.insert(name.to_owned(), addr),
            _ => continue,
        };
    }

    // Records and enums, from the DWARF build (the console's layout)
    let graph = TypeGraph::load(dwarf)?;
    let canonical = Canonical::new(&graph);
    let display = |die: Option<u64>| -> String {
        die.and_then(|d| canonical.of(d))
            .map(|c| type_name(&graph, &canonical, c))
            .unwrap_or_else(|| "void".to_owned())
    };
    for (i, canon) in canonical.types.iter().enumerate() {
        let Some(name) = canon.display.clone() else { continue };
        let ty = canonical.ty(&graph, CanonId(i as u32));
        match &ty.kind {
            TypeKind::Record { declaration: false, members, .. } => {
                let fields = identity.records.entry(name).or_default();
                for m in members {
                    let Some(field) = m.name.map(|s| graph.str(s).to_owned()) else { continue };
                    // A bit field: its bit from the record's start (DWARF 5's
                    // data_bit_offset), and the byte that holds it
                    let bits = m.bit_size.map(|size| (m.bit_offset.unwrap_or(0), size));
                    fields.entry(field).or_insert(Field {
                        offset: m.offset.or(m.bit_offset.map(|b| b / 8)).unwrap_or(0),
                        bits,
                        ty: display(m.ty),
                    });
                }
            }
            TypeKind::Enum { enumerators, .. } => {
                let constants = identity.enums.entry(name).or_default();
                for e in enumerators {
                    if let Some(c) = e.name {
                        constants.entry(graph.str(c).to_owned()).or_insert(e.value);
                    }
                }
            }
            _ => {}
        }
    }
    // An enum with no name of its own (`enum { A, B };`) is keyed by its first
    // constant's value and count in the file it's declared in
    for (&die, ty) in &graph.types {
        let TypeKind::Enum { enumerators, .. } = &ty.kind else { continue };
        if canonical.of(die).is_some_and(|c| canonical.types[c.0 as usize].display.is_some()) {
            continue;
        }
        let (Some(first), Some(file)) = (enumerators.first(), ty.decl_file) else { continue };
        let key = format!("{}:{}+{}", graph.str(file), first.value, enumerators.len());
        let constants = identity.enums.entry(key).or_default();
        for e in enumerators {
            if let Some(c) = e.name {
                constants.entry(graph.str(c).to_owned()).or_insert(e.value);
            }
        }
    }
    Ok(identity)
}

/// A type as text, for telling a field whose type changed from one renamed
fn type_name(graph: &TypeGraph, canonical: &Canonical, id: CanonId) -> String {
    if let Some(name) = &canonical.types[id.0 as usize].display {
        return name.clone();
    }
    let ty = canonical.ty(graph, id);
    let inner = |die: Option<u64>| {
        die.and_then(|d| canonical.of(d))
            .map(|c| type_name(graph, canonical, c))
            .unwrap_or_else(|| "void".to_owned())
    };
    match &ty.kind {
        TypeKind::Pointer { target } => format!("{}*", inner(*target)),
        TypeKind::Const { target } | TypeKind::Volatile { target } | TypeKind::Restrict { target } => {
            inner(*target)
        }
        TypeKind::Typedef { target } => inner(*target),
        TypeKind::Array { element, dims } => {
            let dims: String = dims.iter().map(|d| format!("[{}]", d.map(|n| n.to_string()).unwrap_or_default())).collect();
            format!("{}{dims}", inner(*element))
        }
        TypeKind::Subroutine { .. } => "fn".to_owned(),
        _ => format!("{:?}", std::mem::discriminant(&ty.kind)),
    }
}

fn map(old: &Identity, new: &Identity) -> Map {
    let mut out = Map::default();

    // Functions and variables, by console address. A name the new build still
    // has at the same address is no rename. Of the rest, an old name whose
    // address now carries exactly one name the old build didn't have is
    // renamed to it; several names at one address can't be paired, and are
    // left for a person.
    for (olds, news, list, kind) in [
        (&old.functions, &new.functions, &mut out.functions, "function"),
        (&old.variables, &new.variables, &mut out.variables, "variable"),
    ] {
        let mut by_addr: BTreeMap<u32, Vec<&String>> = BTreeMap::new();
        for (n, &a) in news {
            if !olds.contains_key(n) {
                by_addr.entry(a).or_default().push(n);
            }
        }
        for (name, &addr) in olds {
            if news.get(name) == Some(&addr) {
                continue;
            }
            match by_addr.get(&addr).map(Vec::as_slice) {
                Some([new_name]) => list.push(Renamed {
                    old: name.clone(),
                    new: (*new_name).clone(),
                    addr: format!("0x{addr:08X}"),
                }),
                Some(several) => out.changed.push(format!(
                    "{kind} {name} (0x{addr:08X}): the address now has {}",
                    several.iter().map(|s| s.as_str()).collect::<Vec<_>>().join(", ")
                )),
                // Code that names it still builds, and reaches another symbol
                // (two names can trade places)
                None if news.contains_key(name) => out.changed.push(format!(
                    "{kind} {name}: moved from 0x{addr:08X} to 0x{:08X}, where the old build had {}",
                    news[name],
                    olds.iter()
                        .find(|(_, &a)| a == news[name])
                        .map(|(n, _)| n.as_str())
                        .unwrap_or("nothing")
                )),
                None => out.gone.push(format!("{kind} {name} (0x{addr:08X})")),
            }
        }
    }

    // Fields, by record and console offset (and bit), the same way: a field the
    // record still has is kept, and members of a union, which share an offset,
    // only pair when one name is new
    for (record, fields) in &old.records {
        let Some(new_fields) = new.records.get(record) else {
            out.gone.push(format!("record {record}"));
            continue;
        };
        for (name, field) in fields {
            if let Some(kept) = new_fields.get(name) {
                // The same name somewhere else in the record: code that names it
                // still builds, and reads other bytes
                if kept.offset != field.offset || kept.bits != field.bits {
                    out.changed.push(format!(
                        "field {record}.{name}: moved from +0x{:X} to +0x{:X}",
                        field.offset, kept.offset
                    ));
                }
                if kept.ty != field.ty {
                    out.changed.push(format!(
                        "field {record}.{name} (+0x{:X}): {} is now {}",
                        field.offset, field.ty, kept.ty
                    ));
                }
                continue;
            }
            let at: Vec<(&String, &Field)> = new_fields
                .iter()
                .filter(|(n, f)| !fields.contains_key(*n) && f.offset == field.offset && f.bits == field.bits)
                .collect();
            match at.as_slice() {
                [(new_name, new_field)] => {
                    out.fields.push(FieldRenamed {
                        record: record.clone(),
                        old: name.clone(),
                        new: (*new_name).clone(),
                        offset: field.offset,
                    });
                    if new_field.ty != field.ty {
                        out.changed.push(format!(
                            "field {record}.{name} (+0x{:X}) is now {new_name}, and its type {} is now {}",
                            field.offset, field.ty, new_field.ty
                        ));
                    }
                }
                [] => out.gone.push(format!("field {record}.{name} (+0x{:X})", field.offset)),
                several => out.changed.push(format!(
                    "field {record}.{name} (+0x{:X}): the offset now has {}",
                    field.offset,
                    several.iter().map(|(n, _)| n.as_str()).collect::<Vec<_>>().join(", ")
                )),
            }
        }
    }

    // Enum constants, by enum and value
    for (enum_, constants) in &old.enums {
        let Some(new_constants) = new.enums.get(enum_) else { continue };
        for (name, &value) in constants {
            if let Some(&now) = new_constants.get(name) {
                if now != value {
                    out.changed.push(format!(
                        "enum constant {enum_}::{name}: {value} is now {now}"
                    ));
                }
                continue;
            }
            let olds_at: Vec<_> = constants.iter().filter(|(_, &v)| v == value).collect();
            let news_at: Vec<_> = new_constants.iter().filter(|(_, &v)| v == value).collect();
            // One name for the value on each side: a rename. Several (aliases of
            // one value) can't be paired by value alone.
            if olds_at.len() == 1 && news_at.len() == 1 {
                out.enum_constants.push(ConstantRenamed {
                    enum_: enum_.clone(),
                    old: name.clone(),
                    new: news_at[0].0.clone(),
                    value,
                });
            } else {
                out.gone.push(format!("enum constant {enum_}::{name} ({value})"));
            }
        }
    }
    out
}

/// Folds a map's function and variable renames into the aliases list: each old
/// name points at its new one, and an alias that pointed at a name this map
/// renames points at the newer name, so a mod three syncs old still builds.
fn aliases(map_path: &str, list_path: &str) -> Result<()> {
    #[derive(Deserialize)]
    struct Rename {
        old: String,
        new: String,
    }
    #[derive(Deserialize)]
    struct MapIn {
        functions: Vec<Rename>,
        variables: Vec<Rename>,
    }
    let map: MapIn = serde_json::from_str(&std::fs::read_to_string(map_path).with_context(|| map_path.to_owned())?)
        .with_context(|| map_path.to_owned())?;
    let text = std::fs::read_to_string(list_path).with_context(|| list_path.to_owned())?;
    let header: String = text.lines().take_while(|l| l.starts_with('#')).map(|l| format!("{l}\n")).collect();
    let mut list: BTreeMap<String, String> = text
        .lines()
        .filter(|l| !l.starts_with('#'))
        .filter_map(|l| l.split_once(char::is_whitespace))
        .map(|(o, n)| (o.to_owned(), n.trim().to_owned()))
        .collect();
    let renames: BTreeMap<&str, &str> =
        map.functions.iter().chain(&map.variables).map(|r| (r.old.as_str(), r.new.as_str())).collect();
    for now in list.values_mut() {
        if let Some(newer) = renames.get(now.as_str()) {
            *now = (*newer).to_owned();
        }
    }
    for (old, new) in &renames {
        list.insert((*old).to_owned(), (*new).to_owned());
    }
    // A name that's the game's again isn't an alias any more
    list.retain(|old, now| old != now);
    let mut out = header;
    for (old, now) in &list {
        out.push_str(&format!("{old} {now}\n"));
    }
    std::fs::write(list_path, out).with_context(|| list_path.to_owned())
}
