//! skins-test-gen ISO TYPES SYMBOLS OUT: writes the skins test's files, made
//! from the game's own, into OUT/: a recolored Battlefield, the same with
//! its collision raised, and recolored common effects, HUD and character
//! select. TYPES and SYMBOLS are the port build's `types.bin` and
//! `dat_symbols.txt`, which say where each file's images are.
//!
//! Every image, palette and material color of a file, and each particle
//! texture, goes through one color map, in place: each file keeps its
//! original's layout. Gray images (I4, I8, IA4, IA8) stay as they are.

use anyhow::{Context, Result, bail};
use gc_iso::Disc;
use gx_texture::{PaletteFormat, TextureFormat, decode_image, decode_palette, encode_texture, image_data_size};
use melee_dat::{hsd::Archive, project::Project};
use std::{collections::HashSet, path::Path};

/// (file on the disc, file written, color map, raise the collision)
const FILES: &[(&str, &str, fn([u8; 4]) -> [u8; 4], bool)] = &[
    ("GrNBa.dat", "GrNBa-pink.dat", pink, false),
    ("GrNBa.dat", "GrNBa-raised.dat", pink, true),
    ("EfCoData.dat", "EfCoData-green.dat", green, false),
    ("IfAll.usd", "IfAll-green.usd", green, false),
    ("MnSlChr.usd", "MnSlChr-pink.usd", pink, false),
];

/// How far the raised stage's collision moves up
const RAISE: f32 = 12.0;
/// Where an archive's data starts in its file
const DATA: usize = 0x20;

fn byte(v: f32) -> u8 {
    (v.clamp(0.0, 1.0) * 255.0).round() as u8
}

/// The color with its hue set to `to` (degrees), keeping its lightness, and
/// grays tinted
fn hue(c: [u8; 4], to: f32) -> [u8; 4] {
    let [r, g, b] = [c[0], c[1], c[2]].map(|v| f32::from(v) / 255.0);
    let max = r.max(g).max(b);
    let d = (max - r.min(g).min(b)).max(0.35 * max);
    let min = max - d;
    let h = to / 60.0;
    let x = d * (1.0 - (h % 2.0 - 1.0).abs());
    let (r, g, b) = match h as u32 {
        0 => (d, x, 0.0),
        1 => (x, d, 0.0),
        2 => (0.0, d, x),
        3 => (0.0, x, d),
        4 => (x, 0.0, d),
        _ => (d, 0.0, x),
    };
    [byte(r + min), byte(g + min), byte(b + min), c[3]]
}

fn pink(c: [u8; 4]) -> [u8; 4] {
    hue(c, 320.0)
}

fn green(c: [u8; 4]) -> [u8; 4] {
    hue(c, 120.0)
}

fn be(bytes: &[u8], at: usize) -> Result<u32> {
    let b = bytes.get(at..at + 4).context("out of the file")?;
    Ok(u32::from_be_bytes([b[0], b[1], b[2], b[3]]))
}

fn be16(bytes: &[u8], at: usize) -> Result<u16> {
    let b = bytes.get(at..at + 2).context("out of the file")?;
    Ok(u16::from_be_bytes([b[0], b[1]]))
}

fn palette_entry([r, g, b, a]: [u8; 4], format: PaletteFormat) -> Option<u16> {
    let (r, g, b, a) = (u16::from(r), u16::from(g), u16::from(b), u16::from(a));
    match format {
        PaletteFormat::Rgb565 => Some((r >> 3) << 11 | (g >> 2) << 5 | b >> 3),
        PaletteFormat::Rgb5a3 if a == 255 => Some(0x8000 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3),
        PaletteFormat::Rgb5a3 => Some((a >> 5) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4),
        _ => None,
    }
}

/// Recolors what `edits` points at, in the file's data (`data`, from DATA)
struct Edits<'a> {
    file: &'a mut Vec<u8>,
    map: fn([u8; 4]) -> [u8; 4],
    /// Data already recolored, by offset: images and palettes are shared
    done: HashSet<usize>,
    images: usize,
    palettes: usize,
}

impl Edits<'_> {
    /// `width` x `height` texels of `format` at `at` (data offset); palette
    /// formats are left to their palettes
    fn image(&mut self, at: usize, width: u16, height: u16, format: u32) -> Result<()> {
        let Ok(format) = TextureFormat::try_from(format) else { return Ok(()) };
        if !matches!(format, TextureFormat::Rgb565 | TextureFormat::Rgb5a3 | TextureFormat::Rgba8 | TextureFormat::Cmpr)
            || !self.done.insert(at)
        {
            return Ok(());
        }
        let size = image_data_size(width, height, format)?;
        let raw = self.file.get(DATA + at..DATA + at + size).context("image out of the file")?;
        let rgba = decode_image(raw, width, height, format, None)?;
        let mapped: Vec<u8> = rgba.chunks_exact(4).flat_map(|p| (self.map)([p[0], p[1], p[2], p[3]])).collect();
        let out = encode_texture(&mapped, width, height, format, None)?;
        self.file[DATA + at..DATA + at + size].copy_from_slice(&out);
        self.images += 1;
        Ok(())
    }

    fn palette(&mut self, at: usize, format: u32, count: u16) -> Result<()> {
        let Ok(format) = PaletteFormat::try_from(format) else { return Ok(()) };
        if !self.done.insert(at) {
            return Ok(());
        }
        let raw = self.file.get(DATA + at..).context("palette out of the file")?;
        let colors = decode_palette(raw, format, count)?;
        for (i, c) in colors.into_iter().enumerate() {
            if let Some(e) = palette_entry((self.map)(c), format) {
                self.file[DATA + at + i * 2..DATA + at + i * 2 + 2].copy_from_slice(&e.to_be_bytes());
            }
        }
        self.palettes += 1;
        Ok(())
    }

    fn color(&mut self, at: usize) {
        let c = &mut self.file[DATA + at..DATA + at + 4];
        let mapped = (self.map)([c[0], c[1], c[2], c[3]]);
        c.copy_from_slice(&mapped);
    }

    /// A particle texture bank (`psLoadTexGroups`)
    fn tex_bank(&mut self, bank: usize) -> Result<()> {
        let n = be(self.file, DATA + bank)? as usize;
        for g in 0..n {
            let offset = be(self.file, DATA + bank + 4 + g * 4)? as usize;
            if offset == 0 {
                continue;
            }
            let group = DATA + bank + offset;
            let (num, fmt, tlutfmt) = (be(self.file, group)?, be(self.file, group + 4)?, be(self.file, group + 8)?);
            let (w, h) = (be(self.file, group + 0xC)? as u16, be(self.file, group + 0x10)? as u16);
            if (8..=10).contains(&fmt) {
                let (palnum, palflag) = (be16(self.file, group + 0x14)?, be16(self.file, group + 0x16)?);
                let palettes = if palflag & 1 != 0 { 1 } else if palnum != 0 { u32::from(palnum) } else { num };
                let colors = if fmt == 8 { 16 } else { 256 };
                for p in 0..palettes {
                    let image = be(self.file, group + 0x18 + (num + p) as usize * 4)? as usize;
                    if image != 0 {
                        self.palette(bank + image, tlutfmt, colors)?;
                    }
                }
            } else {
                for i in 0..num {
                    let image = be(self.file, group + 0x18 + i as usize * 4)? as usize;
                    if image != 0 {
                        self.image(bank + image, w, h, fmt)?;
                    }
                }
            }
        }
        Ok(())
    }
}

fn recolor(project: &Project, name: &str, file: &mut Vec<u8>, map: fn([u8; 4]) -> [u8; 4]) -> Result<(usize, usize)> {
    let copy = file.clone();
    let archive = Archive::parse(&copy)?;
    let (_, walk) = project.walk(name, 0, &archive);
    let data = archive.data;
    let mut edits = Edits { file, map, done: HashSet::new(), images: 0, palettes: 0 };
    let ptr = |at: usize| -> Result<usize> { Ok(be(data, at)? as usize) };
    for &at in walk.objects.keys() {
        let at = at as usize;
        let ty = project.object_type(&walk, at as u32);
        match ty.trim_start_matches("struct ") {
            "HSD_ImageDesc" => {
                let image = ptr(at)?;
                if image != 0 {
                    edits.image(image, be16(data, at + 4)?, be16(data, at + 6)?, be(data, at + 8)?)?;
                }
            }
            "_HSD_TlutDesc" => {
                let lut = ptr(at)?;
                if lut != 0 {
                    edits.palette(lut, be(data, at + 4)?, be16(data, at + 0xC)?)?;
                }
            }
            "HSD_Material" => {
                for c in [0, 4, 8] {
                    edits.color(at + c);
                }
            }
            _ => {}
        }
    }
    let relocs: HashSet<u32> = archive.relocs.iter().copied().collect();
    for (root, symbol) in archive.named_publics() {
        let at = symbol.offset as usize;
        if root == b"map_texg" {
            edits.tex_bank(at)?;
        } else if root.ends_with(b"DataTable") && relocs.contains(&(symbol.offset + 4)) {
            edits.tex_bank(ptr(at + 4)?)?;
        }
    }
    Ok((edits.images, edits.palettes))
}

/// Moves every collision vertex of the stage file up by `RAISE`
/// (`MapCollData`: a pointer to the vertices, then their count)
fn raise(file: &mut [u8]) -> Result<()> {
    let copy = file.to_vec();
    let archive = Archive::parse(&copy)?;
    for (root, symbol) in archive.named_publics() {
        if root != b"coll_data" {
            continue;
        }
        let at = symbol.offset as usize;
        let verts = DATA + be(archive.data, at)? as usize;
        let count = be(archive.data, at + 4)? as usize;
        for v in 0..count {
            let y = verts + v * 8 + 4;
            let moved = f32::from_bits(be(file, y)?) + RAISE;
            file[y..y + 4].copy_from_slice(&moved.to_bits().to_be_bytes());
        }
        return Ok(());
    }
    bail!("no coll_data")
}

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().collect();
    let [_, iso, types, symbols, out] = args.as_slice() else {
        bail!("usage: skins-test-gen ISO TYPES SYMBOLS OUT");
    };
    let (project, _) = Project::open(types.as_ref(), symbols.as_ref())?;
    let mut disc = Disc::open(iso).with_context(|| iso.clone())?;
    std::fs::create_dir_all(out).with_context(|| out.clone())?;
    for &(from, to, map, raised) in FILES {
        let mut bytes = disc.read(from).with_context(|| format!("{from} on the disc"))?;
        let (images, palettes) = recolor(&project, from, &mut bytes, map).with_context(|| from.to_string())?;
        if raised {
            raise(&mut bytes).with_context(|| to.to_string())?;
        }
        std::fs::write(Path::new(out).join(to), &bytes).with_context(|| to.to_string())?;
        println!("{to}: from {from}, {images} images and {palettes} palettes recolored");
    }
    Ok(())
}
