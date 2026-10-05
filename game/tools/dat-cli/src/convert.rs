//! Converts a walked archive to the layout a 64-bit little-endian build of
//! the game reads: scalars little-endian, pointers 8 bytes, bitfields
//! allocated from the least significant bit, and every field at the offset
//! that layout gives it.
//!
//! What the walk typed is converted field by field. Bytes it did not type
//! (texels, vertex arrays, display lists, `DAT_BLOB` formats and anything
//! unreached) are copied as they are: the GX layer reads them in the
//! console's byte order. `DAT_SCRIPT` commands keep their 32-bit words in
//! the console's byte order too, which the game reads with big-endian
//! storage order to keep their bitfields; a pointer in a command becomes
//! the offset of its target from the word itself, also big-endian.

use crate::{
    dwarf::{
        DieId, Member, TypeGraph, TypeKind, annotation::DatTag,
        canonical::Canonical,
    },
    hsd::Archive,
    walk::Walk,
};
use std::collections::{BTreeMap, HashMap};

/// The ABI a layout is computed for.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Abi {
    pub pointer: u64,
}

pub const GAMECUBE: Abi = Abi { pointer: 4 };
pub const NATIVE: Abi = Abi { pointer: 8 };

/// Where a member is in a record's layout.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Place {
    Bytes(u64),
    /// A bitfield: its first bit from the start of the record, counted in
    /// allocation order (from the most significant bit on the GameCube, the
    /// least significant natively), and its width.
    Bits(u64, u64),
}

#[derive(Debug, Clone)]
pub struct Layout {
    pub size: u64,
    pub align: u64,
    /// For records, each member's place, in declaration order.
    pub members: Vec<Place>,
}

/// Computes layouts the way the System V ABIs do for these types.
pub struct Layouts<'g> {
    graph: &'g TypeGraph,
    canonical: &'g Canonical,
    abi: Abi,
    cache: HashMap<DieId, Option<Layout>>,
}

impl<'g> Layouts<'g> {
    pub fn new(graph: &'g TypeGraph, canonical: &'g Canonical, abi: Abi) -> Self {
        Layouts {
            graph,
            canonical,
            abi,
            cache: HashMap::new(),
        }
    }

    /// Typedefs, qualifiers and declarations looked through.
    pub fn resolve(&self, mut die: DieId) -> Option<DieId> {
        loop {
            let ty = self.graph.types.get(&die)?;
            match &ty.kind {
                TypeKind::Typedef { target }
                | TypeKind::Const { target }
                | TypeKind::Volatile { target }
                | TypeKind::Restrict { target } => die = (*target)?,
                TypeKind::Record {
                    declaration: true, ..
                } => {
                    let id = self.canonical.of(die)?;
                    let definition =
                        self.canonical.definition(self.graph, id)?;
                    return Some(self.canonical.get(definition).rep);
                }
                _ => return Some(die),
            }
        }
    }

    /// Whether `die` is an integer as wide as a pointer, and if so whether
    /// it's signed. The DWARF comes from the GameCube build, where these
    /// typedefs name 4-byte types.
    pub fn pointer_sized(&self, mut die: DieId) -> Option<bool> {
        const NAMES: [(&str, bool); 4] = [
            ("uintptr_t", false),
            ("intptr_t", true),
            ("size_t", false),
            ("ptrdiff_t", true),
        ];
        loop {
            let ty = self.graph.types.get(&die)?;
            match &ty.kind {
                TypeKind::Typedef { target } => {
                    let name = ty.name.map(|n| self.graph.str(n));
                    if let Some(&(_, signed)) =
                        NAMES.iter().find(|(n, _)| Some(*n) == name)
                    {
                        return Some(signed);
                    }
                    die = (*target)?;
                }
                TypeKind::Const { target }
                | TypeKind::Volatile { target }
                | TypeKind::Restrict { target } => die = (*target)?,
                _ => return None,
            }
        }
    }

    pub fn layout(&mut self, die: DieId) -> Option<Layout> {
        if self.pointer_sized(die).is_some() {
            let size = self.abi.pointer;
            return Some(Layout {
                size,
                align: size,
                members: Vec::new(),
            });
        }
        let die = self.resolve(die)?;
        if let Some(layout) = self.cache.get(&die) {
            return layout.clone();
        }
        let layout = self.compute(die);
        self.cache.insert(die, layout.clone());
        layout
    }

    fn compute(&mut self, die: DieId) -> Option<Layout> {
        let graph = self.graph;
        let ty = &graph.types[&die];
        let scalar = |size: u64| Layout {
            size,
            align: size.max(1),
            members: Vec::new(),
        };
        match &ty.kind {
            TypeKind::Base { .. } => Some(scalar(ty.byte_size?)),
            TypeKind::Enum { underlying, .. } => match ty.byte_size {
                Some(size) => Some(scalar(size)),
                None => self.layout((*underlying)?),
            },
            TypeKind::Pointer { .. } => Some(scalar(self.abi.pointer)),
            TypeKind::Array { element, dims } => {
                let element = self.layout((*element)?)?;
                // An unbounded array takes no room in its record
                let count: u64 = dims.iter().map(|d| d.unwrap_or(0)).product();
                Some(Layout {
                    size: element.size * count,
                    align: element.align,
                    members: Vec::new(),
                })
            }
            TypeKind::Record {
                union: true,
                members,
                ..
            } => {
                let (mut size, mut align) = (0, 1);
                for member in members {
                    let layout = self.layout(member.ty?)?;
                    size = size.max(layout.size);
                    align = align.max(layout.align);
                }
                Some(Layout {
                    size: size.next_multiple_of(align),
                    align,
                    members: vec![Place::Bytes(0); members.len()],
                })
            }
            TypeKind::Record {
                union: false,
                members,
                ..
            } => {
                let (mut bits, mut align) = (0u64, 1u64);
                let mut places = Vec::with_capacity(members.len());
                for member in members {
                    let layout = self.layout(member.ty?)?;
                    align = align.max(layout.align);
                    match member.bit_size {
                        Some(width) => {
                            let unit = layout.size * 8;
                            if width == 0 {
                                bits = bits.next_multiple_of(unit);
                            } else if bits / unit != (bits + width - 1) / unit {
                                bits = bits.next_multiple_of(unit);
                            }
                            places.push(Place::Bits(bits, width));
                            bits += width;
                        }
                        None => {
                            bits = bits.next_multiple_of(layout.align * 8);
                            places.push(Place::Bytes(bits / 8));
                            bits += layout.size * 8;
                        }
                    }
                }
                Some(Layout {
                    size: bits.div_ceil(8).next_multiple_of(align),
                    align,
                    members: places,
                })
            }
            _ => None,
        }
    }
}

/// Whether the GameCube layout computed for `die` matches its DWARF: a
/// mismatch means the rules above miss something (packing, say), and the
/// native layout can't be trusted either.
pub fn check_gamecube(layouts: &mut Layouts, die: DieId) -> Result<(), String> {
    let Some(die) = layouts.resolve(die) else {
        return Ok(());
    };
    let graph = layouts.graph;
    let ty = &graph.types[&die];
    let Some(layout) = layouts.layout(die) else {
        return Err("no layout".into());
    };
    if let Some(size) = ty.byte_size
        && size != layout.size
    {
        return Err(format!("size {size:#X}, computed {:#X}", layout.size));
    }
    if let TypeKind::Record { members, .. } = &ty.kind {
        for (member, place) in members.iter().zip(&layout.members) {
            let actual = match (member.bit_size, member.bit_offset) {
                (Some(width), Some(bit)) => Place::Bits(bit, width),
                _ => Place::Bytes(member.offset.unwrap_or(0)),
            };
            if actual != *place {
                let name = member.name.map_or("?", |n| graph.str(n));
                return Err(format!("{name} at {actual:?}, computed {place:?}"));
            }
        }
    }
    Ok(())
}

/// What became of the archive's relocations and objects.
#[derive(Debug, Default, Clone)]
pub struct Stats {
    pub typed_bytes: u64,
    pub raw_bytes: u64,
    pub script_bytes: u64,
    /// Raw bytes that are neither a `DAT_BLOB` nor byte data the walk
    /// reached: anything the game reads there as a wider scalar is read
    /// in the wrong byte order.
    pub untyped_bytes: u64,
    pub pointers: usize,
    pub script_pointers: usize,
    pub externs: usize,
    /// Relocated words outside anything typed: copied as they are, so they
    /// do not work.
    pub raw_relocs: usize,
    /// Pointers to a place inside an object that is not the start of a
    /// field, mapped from the nearest field before it.
    pub interior: usize,
    /// Non-zero pointer fields that aren't relocated.
    pub unrelocated: usize,
    pub ambiguous_unions: usize,
    /// Objects overlapping another without being inside it; skipped.
    pub overlaps: usize,
    /// Types whose GameCube layout doesn't match the DWARF.
    pub layout_mismatches: BTreeMap<String, String>,
}

#[derive(Debug, Clone, Copy)]
enum Kind {
    Typed(DieId, u64),
    Script,
    /// A `DAT_BLOB` format, copied as it is.
    Blob,
    /// Bytes no type covers, copied as they are.
    Raw,
}

#[derive(Debug, Clone, Copy)]
struct Span {
    src: u32,
    end: u32,
    kind: Kind,
    dst: u64,
}

/// An archive in the native layout.
#[derive(Debug, Default)]
pub struct Converted {
    pub data: Vec<u8>,
    /// Offsets of 8-byte words holding the offset of their target; the
    /// loader adds the data's address to each.
    pub pointers: Vec<u32>,
    /// Public symbols: offset and name.
    pub publics: Vec<(u32, Vec<u8>)>,
    /// Words the loader points at another archive's symbol: offset and
    /// name.
    pub externs: Vec<(u32, Vec<u8>)>,
    pub stats: Stats,
}

pub struct Converter<'a> {
    graph: &'a TypeGraph,
    native: Layouts<'a>,
    gamecube: Layouts<'a>,
    canonical: &'a Canonical,
    archive: &'a Archive<'a>,
    walk: &'a Walk,
    relocs: std::collections::HashSet<u32>,
    externs: BTreeMap<u32, &'a [u8]>,
    out: Vec<u8>,
    /// Where each converted field, element and object went.
    map: BTreeMap<u32, u64>,
    /// Where the end of each typed object went, for pointers one past it.
    /// Only a fallback: the next object often starts at the same offset,
    /// and a pointer there means that object.
    ends: BTreeMap<u32, u64>,
    /// Pointer words to fill once everything is placed: where, and the
    /// offset they point to in the original data.
    slots: Vec<(u64, u32)>,
    script_slots: Vec<(u64, u32)>,
    /// Typed objects another object starts inside, by start: each ends
    /// where the other begins.
    cut: HashMap<u32, u32>,
    /// While converting a cut object: where it ends.
    limit: Option<u32>,
    stats: Stats,
}

impl<'a> Converter<'a> {
    pub fn new(
        graph: &'a TypeGraph,
        canonical: &'a Canonical,
        archive: &'a Archive<'a>,
        walk: &'a Walk,
    ) -> Self {
        Converter {
            graph,
            native: Layouts::new(graph, canonical, NATIVE),
            gamecube: Layouts::new(graph, canonical, GAMECUBE),
            canonical,
            archive,
            walk,
            relocs: archive.relocs.iter().copied().collect(),
            externs: archive.extern_slots(),
            out: Vec::new(),
            map: BTreeMap::new(),
            ends: BTreeMap::new(),
            slots: Vec::new(),
            script_slots: Vec::new(),
            cut: HashMap::new(),
            limit: None,
            stats: Stats::default(),
        }
    }

    pub fn convert(mut self) -> Converted {
        let spans = self.spans();
        let size = spans.last().map_or(0, |s| {
            s.dst + self.native_size(s)
        });
        self.out = vec![0; size as usize];
        for span in &spans {
            match span.kind {
                Kind::Raw | Kind::Blob => {
                    let len = (span.end - span.src) as usize;
                    let src = &self.archive.data[span.src as usize..][..len];
                    self.out[span.dst as usize..][..len].copy_from_slice(src);
                    self.stats.raw_bytes += len as u64;
                    self.stats.raw_relocs += (span.src..span.end)
                        .filter(|at| self.relocs.contains(at))
                        .count();
                    if let Kind::Raw = span.kind {
                        self.stats.untyped_bytes +=
                            len as u64 - self.bytes_within(span.src, span.end);
                    }
                }
                Kind::Script => self.script(span),
                Kind::Typed(die, count) => {
                    let Some(layout) = self.native.layout(die) else {
                        continue;
                    };
                    let src_size = (span.end - span.src) as u64 / count.max(1);
                    self.limit = self.cut.get(&span.src).copied();
                    for i in 0..count {
                        let src = span.src + (i * src_size) as u32;
                        let dst = span.dst + i * layout.size;
                        self.value(src, die, dst);
                    }
                    self.limit = None;
                    let size = self.native_size(span);
                    self.ends.entry(span.end).or_insert(span.dst + size);
                    self.stats.typed_bytes += size;
                }
            }
        }

        let mut pointers = Vec::with_capacity(self.slots.len());
        for (at, target) in std::mem::take(&mut self.slots) {
            let dst = self.locate(&spans, target);
            self.out[at as usize..][..8].copy_from_slice(&dst.to_le_bytes());
            pointers.push(at as u32);
        }
        for (at, target) in std::mem::take(&mut self.script_slots) {
            let dst = self.locate(&spans, target);
            let relative = (dst as i64 - at as i64) as i32;
            self.out[at as usize..][..4].copy_from_slice(&relative.to_be_bytes());
        }
        pointers.sort_unstable();
        self.stats.pointers = pointers.len();

        let publics = self
            .archive
            .named_publics()
            .map(|(name, symbol)| {
                (self.locate(&spans, symbol.offset) as u32, name.to_vec())
            })
            .collect();
        let externs = self
            .externs
            .iter()
            .filter_map(|(&src, name)| {
                Some((*self.map.get(&src)? as u32, name.to_vec()))
            })
            .collect::<Vec<_>>();
        self.stats.externs = externs.len();
        Converted {
            data: self.out,
            pointers,
            publics,
            externs,
            stats: self.stats,
        }
    }

    /// Cut the data into typed objects, scripts and raw runs, and place
    /// each in the output.
    fn spans(&mut self) -> Vec<Span> {
        let mut candidates: Vec<Span> = Vec::new();
        for &(src, die, count) in &self.walk.laid {
            let (Some(_), Some(gc)) =
                (self.native.layout(die), self.gamecube.layout(die))
            else {
                continue;
            };
            if let Err(why) = check_gamecube(&mut self.gamecube, die) {
                let name = self.type_name(die);
                self.stats.layout_mismatches.insert(name, why);
            }
            if gc.size == 0 {
                continue;
            }
            // A union with pointers whose member the walk couldn't choose
            // isn't known data: laid out as its largest member it could
            // cover whatever follows it
            if count == 1 && self.unchosen_union(src, die) {
                continue;
            }
            // A union whose member the walk chose spans only that member: the
            // largest one can reach into the next object. A record ending in
            // a DAT_EXTENT array spans the elements the data holds, not the
            // declared ones.
            let size = match count {
                1 => self
                    .extent_tail(src, die)
                    .map(|(gc, _)| gc)
                    .or_else(|| self.chosen_size(src, die))
                    .unwrap_or(gc.size),
                _ => gc.size,
            };
            candidates.push(Span {
                src,
                end: src + (size * count) as u32,
                kind: if self.is_blob(die) {
                    Kind::Blob
                } else {
                    Kind::Typed(die, count)
                },
                dst: 0,
            });
        }
        for (&at, &words) in &self.walk.commands {
            candidates.push(Span {
                src: at,
                end: at + words * 4,
                kind: Kind::Script,
                dst: 0,
            });
        }
        // Outermost first: at the same start, the longest
        candidates.sort_by_key(|s| (s.src, std::cmp::Reverse(s.end)));
        // Typed objects and scripts first, then blobs in what they leave:
        // a blob's extent can be a guess (`DAT_EXTENT` runs to the next
        // object the walk knew of at the time), and typed data inside one
        // must still be converted
        let (blobs, typed): (Vec<Span>, Vec<Span>) = candidates
            .into_iter()
            .partition(|s| matches!(s.kind, Kind::Blob));
        let mut spans: Vec<Span> = Vec::new();
        for span in typed {
            if let Some(last) = spans.last()
                && span.src < last.end
            {
                // An object starting inside a single typed one, other than
                // one of its own members, ends it there: the earlier type
                // overruns its data
                let cuts = match (last.kind, span.kind) {
                    (Kind::Typed(outer, 1), Kind::Typed(inner, _)) => {
                        span.src > last.src
                            && !self.embeds(last.src, outer, span.src, inner)
                    }
                    // A command whose arguments run into the next object (a
                    // sound command's last word is also the first word of an
                    // item's hurtbox list): the object keeps the word
                    (Kind::Script, Kind::Typed(..)) => span.src > last.src,
                    _ => false,
                };
                if cuts {
                    if let Kind::Typed(..) = last.kind {
                        self.cut.insert(last.src, span.src);
                    }
                    if let Some(last) = spans.last_mut() {
                        last.end = span.src;
                    }
                } else {
                    if span.end > last.end {
                        self.stats.overlaps += 1;
                    }
                    continue;
                }
            }
            spans.push(span);
        }
        let mut pieces: Vec<Span> = Vec::new();
        for blob in blobs {
            // The parts of the blob no typed span covers
            let mut at = blob.src;
            let first = spans.partition_point(|s| s.end <= blob.src);
            for s in &spans[first..] {
                if s.src >= blob.end {
                    break;
                }
                if s.src > at {
                    pieces.push(Span { src: at, end: s.src, ..blob });
                }
                at = at.max(s.end);
            }
            if at < blob.end {
                pieces.push(Span { src: at, end: blob.end, ..blob });
            }
        }
        // Blob pieces among themselves: the first to claim bytes keeps them
        pieces.sort_by_key(|s| (s.src, std::cmp::Reverse(s.end)));
        let mut kept: Vec<Span> = Vec::new();
        for mut piece in pieces {
            if let Some(last) = kept.last() {
                if piece.end <= last.end {
                    continue;
                }
                piece.src = piece.src.max(last.end);
            }
            kept.push(piece);
        }
        spans.extend(kept);
        spans.sort_by_key(|s| s.src);
        // Whatever lies between is copied raw
        let mut all = Vec::with_capacity(spans.len() * 2);
        let mut at = 0;
        for span in spans {
            if span.src > at {
                all.push(Span {
                    src: at,
                    end: span.src,
                    kind: Kind::Raw,
                    dst: 0,
                });
            }
            at = span.end;
            all.push(span);
        }
        let size = self.archive.data.len() as u32;
        if at < size {
            all.push(Span {
                src: at,
                end: size,
                kind: Kind::Raw,
                dst: 0,
            });
        }
        let mut dst = 0u64;
        for span in &mut all {
            span.dst = match span.kind {
                Kind::Typed(die, _) => {
                    let align = self.native.layout(die).map_or(1, |l| l.align);
                    dst.next_multiple_of(align.max(1))
                }
                Kind::Script => dst.next_multiple_of(4),
                // At the same offset within 32 bytes as on the disc: texels
                // and display lists stay as aligned as they were, and bytes
                // that continue the span before stay next to it
                Kind::Raw | Kind::Blob => {
                    dst + (u64::from(span.src) % 32 + 32 - dst % 32) % 32
                }
            };
            dst = span.dst + self.native_size(span);
        }
        all
    }

    fn native_size(&mut self, span: &Span) -> u64 {
        match span.kind {
            Kind::Typed(die, 1) if self.cut.contains_key(&span.src) => {
                let limit = self.cut[&span.src];
                self.cut_size(span.src, die, limit)
            }
            Kind::Typed(die, 1) => match self.extent_tail(span.src, die) {
                Some((_, native)) => native,
                None => self.native.layout(die).map_or(0, |l| l.size),
            },
            Kind::Typed(die, count) => {
                self.native.layout(die).map_or(0, |l| l.size * count)
            }
            Kind::Script | Kind::Raw | Kind::Blob => (span.end - span.src).into(),
        }
    }

    /// For a record at `src` that ends in a `DAT_EXTENT` array: its size on
    /// the GameCube and natively, with the elements the walk found there.
    fn extent_tail(&mut self, src: u32, die: DieId) -> Option<(u64, u64)> {
        let (from, to, element, count) = self.extent_member(src, die)?;
        let resolved = self.native.resolve(die)?;
        let align = self.native.layout(resolved)?.align;
        let gc = self.gamecube.layout(element)?.size;
        let native = self.native.layout(element)?.size;
        Some((from + count * gc, (to + count * native).next_multiple_of(align)))
    }

    /// For a record at `src` that ends in a `DAT_EXTENT` array: the array's
    /// GameCube and native offsets in the record, its element type, and how
    /// many elements the walk found.
    fn extent_member(
        &mut self,
        src: u32,
        die: DieId,
    ) -> Option<(u64, u64, DieId, u64)> {
        let die = self.native.resolve(die)?;
        let graph = self.graph;
        let TypeKind::Record {
            union: false,
            members,
            ..
        } = &graph.types[&die].kind
        else {
            return None;
        };
        let last = members.last()?;
        let extent = last.annotations.iter().any(|a| {
            a.value.and_then(|v| DatTag::parse(graph.str(v)))
                == Some(DatTag::Extent)
        });
        if !extent {
            return None;
        }
        let index = members.len() - 1;
        let (Place::Bytes(from), Place::Bytes(to)) = (
            self.gamecube.layout(die)?.members[index],
            self.native.layout(die)?.members[index],
        ) else {
            return None;
        };
        let count = *self.walk.extent_counts.get(&(src + from as u32))?;
        let array = self.native.resolve(last.ty?)?;
        let TypeKind::Array {
            element: Some(element),
            ..
        } = graph.types[&array].kind
        else {
            return None;
        };
        Some((from, to, element, count))
    }

    /// Where an offset in the original data went.
    fn locate(&mut self, spans: &[Span], src: u32) -> u64 {
        if let Some(&dst) = self.map.get(&src) {
            return dst;
        }
        // An object starting here was placed first; past that, the end of
        // the object before it
        let at = spans.partition_point(|s| s.src < src);
        if let Some(span) = spans.get(at).filter(|s| s.src == src) {
            return span.dst;
        }
        if let Some(&dst) = self.ends.get(&src) {
            return dst;
        }
        let index = spans.partition_point(|s| s.src <= src).saturating_sub(1);
        let Some(span) = spans.get(index) else {
            return src.into();
        };
        match span.kind {
            Kind::Raw | Kind::Blob | Kind::Script => {
                span.dst + u64::from(src - span.src)
            }
            Kind::Typed(..) => {
                self.stats.interior += 1;
                let (&field, &dst) = self.map.range(..=src).next_back().unwrap();
                dst + u64::from(src - field)
            }
        }
    }

    /// Convert one value of type `die` at `src` to `dst`.
    fn value(&mut self, src: u32, die: DieId, dst: u64) {
        // An object cut short converts only what lies before the cut: whole
        // scalars, and the elements and members of aggregates that fit
        if let Some(limit) = self.limit {
            if src >= limit {
                return;
            }
            let aggregate = self.native.resolve(die).is_some_and(|d| {
                matches!(
                    self.graph.types[&d].kind,
                    TypeKind::Record { .. } | TypeKind::Array { .. }
                )
            });
            let size = self.gamecube.layout(die).map_or(0, |l| l.size);
            if (!aggregate || self.is_blob(die)) && u64::from(src) + size > u64::from(limit)
            {
                return;
            }
        }
        self.map.entry(src).or_insert(dst);
        if self.is_blob(die) {
            if let Some(gc) = self.gamecube.layout(die) {
                self.copy(src, dst, gc.size);
            }
            return;
        }
        if let Some(signed) = self.native.pointer_sized(die) {
            if self.relocs.contains(&src) || self.externs.contains_key(&src) {
                self.pointer(src, dst);
            } else {
                let word = self.word(src);
                let value = match signed {
                    true => word as i32 as i64 as u64,
                    false => u64::from(word),
                };
                self.out[dst as usize..][..8].copy_from_slice(&value.to_le_bytes());
            }
            return;
        }
        let Some(resolved) = self.native.resolve(die) else {
            return;
        };
        let graph = self.graph;
        match &graph.types[&resolved].kind {
            TypeKind::Base { .. } | TypeKind::Enum { .. } => {
                let size = self.native.layout(resolved).map_or(0, |l| l.size);
                self.scalar(src, dst, size);
            }
            TypeKind::Pointer { .. } => self.pointer(src, dst),
            TypeKind::Array { element, .. } => {
                let (Some(element), Some(gc), Some(native), Some(whole)) = (
                    *element,
                    element.and_then(|e| self.gamecube.layout(e)),
                    element.and_then(|e| self.native.layout(e)),
                    self.gamecube.layout(resolved),
                ) else {
                    return;
                };
                if gc.size == 0 {
                    return;
                }
                for i in 0..whole.size / gc.size {
                    self.value(
                        src + (i * gc.size) as u32,
                        element,
                        dst + i * native.size,
                    );
                }
            }
            TypeKind::Record {
                union: true,
                members,
                ..
            } => self.union(src, resolved, members, dst),
            TypeKind::Record {
                union: false,
                members,
                ..
            } => {
                let (Some(gc), Some(native)) =
                    (self.gamecube.layout(resolved), self.native.layout(resolved))
                else {
                    return;
                };
                // A trailing DAT_EXTENT array holds only the elements the
                // data has; the rest belongs to whatever follows.
                let tail = self.extent_member(src, resolved);
                for (i, member) in members.iter().enumerate() {
                    let Some(ty) = member.ty else { continue };
                    if i + 1 == members.len()
                        && let Some((from, to, element, count)) = tail
                    {
                        let gc = self.gamecube.layout(element).map_or(0, |l| l.size);
                        let native = self.native.layout(element).map_or(0, |l| l.size);
                        for n in 0..count {
                            self.value(
                                src + (from + n * gc) as u32,
                                element,
                                dst + to + n * native,
                            );
                        }
                        continue;
                    }
                    if matches!(gc.members[i], Place::Bits(..))
                        && self.past_limit(src, gc.members[i], ty)
                    {
                        continue;
                    }
                    match (gc.members[i], native.members[i]) {
                        (Place::Bytes(from), Place::Bytes(to)) => {
                            self.value(src + from as u32, ty, dst + to)
                        }
                        (Place::Bits(from, width), Place::Bits(to, _)) => {
                            let value = self.read_bits(src, from, width);
                            self.write_bits(dst, to, width, value);
                        }
                        _ => {}
                    }
                }
            }
            _ => {}
        }
    }

    /// Whether the object of type `die` at `src` has a member (at any depth)
    /// of type `inner` starting at `at`.
    fn embeds(&mut self, src: u32, die: DieId, at: u32, inner: DieId) -> bool {
        let same = |c: &Self, a: DieId, b: DieId| {
            let (Some(a), Some(b)) = (c.native.resolve(a), c.native.resolve(b))
            else {
                return false;
            };
            c.canonical.of(a).is_some() && c.canonical.of(a) == c.canonical.of(b)
        };
        if at == src && same(self, die, inner) {
            return true;
        }
        let Some(resolved) = self.native.resolve(die) else {
            return false;
        };
        let graph = self.graph;
        match &graph.types[&resolved].kind {
            TypeKind::Array {
                element: Some(element),
                ..
            } => {
                let size = self.gamecube.layout(*element).map_or(0, |l| l.size);
                let whole = self.gamecube.layout(resolved).map_or(0, |l| l.size);
                if size == 0 || at < src || u64::from(at - src) >= whole {
                    return false;
                }
                let start = src + ((u64::from(at - src) / size) * size) as u32;
                self.embeds(start, *element, at, inner)
            }
            TypeKind::Record { members, .. } => {
                let Some(gc) = self.gamecube.layout(resolved) else {
                    return false;
                };
                members.iter().enumerate().any(|(i, member)| {
                    let (Some(ty), Place::Bytes(from)) = (member.ty, gc.members[i])
                    else {
                        return false;
                    };
                    let start = src + from as u32;
                    let size = self.gamecube.layout(ty).map_or(0, |l| l.size);
                    at >= start
                        && u64::from(at - start) < size.max(1)
                        && self.embeds(start, ty, at, inner)
                })
            }
            _ => false,
        }
    }

    /// Whether a member at `place` of a record at `src` reaches past the
    /// object being converted, which another object cut short.
    fn past_limit(&mut self, src: u32, place: Place, ty: DieId) -> bool {
        let Some(limit) = self.limit else {
            return false;
        };
        let end = match place {
            Place::Bytes(from) => {
                from + self.gamecube.layout(ty).map_or(0, |l| l.size)
            }
            Place::Bits(from, width) => (from + width).div_ceil(8),
        };
        u64::from(src) + end > u64::from(limit)
    }

    /// The native size of the part of the object at `src` of type `die` that
    /// lies before `limit`: what `value` converts when the object is cut
    /// short there.
    fn cut_size(&mut self, src: u32, die: DieId, limit: u32) -> u64 {
        let gc_size = self.gamecube.layout(die).map_or(0, |l| l.size);
        if u64::from(src) + gc_size <= u64::from(limit) {
            return self.native.layout(die).map_or(0, |l| l.size);
        }
        if src >= limit || self.is_blob(die) {
            return 0;
        }
        let Some(die) = self.native.resolve(die) else {
            return 0;
        };
        let graph = self.graph;
        match &graph.types[&die].kind {
            TypeKind::Array {
                element: Some(element),
                ..
            } => {
                let gc = self.gamecube.layout(*element).map_or(0, |l| l.size);
                let native = self.native.layout(*element).map_or(0, |l| l.size);
                if gc == 0 {
                    return 0;
                }
                let whole = u64::from(limit - src) / gc;
                let next = src + (whole * gc) as u32;
                whole * native + self.cut_size(next, *element, limit)
            }
            // A union is as long as its chosen member
            TypeKind::Record {
                union: true,
                members,
                ..
            } => {
                let chosen = self
                    .canonical
                    .of(die)
                    .and_then(|id| self.walk.choices.get(&(src, id)).copied());
                match chosen.and_then(|i| members.get(i)).and_then(|m| m.ty) {
                    Some(ty) => self.cut_size(src, ty, limit),
                    None => 0,
                }
            }
            TypeKind::Record { members, .. } => {
                let (Some(gc), Some(native)) =
                    (self.gamecube.layout(die), self.native.layout(die))
                else {
                    return 0;
                };
                let mut size = 0;
                for (i, member) in members.iter().enumerate() {
                    let Some(ty) = member.ty else { continue };
                    match (gc.members[i], native.members[i]) {
                        (Place::Bytes(from), Place::Bytes(to)) => {
                            let start = src + from as u32;
                            if start >= limit {
                                break;
                            }
                            let part = self.cut_size(start, ty, limit);
                            size = size.max(to + part);
                            let whole = self.gamecube.layout(ty).map_or(0, |l| l.size);
                            if u64::from(start) + whole > u64::from(limit) {
                                break;
                            }
                        }
                        (Place::Bits(from, width), Place::Bits(to, _)) => {
                            if u64::from(src) + (from + width).div_ceil(8) > u64::from(limit) {
                                break;
                            }
                            size = size.max((to + width).div_ceil(8));
                        }
                        _ => {}
                    }
                }
                size
            }
            _ => 0,
        }
    }

    /// The GameCube size of the member the walk chose for a union at `src`.
    fn chosen_size(&mut self, src: u32, die: DieId) -> Option<u64> {
        let die = self.native.resolve(die)?;
        let TypeKind::Record {
            union: true,
            members,
            ..
        } = &self.graph.types[&die].kind
        else {
            return None;
        };
        let index = *self.walk.choices.get(&(src, self.canonical.of(die)?))?;
        let ty = members.get(index)?.ty?;
        self.gamecube.layout(ty).map(|l| l.size)
    }

    /// Whether `die` at `src` is a union with pointers that the walk found
    /// no member for.
    fn unchosen_union(&self, src: u32, die: DieId) -> bool {
        let Some(die) = self.native.resolve(die) else {
            return false;
        };
        let union = matches!(
            self.graph.types[&die].kind,
            TypeKind::Record { union: true, .. }
        );
        union
            && self.has_pointers(die)
            && self
                .canonical
                .of(die)
                .is_some_and(|id| !self.walk.choices.contains_key(&(src, id)))
    }

    fn union(&mut self, src: u32, die: DieId, members: &[Member], dst: u64) {
        let chosen = self
            .canonical
            .of(die)
            .and_then(|id| self.walk.choices.get(&(src, id)).copied());
        let member = match chosen {
            Some(index) => members.get(index),
            None => {
                // Views of plain data, or nothing the walk could choose: the
                // largest member, whose scalars are the likeliest reading
                if self.has_pointers(die) {
                    self.stats.ambiguous_unions += 1;
                }
                members.iter().max_by_key(|m| {
                    m.ty.and_then(|t| self.gamecube.layout(t))
                        .map_or(0, |l| l.size)
                })
            }
        };
        if let Some(ty) = member.and_then(|m| m.ty) {
            self.value(src, ty, dst);
        }
    }

    fn pointer(&mut self, src: u32, dst: u64) {
        let value = self.word(src);
        if self.relocs.contains(&src) {
            self.slots.push((dst, value));
        } else if self.externs.contains_key(&src) {
            // Filled in by the loader
        } else if value == u32::MAX {
            self.out[dst as usize..][..8].fill(0xFF);
        } else if value != 0 {
            self.stats.unrelocated += 1;
            self.out[dst as usize..][..8]
                .copy_from_slice(&u64::from(value).to_le_bytes());
        }
    }

    fn script(&mut self, span: &Span) {
        self.stats.script_bytes += u64::from(span.end - span.src);
        for at in (span.src..span.end).step_by(4) {
            let dst = span.dst + u64::from(at - span.src);
            self.map.entry(at).or_insert(dst);
            if self.relocs.contains(&at) {
                self.script_slots.push((dst, self.word(at)));
                self.stats.script_pointers += 1;
            } else {
                self.copy(at, dst, 4);
            }
        }
    }

    fn scalar(&mut self, src: u32, dst: u64, size: u64) {
        let size = size as usize;
        let from = &self.archive.data[src as usize..][..size];
        let to = &mut self.out[dst as usize..][..size];
        for (i, byte) in from.iter().rev().enumerate() {
            to[i] = *byte;
        }
    }

    /// How many bytes of `start..end` the walk reached as byte data.
    fn bytes_within(&self, start: u32, end: u32) -> u64 {
        let mut covered = 0;
        let mut at = start;
        for (&from, &to) in &self.walk.bytes {
            if from >= end {
                break;
            }
            let (from, to) = (from.max(at), to.min(end));
            if to > from {
                covered += u64::from(to - from);
                at = to;
            }
        }
        covered
    }

    fn copy(&mut self, src: u32, dst: u64, size: u64) {
        let size = size as usize;
        self.out[dst as usize..][..size]
            .copy_from_slice(&self.archive.data[src as usize..][..size]);
    }

    /// Bits counted from the most significant bit of the byte at `src`.
    fn read_bits(&self, src: u32, from: u64, width: u64) -> u64 {
        let mut value = 0;
        for bit in from..from + width {
            let byte = self.archive.data[src as usize + (bit / 8) as usize];
            value = value << 1 | u64::from(byte >> (7 - bit % 8) & 1);
        }
        value
    }

    /// Bits counted from the least significant bit of the byte at `dst`.
    fn write_bits(&mut self, dst: u64, to: u64, width: u64, value: u64) {
        for i in 0..width {
            let bit = to + i;
            let byte = &mut self.out[(dst + bit / 8) as usize];
            *byte |= ((value >> i & 1) as u8) << (bit % 8);
        }
    }

    fn word(&self, at: u32) -> u32 {
        let at = at as usize;
        self.archive
            .data
            .get(at..at + 4)
            .map_or(0, |b| u32::from_be_bytes(b.try_into().unwrap()))
    }

    /// Whether a `DAT_BLOB` typedef names the type, or it is plain bytes.
    fn is_blob(&self, mut die: DieId) -> bool {
        loop {
            let Some(ty) = self.graph.types.get(&die) else {
                return false;
            };
            let blob = ty.annotations.iter().any(|a| {
                a.value.and_then(|v| DatTag::parse(self.graph.str(v)))
                    == Some(DatTag::Blob)
            });
            if blob {
                return true;
            }
            match ty.kind {
                TypeKind::Typedef { target }
                | TypeKind::Const { target }
                | TypeKind::Volatile { target }
                | TypeKind::Array {
                    element: target, ..
                } => match target {
                    Some(target) => die = target,
                    None => return false,
                },
                TypeKind::Base { encoding } => {
                    return ty.byte_size == Some(1)
                        && encoding != gimli::DW_ATE_boolean.0;
                }
                _ => return false,
            }
        }
    }

    fn has_pointers(&self, die: DieId) -> bool {
        let Some(die) = self.native.resolve(die) else {
            return false;
        };
        match &self.graph.types[&die].kind {
            TypeKind::Pointer { .. } => true,
            TypeKind::Record { members, .. } => members
                .iter()
                .any(|m| m.ty.is_some_and(|ty| self.has_pointers(ty))),
            TypeKind::Array { element, .. } => {
                element.is_some_and(|e| self.has_pointers(e))
            }
            _ => false,
        }
    }

    fn type_name(&self, die: DieId) -> String {
        crate::dwarf::render::Renderer::new(self.graph, self.canonical)
            .declare(Some(die), "")
    }
}

impl Converted {
    /// The archive in the native byte order, laid out as the game's own
    /// `HSD_ArchiveHeader` describes: file size, data size and the three
    /// table counts, "TGGN" where the version is, then the data, the
    /// offsets of its 8-byte pointers, the publics and externs (offset and
    /// name offset each) and their names. Every extern slot is listed on
    /// its own, rather than chained through the data.
    pub fn to_bytes(&self) -> Vec<u8> {
        let mut names = Vec::new();
        let mut name = |n: &[u8]| {
            let at = names.len() as u32;
            names.extend_from_slice(n);
            names.push(0);
            at
        };
        let publics: Vec<_> =
            self.publics.iter().map(|(at, n)| (*at, name(n))).collect();
        let externs: Vec<_> =
            self.externs.iter().map(|(at, n)| (*at, name(n))).collect();
        let data = self.data.len().next_multiple_of(32);
        let size = 32
            + data
            + 4 * self.pointers.len()
            + 8 * (publics.len() + externs.len())
            + names.len();
        let mut out = Vec::with_capacity(size);
        for word in [
            size as u32,
            data as u32,
            self.pointers.len() as u32,
            publics.len() as u32,
            externs.len() as u32,
            u32::from_le_bytes(*b"TGGN"),
            0,
            0,
        ] {
            out.extend_from_slice(&word.to_le_bytes());
        }
        out.extend_from_slice(&self.data);
        out.resize(32 + data, 0);
        for at in &self.pointers {
            out.extend_from_slice(&at.to_le_bytes());
        }
        for (at, name) in publics.iter().chain(&externs) {
            out.extend_from_slice(&at.to_le_bytes());
            out.extend_from_slice(&name.to_le_bytes());
        }
        out.extend_from_slice(&names);
        out
    }
}
