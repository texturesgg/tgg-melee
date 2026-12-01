// SPDX-License-Identifier: GPL-3.0-or-later
//! GameCube GX texture & TLUT decoders + epoch-aware GPU texture cache.
//!
//! All formats decode to row-major RGBA8 (`width * height * 4` bytes).
//! Crucially, `GX_TF_I4` and `GX_TF_I8` replicate intensity into ALL four
//! channels `(I, I, I, I)` to match GameCube GX hardware (required for SIS
//! fonts, shadows, masks, and particles that sample `GX_CA_TEXA`).

use std::collections::HashMap;

use crate::render::{tgg_gpu_tex_create, tgg_gpu_tex_destroy, tgg_gpu_tex_upload, TggGpu};
use crate::state::gx_get_tex_buffer_size;
use crate::types::*;

// GX TLUT formats (GXEnum.h)
pub const GX_TL_IA8: u32 = 0;
pub const GX_TL_RGB565: u32 = 1;
pub const GX_TL_RGB5A3: u32 = 2;

#[inline]
fn expand3(v: u8) -> u8 {
    (v << 5) | (v << 2) | (v >> 1)
}

#[inline]
fn expand4(v: u8) -> u8 {
    (v << 4) | v
}

#[inline]
fn expand5(v: u8) -> u8 {
    (v << 3) | (v >> 2)
}

#[inline]
fn expand6(v: u8) -> u8 {
    (v << 2) | (v >> 4)
}

#[inline]
fn decode_rgb565_pixel(p: u16) -> [u8; 4] {
    [
        expand5(((p >> 11) & 0x1F) as u8),
        expand6(((p >> 5) & 0x3F) as u8),
        expand5((p & 0x1F) as u8),
        255,
    ]
}

#[inline]
fn decode_rgb5a3_pixel(p: u16) -> [u8; 4] {
    if (p & 0x8000) != 0 {
        [
            expand5(((p >> 10) & 0x1F) as u8),
            expand5(((p >> 5) & 0x1F) as u8),
            expand5((p & 0x1F) as u8),
            255,
        ]
    } else {
        [
            expand4(((p >> 8) & 0x0F) as u8),
            expand4(((p >> 4) & 0x0F) as u8),
            expand4((p & 0x0F) as u8),
            expand3(((p >> 12) & 0x07) as u8),
        ]
    }
}

pub fn decode_tlut(raw: &[u8], fmt: u32, num_entries: usize) -> Vec<[u8; 4]> {
    let count = num_entries.min(raw.len() / 2);
    let mut out = Vec::with_capacity(count);
    for i in 0..count {
        let entry = u16::from_be_bytes([raw[i * 2], raw[i * 2 + 1]]);
        let rgba = match fmt {
            GX_TL_IA8 => {
                let intensity = (entry & 0xFF) as u8;
                let alpha = (entry >> 8) as u8;
                [intensity, intensity, intensity, alpha]
            }
            GX_TL_RGB565 => decode_rgb565_pixel(entry),
            GX_TL_RGB5A3 => decode_rgb5a3_pixel(entry),
            _ => [255, 0, 255, 255],
        };
        out.push(rgba);
    }
    out
}

fn decode_i4(data: &[u8], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(8) {
        for x in (0..w).step_by(8) {
            for y1 in y..y + 8 {
                for x1 in (x..x + 8).step_by(2) {
                    if inp >= data.len() {
                        return out;
                    }
                    let b = data[inp];
                    inp += 1;
                    if y1 < h && x1 < w {
                        let i = expand4(b >> 4);
                        let o = (y1 * w + x1) * 4;
                        out[o..o + 4].copy_from_slice(&[i, i, i, i]);
                    }
                    if y1 < h && x1 + 1 < w {
                        let i = expand4(b & 0x0F);
                        let o = (y1 * w + x1 + 1) * 4;
                        out[o..o + 4].copy_from_slice(&[i, i, i, i]);
                    }
                }
            }
        }
    }
    out
}

fn decode_i8(data: &[u8], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(4) {
        for x in (0..w).step_by(8) {
            for y1 in y..y + 4 {
                for x1 in x..x + 8 {
                    if inp >= data.len() {
                        return out;
                    }
                    let i = data[inp];
                    inp += 1;
                    if y1 < h && x1 < w {
                        let o = (y1 * w + x1) * 4;
                        out[o..o + 4].copy_from_slice(&[i, i, i, i]);
                    }
                }
            }
        }
    }
    out
}

fn decode_ia4(data: &[u8], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(4) {
        for x in (0..w).step_by(8) {
            for y1 in y..y + 4 {
                for x1 in x..x + 8 {
                    if inp >= data.len() {
                        return out;
                    }
                    let b = data[inp];
                    inp += 1;
                    if y1 < h && x1 < w {
                        let i = expand4(b & 0x0F);
                        let a = expand4(b >> 4);
                        let o = (y1 * w + x1) * 4;
                        out[o..o + 4].copy_from_slice(&[i, i, i, a]);
                    }
                }
            }
        }
    }
    out
}

fn decode_ia8(data: &[u8], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(4) {
        for x in (0..w).step_by(4) {
            for y1 in y..y + 4 {
                for x1 in x..x + 4 {
                    if inp + 1 >= data.len() {
                        return out;
                    }
                    let a = data[inp];
                    let i = data[inp + 1];
                    inp += 2;
                    if y1 < h && x1 < w {
                        let o = (y1 * w + x1) * 4;
                        out[o..o + 4].copy_from_slice(&[i, i, i, a]);
                    }
                }
            }
        }
    }
    out
}

fn decode_rgb565(data: &[u8], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(4) {
        for x in (0..w).step_by(4) {
            for y1 in y..y + 4 {
                for x1 in x..x + 4 {
                    if inp + 1 >= data.len() {
                        return out;
                    }
                    let p = u16::from_be_bytes([data[inp], data[inp + 1]]);
                    inp += 2;
                    if y1 < h && x1 < w {
                        let o = (y1 * w + x1) * 4;
                        out[o..o + 4].copy_from_slice(&decode_rgb565_pixel(p));
                    }
                }
            }
        }
    }
    out
}

fn decode_rgb5a3(data: &[u8], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(4) {
        for x in (0..w).step_by(4) {
            for y1 in y..y + 4 {
                for x1 in x..x + 4 {
                    if inp + 1 >= data.len() {
                        return out;
                    }
                    let p = u16::from_be_bytes([data[inp], data[inp + 1]]);
                    inp += 2;
                    if y1 < h && x1 < w {
                        let o = (y1 * w + x1) * 4;
                        out[o..o + 4].copy_from_slice(&decode_rgb5a3_pixel(p));
                    }
                }
            }
        }
    }
    out
}

fn decode_rgba8(data: &[u8], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(4) {
        for x in (0..w).step_by(4) {
            if inp + 64 > data.len() {
                return out;
            }
            let ar = &data[inp..inp + 32];
            let gb = &data[inp + 32..inp + 64];
            inp += 64;
            for ty in 0..4 {
                for tx in 0..4 {
                    let y1 = y + ty;
                    let x1 = x + tx;
                    if y1 < h && x1 < w {
                        let p = (ty * 4 + tx) * 2;
                        let o = (y1 * w + x1) * 4;
                        out[o] = ar[p + 1];
                        out[o + 1] = gb[p];
                        out[o + 2] = gb[p + 1];
                        out[o + 3] = ar[p];
                    }
                }
            }
        }
    }
    out
}

fn decode_c4(data: &[u8], pal: &[[u8; 4]], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(8) {
        for x in (0..w).step_by(8) {
            for y1 in y..y + 8 {
                for x1 in (x..x + 8).step_by(2) {
                    if inp >= data.len() {
                        return out;
                    }
                    let b = data[inp];
                    inp += 1;
                    if y1 < h && x1 < w {
                        let c = pal.get((b >> 4) as usize).copied().unwrap_or([0, 0, 0, 0]);
                        let o = (y1 * w + x1) * 4;
                        out[o..o + 4].copy_from_slice(&c);
                    }
                    if y1 < h && x1 + 1 < w {
                        let c = pal.get((b & 0x0F) as usize).copied().unwrap_or([0, 0, 0, 0]);
                        let o = (y1 * w + x1 + 1) * 4;
                        out[o..o + 4].copy_from_slice(&c);
                    }
                }
            }
        }
    }
    out
}

fn decode_c8(data: &[u8], pal: &[[u8; 4]], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(4) {
        for x in (0..w).step_by(8) {
            for y1 in y..y + 4 {
                for x1 in x..x + 8 {
                    if inp >= data.len() {
                        return out;
                    }
                    let idx = data[inp] as usize;
                    inp += 1;
                    if y1 < h && x1 < w {
                        let c = pal.get(idx).copied().unwrap_or([0, 0, 0, 0]);
                        let o = (y1 * w + x1) * 4;
                        out[o..o + 4].copy_from_slice(&c);
                    }
                }
            }
        }
    }
    out
}

fn decode_c14x2(data: &[u8], pal: &[[u8; 4]], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(4) {
        for x in (0..w).step_by(4) {
            for y1 in y..y + 4 {
                for x1 in x..x + 4 {
                    if inp + 1 >= data.len() {
                        return out;
                    }
                    let idx = (u16::from_be_bytes([data[inp], data[inp + 1]]) & 0x3FFF) as usize;
                    inp += 2;
                    if y1 < h && x1 < w {
                        let c = pal.get(idx).copied().unwrap_or([0, 0, 0, 0]);
                        let o = (y1 * w + x1) * 4;
                        out[o..o + 4].copy_from_slice(&c);
                    }
                }
            }
        }
    }
    out
}

fn cmpr_palette(c0: u16, c1: u16) -> [[u8; 4]; 4] {
    let p0 = decode_rgb565_pixel(c0);
    let p1 = decode_rgb565_pixel(c1);
    let blend = |w0: u32, w1: u32, sh: u32| -> [u8; 4] {
        [
            ((w0 * p0[0] as u32 + w1 * p1[0] as u32) >> sh) as u8,
            ((w0 * p0[1] as u32 + w1 * p1[1] as u32) >> sh) as u8,
            ((w0 * p0[2] as u32 + w1 * p1[2] as u32) >> sh) as u8,
            255,
        ]
    };
    if c0 > c1 {
        [p0, p1, blend(5, 3, 3), blend(3, 5, 3)]
    } else {
        let avg = blend(1, 1, 1);
        [p0, p1, avg, [avg[0], avg[1], avg[2], 0]]
    }
}

fn decode_cmpr(data: &[u8], w: usize, h: usize) -> Vec<u8> {
    let mut out = vec![0u8; w * h * 4];
    let mut inp = 0usize;
    for y in (0..h).step_by(8) {
        for x in (0..w).step_by(8) {
            for sy in (0..8).step_by(4) {
                for sx in (0..8).step_by(4) {
                    if inp + 8 > data.len() {
                        return out;
                    }
                    let c0 = u16::from_be_bytes([data[inp], data[inp + 1]]);
                    let c1 = u16::from_be_bytes([data[inp + 2], data[inp + 3]]);
                    let pal = cmpr_palette(c0, c1);
                    for py in 0..4 {
                        let row_bits = data[inp + 4 + py];
                        let y1 = y + sy + py;
                        if y1 >= h {
                            continue;
                        }
                        for px in 0..4 {
                            let x1 = x + sx + px;
                            if x1 >= w {
                                continue;
                            }
                            let sel = ((row_bits >> (6 - px * 2)) & 3) as usize;
                            let o = (y1 * w + x1) * 4;
                            out[o..o + 4].copy_from_slice(&pal[sel]);
                        }
                    }
                    inp += 8;
                }
            }
        }
    }
    out
}

pub fn decode_level(
    data: &[u8],
    w: usize,
    h: usize,
    fmt: u32,
    pal: Option<&[[u8; 4]]>,
) -> Vec<u8> {
    match fmt {
        GX_TF_I4 | GX_CTF_R4 | GX_CTF_Z4 => decode_i4(data, w, h),
        GX_TF_I8 | GX_TF_Z8 | GX_CTF_A8 | GX_CTF_R8 | GX_CTF_G8 | GX_CTF_B8 | GX_CTF_Z8M
        | GX_CTF_Z8L => decode_i8(data, w, h),
        GX_TF_IA4 | GX_CTF_RA4 => decode_ia4(data, w, h),
        GX_TF_IA8 | GX_TF_Z16 | GX_CTF_RA8 | GX_CTF_RG8 | GX_CTF_GB8 | GX_CTF_Z16L => {
            decode_ia8(data, w, h)
        }
        GX_TF_RGB565 => decode_rgb565(data, w, h),
        GX_TF_RGB5A3 => decode_rgb5a3(data, w, h),
        GX_TF_RGBA8 | GX_TF_Z24X8 => decode_rgba8(data, w, h),
        GX_TF_C4 => decode_c4(data, pal.unwrap_or(&[]), w, h),
        GX_TF_C8 => decode_c8(data, pal.unwrap_or(&[]), w, h),
        GX_TF_C14X2 => decode_c14x2(data, pal.unwrap_or(&[]), w, h),
        GX_TF_CMPR => decode_cmpr(data, w, h),
        _ => vec![255u8; w * h * 4],
    }
}

pub fn is_paletted(fmt: u32) -> bool {
    matches!(fmt, GX_TF_C4 | GX_TF_C8 | GX_TF_C14X2)
}

/// Fast 4-lane 64-bit hash for detecting CPU mutations to GameCube texture
/// buffers after `GXInvalidateTexAll()`.
#[inline]
fn fast_hash_64(seed: u64, bytes: &[u8]) -> u64 {
    const P1: u64 = 0x9E37_79B1_85EB_CA87;
    const P2: u64 = 0xC2B2_AE3D_27D4_EB4F;
    const P3: u64 = 0x1656_67B1_9E37_79F9;
    const P4: u64 = 0x85EB_CA77_C2B2_AE63;
    const P5: u64 = 0x27D4_EB2F_1656_67C5;

    let mut s0 = seed ^ P1;
    let mut s1 = seed.wrapping_add(P2);
    let mut s2 = seed.wrapping_sub(P3);
    let mut s3 = seed ^ P4;

    let mut chunks = bytes.chunks_exact(32);
    for c in &mut chunks {
        let a = u64::from_ne_bytes([c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]]);
        let b = u64::from_ne_bytes([c[8], c[9], c[10], c[11], c[12], c[13], c[14], c[15]]);
        let d = u64::from_ne_bytes([c[16], c[17], c[18], c[19], c[20], c[21], c[22], c[23]]);
        let e = u64::from_ne_bytes([c[24], c[25], c[26], c[27], c[28], c[29], c[30], c[31]]);
        s0 = (s0 ^ a.wrapping_mul(P2)).rotate_left(31).wrapping_mul(P1);
        s1 = (s1 ^ b.wrapping_mul(P2)).rotate_left(31).wrapping_mul(P1);
        s2 = (s2 ^ d.wrapping_mul(P2)).rotate_left(31).wrapping_mul(P1);
        s3 = (s3 ^ e.wrapping_mul(P2)).rotate_left(31).wrapping_mul(P1);
    }

    let mut h = s0
        .rotate_left(1)
        .wrapping_add(s1.rotate_left(7))
        .wrapping_add(s2.rotate_left(12))
        .wrapping_add(s3.rotate_left(18))
        ^ (bytes.len() as u64).wrapping_mul(P5);

    let mut rem = chunks.remainder().chunks_exact(8);
    for c in &mut rem {
        let v = u64::from_ne_bytes([c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]]);
        h = (h ^ v.wrapping_mul(P2))
            .rotate_left(27)
            .wrapping_mul(P1)
            .wrapping_add(P4);
    }
    for &b in rem.remainder() {
        h = (h ^ (b as u64).wrapping_mul(P5))
            .rotate_left(11)
            .wrapping_mul(P1);
    }
    h ^= h >> 33;
    h = h.wrapping_mul(P2);
    h ^= h >> 29;
    h = h.wrapping_mul(P3);
    h ^= h >> 32;
    h
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
struct TexKey {
    data_ptr: usize,
    width: u16,
    height: u16,
    format: u32,
    mips: u8,
    tlut_ptr: usize,
    tlut_fmt: u32,
    tlut_entries: u16,
}

struct CachedTex {
    gpu_id: u32,
    content_hash: u64,
    last_epoch: u64,
    last_frame: u64,
}

pub struct EfbCopyTex {
    pub gpu_id: u32,
    pub width: u32,
    pub height: u32,
    pub logical_w: u16,
    pub logical_h: u16,
    pub probe_bytes: usize,
    pub probe_hash: u64,
    pub last_epoch: u64,
    pub last_frame: u64,
}

pub struct TexCache {
    entries: HashMap<TexKey, CachedTex>,
    efb_copies: HashMap<usize, EfbCopyTex>,
    pending_destroys: Vec<u32>,
}

impl TexCache {
    pub fn new() -> Self {
        Self {
            entries: HashMap::with_capacity(512),
            efb_copies: HashMap::with_capacity(32),
            pending_destroys: Vec::with_capacity(16),
        }
    }

    /// Release textures whose destruction was deferred until after frame submission.
    pub fn flush_pending_destroys(&mut self, gpu: *mut TggGpu) {
        if self.pending_destroys.is_empty() {
            return;
        }
        if !gpu.is_null() {
            for id in self.pending_destroys.drain(..) {
                unsafe { tgg_gpu_tex_destroy(gpu, id) };
            }
        } else {
            self.pending_destroys.clear();
        }
    }

    pub fn clear(&mut self, gpu: *mut TggGpu) {
        self.flush_pending_destroys(gpu);
        if !gpu.is_null() {
            for e in self.entries.values() {
                unsafe { tgg_gpu_tex_destroy(gpu, e.gpu_id) };
            }
            for e in self.efb_copies.values() {
                unsafe { tgg_gpu_tex_destroy(gpu, e.gpu_id) };
            }
        }
        self.entries.clear();
        self.efb_copies.clear();
    }

    /// Ensure an EFB copy render-target texture exists for `dest_ptr` with `(w, h)`.
    ///
    /// Old textures replaced mid-frame are queued in `pending_destroys` so earlier
    /// ops in the same frame cannot reference a freed or recycled texture ID.
    pub unsafe fn get_or_create_efb_copy(
        &mut self,
        gpu: *mut TggGpu,
        dest_ptr: usize,
        w: u32,
        h: u32,
        logical_w: u16,
        logical_h: u16,
        dst_fmt: u32,
        epoch: u64,
        frame: u64,
    ) -> u32 {
        if dest_ptr == 0 || w == 0 || h == 0 || gpu.is_null() {
            return 0;
        }
        let buf_bytes =
            gx_get_tex_buffer_size(logical_w, logical_h, dst_fmt, false, 0) as usize;
        let probe_bytes = buf_bytes.min(256);
        let probe_hash = if probe_bytes > 0 {
            let raw = unsafe { std::slice::from_raw_parts(dest_ptr as *const u8, probe_bytes) };
            fast_hash_64(0xcbf29ce484222325, raw)
        } else {
            0
        };
        if let Some(existing) = self.efb_copies.get_mut(&dest_ptr) {
            if existing.width == w && existing.height == h {
                existing.logical_w = logical_w;
                existing.logical_h = logical_h;
                existing.probe_bytes = probe_bytes;
                existing.probe_hash = probe_hash;
                existing.last_epoch = epoch;
                existing.last_frame = frame;
                return existing.gpu_id;
            }
            let old_id = existing.gpu_id;
            self.pending_destroys.push(old_id);
        }
        let id = unsafe { tgg_gpu_tex_create(gpu, w, h, 1, true) };
        if id != 0 {
            self.efb_copies.insert(
                dest_ptr,
                EfbCopyTex {
                    gpu_id: id,
                    width: w,
                    height: h,
                    logical_w,
                    logical_h,
                    probe_bytes,
                    probe_hash,
                    last_epoch: epoch,
                    last_frame: frame,
                },
            );
        } else {
            self.efb_copies.remove(&dest_ptr);
        }
        id
    }

    /// Resolve a bound `TexObjRepr` + optional `TlutObjRepr` to a GPU texture handle.
    pub unsafe fn resolve(
        &mut self,
        gpu: *mut TggGpu,
        tex: &TexObjRepr,
        tluts: &[Option<TlutObjRepr>; 20],
        epoch: u64,
        frame: u64,
    ) -> u32 {
        if gpu.is_null() || tex.data.is_null() || tex.width == 0 || tex.height == 0 {
            return 0;
        }
        let data_ptr = tex.data as usize;

        // If an EFB copy wrote directly to this pointer, bind the GPU render target,
        // unless heap reuse changed the dimensions or CPU bytes since the copy.
        let mut stale_efb_copy = false;
        if let Some(copy) = self.efb_copies.get_mut(&data_ptr) {
            let dims_match = (tex.width == copy.logical_w && tex.height == copy.logical_h)
                || (tex.width as u32 == copy.width && tex.height as u32 == copy.height);
            if !dims_match {
                stale_efb_copy = true;
            } else if copy.last_epoch != epoch {
                if copy.probe_bytes > 0 {
                    let raw = unsafe {
                        std::slice::from_raw_parts(tex.data.cast::<u8>(), copy.probe_bytes)
                    };
                    let h = fast_hash_64(0xcbf29ce484222325, raw);
                    if h != copy.probe_hash {
                        stale_efb_copy = true;
                    }
                }
                if !stale_efb_copy {
                    copy.last_epoch = epoch;
                }
            }
            if !stale_efb_copy {
                copy.last_frame = frame;
                return copy.gpu_id;
            }
        }
        if stale_efb_copy {
            if let Some(evicted) = self.efb_copies.remove(&data_ptr) {
                self.pending_destroys.push(evicted.gpu_id);
            }
        }

        let mut mips: u8 = 1;
        if tex.mipmap != 0 {
            let max_l = tex.max_lod.clamp(0.0, 10.0).floor() as u8;
            let mut dim_m = 1u8;
            let mut mw = tex.width;
            let mut mh = tex.height;
            while dim_m <= max_l && (mw > 1 || mh > 1) {
                mw = (mw >> 1).max(1);
                mh = (mh >> 1).max(1);
                dim_m += 1;
            }
            mips = dim_m;
        }

        let (tlut_ptr, tlut_fmt, tlut_entries) = if is_paletted(tex.format) {
            let slot = (tex.tlut as usize).min(tluts.len() - 1);
            if let Some(t) = tluts[slot] {
                (t.data as usize, t.format, t.num_entries)
            } else {
                (0, 0, 0)
            }
        } else {
            (0, 0, 0)
        };

        let key = TexKey {
            data_ptr,
            width: tex.width,
            height: tex.height,
            format: tex.format,
            mips,
            tlut_ptr,
            tlut_fmt,
            tlut_entries,
        };

        if let Some(cached) = self.entries.get_mut(&key) {
            cached.last_frame = frame;
            if cached.last_epoch == epoch {
                return cached.gpu_id;
            }
            // Epoch bumped: verify whether raw bytes actually changed
            let total_bytes = gx_get_tex_buffer_size(
                tex.width,
                tex.height,
                tex.format,
                mips > 1,
                mips.saturating_sub(1),
            ) as usize;
            let raw = unsafe { std::slice::from_raw_parts(tex.data.cast::<u8>(), total_bytes) };
            let mut h = fast_hash_64(0xcbf29ce484222325, raw);
            if tlut_ptr != 0 && tlut_entries > 0 {
                let traw = unsafe {
                    std::slice::from_raw_parts(tlut_ptr as *const u8, tlut_entries as usize * 2)
                };
                h = fast_hash_64(h, traw);
            }
            cached.last_epoch = epoch;
            if h == cached.content_hash {
                return cached.gpu_id;
            }
            cached.content_hash = h;
            let gpu_id = cached.gpu_id;
            unsafe { upload_all_mips(gpu, gpu_id, tex, mips, tlut_ptr, tlut_fmt, tlut_entries) };
            return gpu_id;
        }

        // Cache miss: decode & upload
        let total_bytes = gx_get_tex_buffer_size(
            tex.width,
            tex.height,
            tex.format,
            mips > 1,
            mips.saturating_sub(1),
        ) as usize;
        let raw = unsafe { std::slice::from_raw_parts(tex.data.cast::<u8>(), total_bytes) };
        let mut h = fast_hash_64(0xcbf29ce484222325, raw);
        if tlut_ptr != 0 && tlut_entries > 0 {
            let traw = unsafe {
                std::slice::from_raw_parts(tlut_ptr as *const u8, tlut_entries as usize * 2)
            };
            h = fast_hash_64(h, traw);
        }

        let gpu_id = unsafe {
            tgg_gpu_tex_create(gpu, tex.width as u32, tex.height as u32, mips as u32, false)
        };
        if gpu_id == 0 {
            return 0;
        }
        unsafe { upload_all_mips(gpu, gpu_id, tex, mips, tlut_ptr, tlut_fmt, tlut_entries) };
        self.entries.insert(
            key,
            CachedTex {
                gpu_id,
                content_hash: h,
                last_epoch: epoch,
                last_frame: frame,
            },
        );
        gpu_id
    }

    pub fn sweep_stale(&mut self, gpu: *mut TggGpu, frame: u64) {
        if frame < 600 || (frame % 60) != 0 {
            return;
        }
        let cutoff = frame - 600;
        self.entries.retain(|_, v| {
            if v.last_frame < cutoff {
                if !gpu.is_null() {
                    unsafe { tgg_gpu_tex_destroy(gpu, v.gpu_id) };
                }
                false
            } else {
                true
            }
        });
        self.efb_copies.retain(|_, v| {
            if v.last_frame < cutoff {
                if !gpu.is_null() {
                    unsafe { tgg_gpu_tex_destroy(gpu, v.gpu_id) };
                }
                false
            } else {
                true
            }
        });
    }
}

unsafe fn upload_all_mips(
    gpu: *mut TggGpu,
    gpu_id: u32,
    tex: &TexObjRepr,
    mips: u8,
    tlut_ptr: usize,
    tlut_fmt: u32,
    tlut_entries: u16,
) {
    let pal = if tlut_ptr != 0 && tlut_entries > 0 {
        let traw =
            unsafe { std::slice::from_raw_parts(tlut_ptr as *const u8, tlut_entries as usize * 2) };
        Some(decode_tlut(traw, tlut_fmt, tlut_entries as usize))
    } else {
        None
    };

    let mut offset = 0usize;
    let mut mw = tex.width as usize;
    let mut mh = tex.height as usize;
    for mip in 0..mips {
        let lvl_bytes = gx_get_tex_buffer_size(mw as u16, mh as u16, tex.format, false, 0) as usize;
        let slice = unsafe {
            std::slice::from_raw_parts(tex.data.cast::<u8>().add(offset), lvl_bytes)
        };
        let rgba = decode_level(slice, mw, mh, tex.format, pal.as_deref());
        unsafe {
            tgg_gpu_tex_upload(gpu, gpu_id, mip as u32, mw as u32, mh as u32, rgba.as_ptr());
        }
        offset += lvl_bytes;
        mw = (mw >> 1).max(1);
        mh = (mh >> 1).max(1);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn efb_copy_lru_eviction_and_deferred_destroy() {
        let mut cache = TexCache::new();
        cache.efb_copies.insert(
            0x1000,
            EfbCopyTex {
                gpu_id: 42,
                width: 64,
                height: 64,
                logical_w: 64,
                logical_h: 64,
                probe_bytes: 0,
                probe_hash: 0,
                last_epoch: 1,
                last_frame: 10,
            },
        );
        // Too early to evict at frame 600 (last_frame = 10 >= 0).
        cache.sweep_stale(std::ptr::null_mut(), 600);
        assert!(cache.efb_copies.contains_key(&0x1000));
        // At frame 660 (cutoff = 60 > 10), stale EFB copy is evicted.
        cache.sweep_stale(std::ptr::null_mut(), 660);
        assert!(!cache.efb_copies.contains_key(&0x1000));

        // Deferred destroys flush cleanly even with null gpu handle.
        cache.pending_destroys.push(99);
        cache.flush_pending_destroys(std::ptr::null_mut());
        assert!(cache.pending_destroys.is_empty());
    }
}
