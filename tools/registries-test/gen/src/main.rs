//! registries-test-gen ISO OUT: writes the registries test mods' files that
//! come from the game's own (recolored costumes, Pink FD's stage file, a song) into
//! OUT/<mod folder>/assets/, from the disc at ISO.
//!
//! Every texture, vertex color and material color of the file goes through
//! one color map. Edits stay in place (dat-edit), so each file keeps its
//! original's layout.

use anyhow::{Context, Result, bail};
use dat_edit::{MaterialColor, TextureDocument, TextureIndex, UseIndex};
use gc_iso::Disc;
use std::path::Path;

/// (mod folder, file on the disc, file written, color map)
const FILES: &[(&str, &str, &str, fn([u8; 4]) -> [u8; 4])] = &[
    ("test.heavy-mario-colors", "PlMrNr.dat", "PlMr-gold.dat", gold),
    ("test.heavy-mario-colors", "PlMrNr.dat", "PlMr-shadow.dat", shadow),
    ("test.fox-colors", "PlFxNr.dat", "PlFx-teal.dat", teal),
    ("test.pink-fd", "GrNLa.dat", "GrPfd.dat", pink),
];

/// (mod folder, file on the disc, file written): copied as they are
const COPIES: &[(&str, &str, &str)] = &[("test.stage-code", "flatzone.hps", "song.hps")];

fn luma([r, g, b, _]: [u8; 4]) -> f32 {
    (0.299 * f32::from(r) + 0.587 * f32::from(g) + 0.114 * f32::from(b)) / 255.0
}

fn byte(v: f32) -> u8 {
    (v.clamp(0.0, 1.0) * 255.0).round() as u8
}

fn gold(c: [u8; 4]) -> [u8; 4] {
    let l = luma(c);
    [byte(0.2 + l * 1.0), byte(0.12 + l * 0.8), byte(l * 0.2), c[3]]
}

fn shadow(c: [u8; 4]) -> [u8; 4] {
    let l = luma(c);
    [byte(l * 0.35), byte(l * 0.25), byte(l * 0.45), c[3]]
}

/// The color with its hue (degrees) passed through `to`, keeping lightness and
/// saturation
fn hue(c: [u8; 4], to: impl Fn(f32) -> f32) -> [u8; 4] {
    let [r, g, b] = [c[0], c[1], c[2]].map(|v| f32::from(v) / 255.0);
    let (max, min) = (r.max(g).max(b), r.min(g).min(b));
    let d = max - min;
    if d < 1e-6 {
        return c;
    }
    let h = if max == r {
        ((g - b) / d).rem_euclid(6.0)
    } else if max == g {
        (b - r) / d + 2.0
    } else {
        (r - g) / d + 4.0
    } * 60.0;
    let h = to(h).rem_euclid(360.0) / 60.0;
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

fn teal(c: [u8; 4]) -> [u8; 4] {
    hue(c, |h| h + 150.0)
}

/// Every color of Final Destination pink
fn pink(c: [u8; 4]) -> [u8; 4] {
    hue(c, |_| 320.0)
}

/// `file` with every color it has passed through `map`; says how many
/// textures it couldn't rewrite (shared or animated pixels it leaves alone)
fn recolor(file: Vec<u8>, map: fn([u8; 4]) -> [u8; 4]) -> Result<(Vec<u8>, usize, usize)> {
    let mut doc = TextureDocument::open(file).context("not a DAT the editor reads")?;
    let (mut done, mut skipped) = (0, 0);
    for t in 0..doc.textures().len() {
        let texture = TextureIndex(t);
        let rgba = match doc.pixels(texture, UseIndex(0)) {
            Ok(pixels) => pixels,
            Err(_) => {
                skipped += 1;
                continue;
            }
        };
        let mapped: Vec<u8> = rgba
            .chunks_exact(4)
            .flat_map(|p| map([p[0], p[1], p[2], p[3]]))
            .collect();
        match doc.import(texture, &mapped) {
            Ok(_) => done += 1,
            Err(_) => skipped += 1,
        }
    }
    let surfaces: Vec<usize> = (0..doc.surfaces().len()).collect();
    doc.map_vertex_colors(&surfaces, map)
        .context("recoloring vertex colors")?;
    for s in surfaces {
        let Some(material) = doc.surfaces()[s].material else {
            continue;
        };
        for which in [MaterialColor::Ambient, MaterialColor::Diffuse, MaterialColor::Specular] {
            doc.set_material_color(&[s], which, map(material.get(which)))
                .context("recoloring a material")?;
        }
    }
    Ok((doc.bytes().to_vec(), done, skipped))
}

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().collect();
    let [_, iso, out] = args.as_slice() else {
        bail!("usage: registries-test-gen ISO OUT");
    };
    let mut disc = Disc::open(iso).with_context(|| iso.clone())?;
    for &(folder, from, to, map) in FILES {
        let original = disc.read(from).with_context(|| format!("{from} on the disc"))?;
        let (bytes, done, skipped) = recolor(original, map).with_context(|| from.to_string())?;
        let dir = Path::new(out).join(folder).join("assets");
        std::fs::create_dir_all(&dir).with_context(|| dir.display().to_string())?;
        std::fs::write(dir.join(to), &bytes).with_context(|| to.to_string())?;
        println!("{folder}/assets/{to}: from {from}, {done} textures recolored, {skipped} left");
    }
    for &(folder, from, to) in COPIES {
        let bytes = disc.read(from).with_context(|| format!("{from} on the disc"))?;
        let dir = Path::new(out).join(folder).join("assets");
        std::fs::create_dir_all(&dir).with_context(|| dir.display().to_string())?;
        std::fs::write(dir.join(to), &bytes).with_context(|| to.to_string())?;
        println!("{folder}/assets/{to}: {from}, copied");
    }
    Ok(())
}
