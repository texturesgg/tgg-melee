//! Whether a costume file can differ from the disc's only in what cannot
//! affect play.
//!
//! A costume (`PlMrNr.dat`) is an archive of two roots: the fighter's joint
//! tree (`Ply..._Share_joint`) and its material animation
//! (`Ply..._Share_matanim_joint`). The game builds the fighter's skeleton from
//! the joint tree, so what the simulation can read from it is the tree's shape
//! and each joint's flags, rest transform, class and reference objects
//! (constraints and IK): hit and hurt capsules, item and effect attachments
//! and the parts tables all go through bones placed by them. The meshes
//! (display objects, with their materials, textures, vertices, display lists
//! and envelope weights), each joint's inverse bind matrix (which skins the
//! meshes) and the material animation only draw, and the simulation never
//! reads them. Model imports change the meshes, the skinning flags and the
//! inverse bind matrices, and keep the skeleton. A costume is free when its joint tree matches
//! the disc's in everything the simulation can read and its roots are the
//! disc's. Anything the check cannot read, or does not know how to compare,
//! counts.

use crate::hsd::Archive;
use std::collections::{HashMap, HashSet};

/// The joint flags that only change how the joint draws: how its meshes are
/// skinned (skeleton, skeleton root, envelope model), lighting, texture
/// generation, specular, and which render passes it and its tree belong to.
/// Only the display code reads them.
pub(crate) const RENDER_FLAGS: u32 = 0b111 | (1 << 7) | (1 << 8) | (1 << 16) | (7 << 18) | (7 << 28);
/// How a joint hands its scale down: its children are placed with its
/// parent's scale (set) or with its own times its parent's (clear). Every
/// animation the game attaches to a joint sets or clears it, and with a scale
/// of exactly 1 both give the children the same bits. So it may differ on a
/// joint whose rest scale is 1, except a root joint, which the game scales
/// (the fighter's size). Tools that import models clear it on every joint.
const JOBJ_CLASSICAL_SCALE: u32 = 1 << 3;
/// (1.0, 1.0, 1.0), big-endian
const ONE: [u8; 12] = [0x3F, 0x80, 0, 0, 0x3F, 0x80, 0, 0, 0x3F, 0x80, 0, 0];
pub(crate) const JOBJ_PTCL: u32 = 1 << 5;
pub(crate) const JOBJ_SPLINE: u32 = 1 << 14;

const ROBJ_TYPE_MASK: u32 = 0x7000_0000;
const REFTYPE_JOBJ: u32 = 0x1000_0000;
const REFTYPE_LIMIT: u32 = 0x2000_0000;
const REFTYPE_IKHINT: u32 = 0x4000_0000;

const JOINT_SIZE: u32 = 0x40;
const ROBJ_DESC_SIZE: u32 = 0xC;

const JOINT_ROOT: &str = "_joint";
const MATANIM_ROOT: &str = "_matanim_joint";

/// The answer for a costume file of a mod.
#[derive(Debug, PartialEq, Eq)]
pub enum Verdict {
    /// It differs from the disc's file only in what cannot affect play.
    Free,
    /// It may affect play: a short noun phrase for what differs, or what
    /// could not be read.
    Counted(String),
    /// The disc's file isn't a costume (it has other roots than joint trees
    /// and material animations), so there is nothing to compare.
    NotCostume,
}

/// Compares `modded` against `vanilla`, the disc's file of the same name.
pub fn check(vanilla: &[u8], modded: &[u8]) -> Verdict {
    let Ok(vanilla) = Archive::parse(vanilla) else {
        return Verdict::NotCostume;
    };
    let Some((v_joints, names)) = roots(&vanilla) else {
        return Verdict::NotCostume;
    };
    let modded = match Archive::parse(modded) {
        Ok(a) => a,
        Err(_) => return Verdict::Counted("layout (not an archive)".into()),
    };
    let Some((m_joints, m_names)) = roots(&modded) else {
        return Verdict::Counted("roots".into());
    };
    if names != m_names {
        return Verdict::Counted("roots".into());
    }
    let mut cmp = Compare {
        a: Side::new(&vanilla),
        b: Side::new(&modded),
        pairs: HashMap::new(),
        reverse: HashMap::new(),
        roots: v_joints.iter().copied().collect(),
        stack: v_joints.into_iter().zip(m_joints).collect(),
        seen: 0,
    };
    match cmp.run() {
        Ok(()) => Verdict::Free,
        Err(why) => Verdict::Counted(why),
    }
}

/// The archive's roots: the offsets of its joint trees, and every root's
/// name. A costume has joint trees (the fighter's, and attachments such as a
/// hat) and material animations, and nothing else; no externs.
fn roots(archive: &Archive) -> Option<(Vec<u32>, Vec<Vec<u8>>)> {
    if !archive.externs.is_empty() {
        return None;
    }
    let mut joints = Vec::new();
    let mut names = Vec::new();
    for (name, symbol) in archive.named_publics() {
        let text = std::str::from_utf8(name).ok()?;
        if text.ends_with(MATANIM_ROOT) {
            // Only draws
        } else if text.ends_with(JOINT_ROOT) {
            joints.push((name.to_vec(), symbol.offset));
        } else {
            return None;
        }
        names.push(name.to_vec());
    }
    if joints.is_empty() || names.len() != archive.publics.len() {
        return None;
    }
    // In the order of their names, so that two archives pair up
    joints.sort();
    names.sort();
    Some((joints.into_iter().map(|(_, o)| o).collect(), names))
}

struct Side<'a> {
    data: &'a [u8],
    relocs: HashSet<u32>,
}

impl<'a> Side<'a> {
    fn new(archive: &'a Archive) -> Self {
        Side {
            data: archive.data,
            relocs: archive.relocs.iter().copied().collect(),
        }
    }

    fn bytes(&self, at: u32, len: u32) -> Result<&'a [u8], String> {
        let end = at.checked_add(len).filter(|&e| e as usize <= self.data.len());
        match end {
            Some(end) => Ok(&self.data[at as usize..end as usize]),
            None => Err("layout (out of bounds)".into()),
        }
    }

    fn word(&self, at: u32) -> Result<u32, String> {
        let b = self.bytes(at, 4)?;
        Ok(u32::from_be_bytes([b[0], b[1], b[2], b[3]]))
    }

    /// The pointer in the word at `at`: 0 for null. A non-zero word that
    /// isn't relocated, or points outside the data, isn't one.
    fn ptr(&self, at: u32) -> Result<u32, String> {
        let target = self.word(at)?;
        if target == 0 {
            return Ok(0);
        }
        if !self.relocs.contains(&at) || target as usize >= self.data.len() {
            return Err("layout (a pointer that isn't one)".into());
        }
        Ok(target)
    }

    fn string(&self, at: u32) -> Result<&'a [u8], String> {
        let rest = self
            .data
            .get(at as usize..)
            .ok_or_else(|| "layout (out of bounds)".to_string())?;
        let end = rest.iter().position(|&b| b == 0);
        end.map(|n| &rest[..n])
            .ok_or_else(|| "layout (unterminated name)".to_string())
    }
}

struct Compare<'a> {
    a: Side<'a>,
    b: Side<'a>,
    /// Joints matched so far, both ways, so that a shared joint is compared
    /// once and a graph that isn't the same shape is caught
    pairs: HashMap<u32, u32>,
    reverse: HashMap<u32, u32>,
    stack: Vec<(u32, u32)>,
    /// The vanilla side's root joints
    roots: HashSet<u32>,
    seen: u32,
}

fn same_pointer(a: u32, b: u32) -> bool {
    (a == 0) == (b == 0)
}

impl Compare<'_> {
    fn run(&mut self) -> Result<(), String> {
        while let Some((a, b)) = self.stack.pop() {
            if self.pairs.get(&a) == Some(&b) && self.reverse.get(&b) == Some(&a) {
                continue;
            }
            if self.pairs.contains_key(&a) || self.reverse.contains_key(&b) {
                return Err("skeleton".into());
            }
            self.pairs.insert(a, b);
            self.reverse.insert(b, a);
            let n = self.seen;
            self.seen += 1;
            self.joint(a, b).map_err(|why| {
                if why.contains('(') || why == "skeleton" {
                    why
                } else {
                    format!("{why} (joint {n})")
                }
            })?;
        }
        Ok(())
    }

    fn joint(&mut self, a: u32, b: u32) -> Result<(), String> {
        self.a.bytes(a, JOINT_SIZE)?;
        self.b.bytes(b, JOINT_SIZE)?;
        let (fa, fb) = (self.a.word(a + 4)?, self.b.word(b + 4)?);
        let mut ignore = RENDER_FLAGS;
        if !self.roots.contains(&a) && self.a.bytes(a + 0x20, 12)? == ONE {
            ignore |= JOBJ_CLASSICAL_SCALE;
        }
        if fa & !ignore != fb & !ignore {
            return Err("joint flags".into());
        }
        if fa & (JOBJ_PTCL | JOBJ_SPLINE) != 0 {
            return Err("layout (a spline or particle joint)".into());
        }
        // Rotation, scale and position
        if self.a.bytes(a + 0x14, 0x24)? != self.b.bytes(b + 0x14, 0x24)? {
            return Err("joint transforms".into());
        }
        // The inverse bind matrix (0x38) only skins meshes: nothing to compare
        self.a.ptr(a + 0x38)?;
        self.b.ptr(b + 0x38)?;
        let (ca, cb) = (self.a.ptr(a)?, self.b.ptr(b)?);
        if !same_pointer(ca, cb)
            || (ca != 0 && self.a.string(ca)? != self.b.string(cb)?)
        {
            return Err("joint classes".into());
        }
        // The display objects are the meshes: nothing to compare
        self.a.ptr(a + 0x10)?;
        self.b.ptr(b + 0x10)?;
        for at in [8, 0xC] {
            let (ca, cb) = (self.a.ptr(a + at)?, self.b.ptr(b + at)?);
            if !same_pointer(ca, cb) {
                return Err("skeleton".into());
            }
            if ca != 0 {
                self.stack.push((ca, cb));
            }
        }
        let (ra, rb) = (self.a.ptr(a + 0x3C)?, self.b.ptr(b + 0x3C)?);
        self.robjs(ra, rb)
    }

    /// A joint's chain of reference objects, which place it from other
    /// joints (constraints, IK).
    fn robjs(&mut self, mut a: u32, mut b: u32) -> Result<(), String> {
        let mut steps = 0;
        while a != 0 || b != 0 {
            if !same_pointer(a, b) {
                return Err("reference objects".into());
            }
            steps += 1;
            if steps > 4096 {
                return Err("layout (a reference chain that doesn't end)".into());
            }
            self.a.bytes(a, ROBJ_DESC_SIZE)?;
            self.b.bytes(b, ROBJ_DESC_SIZE)?;
            let (fa, fb) = (self.a.word(a + 4)?, self.b.word(b + 4)?);
            if fa != fb {
                return Err("reference objects".into());
            }
            match fa & ROBJ_TYPE_MASK {
                REFTYPE_JOBJ => {
                    let (ja, jb) = (self.a.ptr(a + 8)?, self.b.ptr(b + 8)?);
                    if ja == 0 || jb == 0 {
                        return Err("reference objects".into());
                    }
                    self.stack.push((ja, jb));
                }
                REFTYPE_LIMIT => {
                    if self.a.word(a + 8)? != self.b.word(b + 8)? {
                        return Err("reference objects".into());
                    }
                }
                REFTYPE_IKHINT => {
                    let (ha, hb) = (self.a.ptr(a + 8)?, self.b.ptr(b + 8)?);
                    if ha == 0
                        || hb == 0
                        || self.a.bytes(ha, 8)? != self.b.bytes(hb, 8)?
                    {
                        return Err("reference objects".into());
                    }
                }
                _ => return Err("layout (an expression reference object)".into()),
            }
            a = self.a.ptr(a)?;
            b = self.b.ptr(b)?;
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A little archive in the disc's layout: `data`, the offsets of its
    /// relocated words, and the two roots of a costume.
    fn archive(data: &[u8], relocs: &[u32], joint_root: u32) -> Vec<u8> {
        let symbols = [
            b"PlyXx5K_Share_joint\0".as_slice(),
            b"PlyXx5K_Share_matanim_joint\0".as_slice(),
        ]
        .concat();
        let mut out = Vec::new();
        let header_size = 0x20;
        let size = header_size
            + data.len()
            + relocs.len() * 4
            + 2 * 8
            + symbols.len();
        for word in [size, data.len(), relocs.len(), 2, 0] {
            out.extend((word as u32).to_be_bytes());
        }
        out.extend([0; 12]);
        out.extend(data);
        for r in relocs {
            out.extend(r.to_be_bytes());
        }
        // Both roots at the first joint is enough for a root's name
        out.extend(joint_root.to_be_bytes());
        out.extend(0u32.to_be_bytes());
        out.extend(joint_root.to_be_bytes());
        out.extend(20u32.to_be_bytes());
        out.extend(symbols);
        out
    }

    fn put(data: &mut [u8], at: usize, word: u32) {
        data[at..at + 4].copy_from_slice(&word.to_be_bytes());
    }

    /// A root joint with a child, and a mesh on the child: joints at 0 and
    /// 0x40, a display object at 0x80 and its texture bytes at 0x90.
    fn costume(mesh: u8, child_x: f32, flags: u32) -> Vec<u8> {
        let mut data = vec![0; 0xA0];
        put(&mut data, 8, 0x40);
        put(&mut data, 0x40 + 4, flags);
        put(&mut data, 0x40 + 0x10, 0x80);
        data[0x40 + 0x2C..0x40 + 0x30].copy_from_slice(&child_x.to_be_bytes());
        put(&mut data, 0x80 + 8, 0x90);
        data[0x90..0xA0].fill(mesh);
        archive(&data, &[8, 0x40 + 0x10, 0x80 + 8], 0)
    }

    #[test]
    fn what_cannot_affect_play() {
        let vanilla = costume(1, 2.0, 0x10);
        assert_eq!(check(&vanilla, &costume(1, 2.0, 0x10)), Verdict::Free);
        // Texture bytes, and flags that only change how a joint draws
        assert_eq!(check(&vanilla, &costume(9, 2.0, 0x10)), Verdict::Free);
        assert_eq!(check(&vanilla, &costume(1, 2.0, 0x10 | 0x80)), Verdict::Free);
        // How meshes are skinned, as model imports change it
        assert_eq!(check(&vanilla, &costume(1, 2.0, 0x10 | 0b111)), Verdict::Free);
        // How a joint hands down a scale of 1
        let one = |flags| {
            let mut c = costume(1, 2.0, flags);
            for at in [0x20, 0x24, 0x28] {
                put(&mut c, 0x20 + 0x40 + at, 1.0f32.to_bits());
            }
            c
        };
        assert_eq!(check(&one(0x10), &one(0x18)), Verdict::Free);
    }

    #[test]
    fn what_can() {
        let vanilla = costume(1, 2.0, 0x10);
        assert!(matches!(
            check(&vanilla, &costume(1, 2.5, 0x10)),
            Verdict::Counted(why) if why.starts_with("joint transforms")
        ));
        assert!(matches!(
            check(&vanilla, &costume(1, 2.0, 0x10 | 0x8000)),
            Verdict::Counted(why) if why.starts_with("joint flags")
        ));
        // How a joint hands down a scale other than 1
        assert!(matches!(
            check(&vanilla, &costume(1, 2.0, 0x18)),
            Verdict::Counted(why) if why.starts_with("joint flags")
        ));
        // A joint tree with the child cut off
        let mut cut = costume(1, 2.0, 0x10);
        put(&mut cut, 0x20 + 8, 0);
        assert!(matches!(
            check(&vanilla, &cut),
            Verdict::Counted(why) if why == "skeleton"
        ));
        // Not an archive, and an archive that isn't a costume
        assert!(matches!(check(&vanilla, &[1, 2, 3]), Verdict::Counted(_)));
        assert_eq!(check(&[1, 2, 3], &vanilla), Verdict::NotCostume);
    }
}
