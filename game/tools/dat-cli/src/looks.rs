//! Whether a stage, effect or HUD file differs from the disc's only in what
//! cannot affect play.
//!
//! These archives mix what the game draws with what it plays by. A stage
//! file holds its collision, spawn points, blast zones, camera bounds,
//! moving parts and particles beside its models; an effect file holds the
//! effects' particle scripts, joints and animations beside theirs. The
//! check walks both files from their roots with the game's types, and pairs
//! them up object by object: everything must match, pointer for pointer,
//! except what only draws. That is the models' display objects, materials,
//! textures, palettes, vertices and envelopes, their material and shape
//! animations, lights, fog, and the pixels of particle textures. Joints
//! are compared like a costume's (`costume`), without their meshes and
//! render flags. The particle scripts must match byte for byte: particles
//! draw random numbers from the game's generator. Anything the check cannot
//! read counts.

use crate::{
    costume::{JOBJ_PTCL, JOBJ_SPLINE, RENDER_FLAGS},
    hsd::Archive,
    project::Project,
    walk::Walk,
};
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};

/// Types that only draw: what is reached through them isn't compared.
const DRAW_TYPES: &[&str] = &[
    "HSD_DObjDesc",
    "_HSD_MObjDesc",
    "HSD_Material",
    "HSD_PEDesc",
    "HSD_PObjDesc",
    "HSD_VtxDescList",
    "HSD_EnvelopeDesc",
    "HSD_ShapeSetDesc",
    "_HSD_TObjDesc",
    "_HSD_TObjTevDesc",
    "_HSD_TexLODDesc",
    "HSD_ImageDesc",
    "_HSD_TlutDesc",
    "HSD_MatAnimJoint",
    "_HSD_MatAnim",
    "_HSD_TexAnim",
    "_HSD_RenderAnim",
    "HSD_ShapeAnimJoint",
    "HSD_ShapeAnimDObj",
    "HSD_ShapeAnim",
    "LightList",
    "HSD_LightDesc",
    "HSD_LightAnim",
    "HSD_FogDesc",
    "HSD_FogAdjDesc",
];

/// Roots that are images and palettes by their names
const DRAW_ROOTS: &[&str] = &["_image", "_tlut", "_tlut_desc"];

/// A stage's particle texture bank, and the field of an effect file's
/// table that points at one (`EffectDataTable::tex_bank`)
const STAGE_TEX_BANK: &str = "map_texg";
const EFFECT_TABLE: &str = "DataTable";
const EFFECT_TEX_BANK: u32 = 4;

const JOINT: &str = "HSD_Joint";
const JOINT_SIZE: u32 = 0x40;
const JOINT_FLAGS: u32 = 4;
const JOINT_DOBJ: u32 = 0x10;
const JOINT_ENVELOPE_MTX: u32 = 0x38;

#[derive(Debug, PartialEq, Eq)]
pub enum Verdict {
    /// It differs from the disc's file only in what cannot affect play.
    Free,
    /// It may affect play: a short phrase for what differs, or what could
    /// not be read.
    Counted(String),
}

/// Compares `modded` against `vanilla`, the disc's file `name` (e.g.
/// `GrNBa.dat`), whose roots give the types.
pub fn check(
    project: &Project,
    name: &str,
    vanilla: &[u8],
    modded: &[u8],
) -> Verdict {
    match compare(project, name, vanilla, modded) {
        Ok(()) => Verdict::Free,
        Err(why) => Verdict::Counted(why),
    }
}

fn compare(
    project: &Project,
    name: &str,
    vanilla: &[u8],
    modded: &[u8],
) -> Result<(), String> {
    let a = Archive::parse(vanilla)
        .map_err(|_| "layout (the disc's file isn't an archive)")?;
    let b = Archive::parse(modded).map_err(|_| "layout (not an archive)")?;
    let names = |x: &Archive<'_>| {
        let mut n: Vec<Vec<u8>> =
            x.extern_slots().into_values().map(<[u8]>::to_vec).collect();
        n.sort();
        n
    };
    if names(&a) != names(&b) {
        return Err("external symbols".into());
    }
    let (ra, rb) = (roots(&a), roots(&b));
    if ra.iter().map(|r| &r.0).ne(rb.iter().map(|r| &r.0)) {
        return Err("roots".into());
    }
    let mut types = HashMap::new();
    let sa =
        Side::new(project, &a, project.walk(name, 0, &a).1, &ra, &mut types);
    let sb =
        Side::new(project, &b, project.walk(name, 0, &b).1, &rb, &mut types);
    let mut cmp = Compare {
        a: sa,
        b: sb,
        pairs: HashMap::new(),
        reverse: HashMap::new(),
        stack: Vec::new(),
    };
    for ((root, at), (_, bt)) in ra.iter().zip(&rb) {
        if DRAW_ROOTS.iter().any(|s| root.ends_with(s)) {
            continue;
        }
        cmp.stack.push((*at, *bt, root.clone()));
        cmp.run()?;
    }
    Ok(())
}

/// The roots by name: a name the archive holds twice counts as different.
fn roots(archive: &Archive<'_>) -> Vec<(String, u32)> {
    let mut roots: Vec<(String, u32)> = archive
        .named_publics()
        .map(|(name, s)| {
            (String::from_utf8_lossy(name).into_owned(), s.offset)
        })
        .collect();
    roots.sort();
    roots
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum Class {
    Draw,
    Joint,
    Other,
}

struct Side<'a> {
    data: &'a [u8],
    relocs: HashSet<u32>,
    /// Words the loader fills with another archive's symbols, by name
    externs: BTreeMap<u32, Vec<u8>>,
    walk: Walk,
    /// Each object's class and type, by its start
    class: HashMap<u32, Class>,
    names: HashMap<u32, String>,
    /// Where anything known starts, and the end of the data: an untyped
    /// blob runs to the next of these
    bounds: BTreeSet<u32>,
    tex_banks: HashSet<u32>,
}

impl<'a> Side<'a> {
    fn new(
        project: &Project,
        archive: &Archive<'a>,
        walk: Walk,
        roots: &[(String, u32)],
        types: &mut HashMap<String, Class>,
    ) -> Self {
        let data = archive.data;
        let relocs: HashSet<u32> = archive.relocs.iter().copied().collect();
        let externs = archive
            .extern_slots()
            .into_iter()
            .map(|(at, n)| (at, n.to_vec()))
            .collect();
        let mut class = HashMap::new();
        let mut names = HashMap::new();
        for &at in walk.objects.keys() {
            let name = project.object_type(&walk, at);
            let c = *types
                .entry(name.clone())
                .or_insert_with_key(|name| classify(name));
            class.insert(at, c);
            names.insert(at, name);
        }
        let mut bounds: BTreeSet<u32> = walk.objects.keys().copied().collect();
        bounds.extend(walk.bytes.keys().copied());
        bounds.extend(roots.iter().map(|r| r.1));
        for &r in &relocs {
            if let Some(t) = word(data, r) {
                bounds.insert(t);
            }
        }
        bounds.insert(data.len() as u32);
        let mut tex_banks = HashSet::new();
        for (name, at) in roots {
            if name == STAGE_TEX_BANK {
                tex_banks.insert(*at);
            } else if name.ends_with(EFFECT_TABLE)
                && relocs.contains(&(at + EFFECT_TEX_BANK))
            {
                if let Some(t) = word(data, at + EFFECT_TEX_BANK) {
                    tex_banks.insert(t);
                }
            }
        }
        Side {
            data,
            relocs,
            externs,
            walk,
            class,
            names,
            bounds,
            tex_banks,
        }
    }

    fn bytes(&self, at: u32, len: u32) -> Result<&'a [u8], String> {
        let end = at
            .checked_add(len)
            .filter(|&e| e as usize <= self.data.len());
        match end {
            Some(end) => Ok(&self.data[at as usize..end as usize]),
            None => Err("layout (out of bounds)".into()),
        }
    }

    fn word(&self, at: u32) -> Result<u32, String> {
        word(self.data, at).ok_or_else(|| "layout (out of bounds)".into())
    }

    /// How far the object at `at` reaches: its typed data or raw bytes, or
    /// for what nothing typed, the next thing known to start.
    fn len(&self, at: u32) -> u32 {
        let typed = self.walk.extents.get(&at).copied().unwrap_or(at);
        let raw = self.walk.bytes.get(&at).copied().unwrap_or(at);
        let end = typed.max(raw);
        if end > at {
            return end - at;
        }
        let next = self.bounds.range(at + 1..).next().copied();
        next.unwrap_or(self.data.len() as u32).saturating_sub(at)
    }
}

fn word(data: &[u8], at: u32) -> Option<u32> {
    let b = data.get(at as usize..at as usize + 4)?;
    Some(u32::from_be_bytes([b[0], b[1], b[2], b[3]]))
}

/// A type's name without its keyword: `HSD_Joint` for `struct HSD_Joint`
fn bare(name: &str) -> &str {
    name.trim_start_matches("struct ")
        .trim_start_matches("union ")
        .trim_start_matches("/* anonymous */ ")
        .trim()
}

fn classify(name: &str) -> Class {
    let bare = bare(name);
    if bare == JOINT {
        Class::Joint
    } else if DRAW_TYPES.contains(&bare) {
        Class::Draw
    } else {
        Class::Other
    }
}

struct Compare<'a> {
    a: Side<'a>,
    b: Side<'a>,
    /// Objects matched so far, both ways: each is compared once, and two
    /// files whose objects don't pair up the same way differ
    pairs: HashMap<u32, u32>,
    reverse: HashMap<u32, u32>,
    /// Objects to compare, with the root they were reached from
    stack: Vec<(u32, u32, String)>,
}

impl Compare<'_> {
    fn run(&mut self) -> Result<(), String> {
        while let Some((a, b, root)) = self.stack.pop() {
            if self.pairs.get(&a) == Some(&b)
                && self.reverse.get(&b) == Some(&a)
            {
                continue;
            }
            if self.pairs.contains_key(&a) || self.reverse.contains_key(&b) {
                return Err(format!("{root} (layout)"));
            }
            self.pairs.insert(a, b);
            self.reverse.insert(b, a);
            self.object(a, b, &root).map_err(|why| {
                match self.a.names.get(&a) {
                    Some(ty) => format!("{root} ({}: {why})", bare(ty)),
                    None => format!("{root} ({why})"),
                }
            })?;
        }
        Ok(())
    }

    fn object(&mut self, a: u32, b: u32, root: &str) -> Result<(), String> {
        if self.a.walk.objects.get(&a) != self.b.walk.objects.get(&b) {
            return Err("types".into());
        }
        let bank = self.a.tex_banks.contains(&a);
        if bank != self.b.tex_banks.contains(&b) {
            return Err("particle textures".into());
        }
        if bank {
            return self.tex_bank(a, b);
        }
        let class = self.a.class.get(&a).copied().unwrap_or(Class::Other);
        if class == Class::Draw {
            return Ok(());
        }
        let len = self.a.len(a);
        if len != self.b.len(b) {
            return Err("sizes".into());
        }
        let mut skip = HashSet::new();
        if class == Class::Joint {
            if len != JOINT_SIZE {
                return Err("layout (a joint)".into());
            }
            let (fa, fb) =
                (self.a.word(a + JOINT_FLAGS)?, self.b.word(b + JOINT_FLAGS)?);
            if fa & !RENDER_FLAGS != fb & !RENDER_FLAGS {
                return Err("joint flags".into());
            }
            skip.insert(JOINT_FLAGS);
            // Unless the joint is a particle or spline joint, this is its
            // meshes
            if fa & (JOBJ_PTCL | JOBJ_SPLINE) == 0 {
                skip.insert(JOINT_DOBJ);
            }
            skip.insert(JOINT_ENVELOPE_MTX);
        }
        self.region(a, b, len, &skip, root)
    }

    /// The bytes of two objects, with their pointers followed: the words in
    /// `skip` (by offset) aren't compared.
    fn region(
        &mut self,
        a: u32,
        b: u32,
        len: u32,
        skip: &HashSet<u32>,
        root: &str,
    ) -> Result<(), String> {
        let (da, db) = (self.a.bytes(a, len)?, self.b.bytes(b, len)?);
        let mut i = 0;
        while i < len {
            let (pa, pb) = (
                self.a.relocs.contains(&(a + i)),
                self.b.relocs.contains(&(b + i)),
            );
            if skip.contains(&i) {
                i += 4;
                continue;
            }
            let (ea, eb) =
                (self.a.externs.get(&(a + i)), self.b.externs.get(&(b + i)));
            if ea.is_some() || eb.is_some() {
                if ea != eb {
                    return Err("external symbols".into());
                }
                i += 4;
                continue;
            }
            if pa || pb {
                if pa != pb {
                    return Err("pointers".into());
                }
                let (ta, tb) = (self.a.word(a + i)?, self.b.word(b + i)?);
                self.stack.push((ta, tb, root.to_owned()));
                i += 4;
                continue;
            }
            if da[i as usize] != db[i as usize] {
                return Err(format!("data at +{i:#X}"));
            }
            i += 1;
        }
        Ok(())
    }

    /// A particle texture bank: the groups' formats, sizes and counts must
    /// match; the images and palettes are free.
    fn tex_bank(&mut self, a: u32, b: u32) -> Result<(), String> {
        let n = self.a.word(a)?;
        if n != self.b.word(b)? || n > 0x10000 {
            return Err("particle textures".into());
        }
        for g in 0..n {
            let (oa, ob) =
                (self.a.word(a + 4 + g * 4)?, self.b.word(b + 4 + g * 4)?);
            if (oa == 0) != (ob == 0) {
                return Err("particle textures".into());
            }
            if oa == 0 {
                continue;
            }
            let (ga, gb) = (a + oa, b + ob);
            if self.a.bytes(ga, 0x18)? != self.b.bytes(gb, 0x18)? {
                return Err(format!("particle texture group {g}"));
            }
            let entries = tex_group_entries(self.a.bytes(ga, 0x18)?);
            if entries > 0x10000 {
                return Err("particle textures".into());
            }
            for e in 0..entries {
                let (ia, ib) = (
                    self.a.word(ga + 0x18 + e * 4)?,
                    self.b.word(gb + 0x18 + e * 4)?,
                );
                if (ia == 0) != (ib == 0) {
                    return Err(format!("particle texture group {g}"));
                }
            }
        }
        Ok(())
    }
}

/// `psTexGroupEntries`: a group's images, then the palettes of the formats
/// that have them.
fn tex_group_entries(group: &[u8]) -> u32 {
    let w = |at: usize| {
        u32::from_be_bytes([
            group[at],
            group[at + 1],
            group[at + 2],
            group[at + 3],
        ])
    };
    let h = |at: usize| u16::from_be_bytes([group[at], group[at + 1]]);
    let (num, fmt, palnum, palflag) = (w(0), w(4), h(0x14), h(0x16));
    if !(8..=10).contains(&fmt) {
        num
    } else if palflag & 1 != 0 {
        num + 1
    } else if palnum != 0 {
        num + u32::from(palnum)
    } else {
        num * 2
    }
}
