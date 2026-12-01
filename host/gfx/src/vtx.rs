// SPDX-License-Identifier: GPL-3.0-or-later
//! GameCube GX vertex stream decoder and display-list parser.
//!
//! Decodes both immediate-mode streams (`GXBegin`..`GXEnd`) and compiled
//! console display lists (`GXCallDisplayList`) into `DecodedVertex` buffers
//! ready for GPU submission.

use crate::gpu_ffi::GpuVertex;
use crate::state::{DecodedVertex, GxState, VtxArray, VtxAttrFmt};
use crate::types::*;

/// Precomputed `2^-frac` scale table so vertex decode avoids float division per component.
const INV_POW2: [f32; 32] = [
    1.0,
    1.0 / 2.0,
    1.0 / 4.0,
    1.0 / 8.0,
    1.0 / 16.0,
    1.0 / 32.0,
    1.0 / 64.0,
    1.0 / 128.0,
    1.0 / 256.0,
    1.0 / 512.0,
    1.0 / 1024.0,
    1.0 / 2048.0,
    1.0 / 4096.0,
    1.0 / 8192.0,
    1.0 / 16384.0,
    1.0 / 32768.0,
    1.0 / 65536.0,
    1.0 / 131072.0,
    1.0 / 262144.0,
    1.0 / 524288.0,
    1.0 / 1048576.0,
    1.0 / 2097152.0,
    1.0 / 4194304.0,
    1.0 / 8388608.0,
    1.0 / 16777216.0,
    1.0 / 33554432.0,
    1.0 / 67108864.0,
    1.0 / 134217728.0,
    1.0 / 268435456.0,
    1.0 / 536870912.0,
    1.0 / 1073741824.0,
    1.0 / 2147483648.0,
];

/// Cursor over a big-endian GX FIFO / display-list byte stream.
struct Reader<'a> {
    data: &'a [u8],
    pos: usize,
}

impl<'a> Reader<'a> {
    fn new(data: &'a [u8]) -> Self {
        Self { data, pos: 0 }
    }

    fn read_u8(&mut self) -> Option<u8> {
        let b = *self.data.get(self.pos)?;
        self.pos += 1;
        Some(b)
    }

    fn read_u16(&mut self) -> Option<u16> {
        let bytes: [u8; 2] = self.data.get(self.pos..self.pos + 2)?.try_into().ok()?;
        self.pos += 2;
        Some(u16::from_be_bytes(bytes))
    }

    fn take(&mut self, n: usize) -> Option<&'a [u8]> {
        let end = self.pos.checked_add(n)?;
        let slice = self.data.get(self.pos..end)?;
        self.pos = end;
        Some(slice)
    }
}

fn read_u16_endian(bytes: &[u8], off: usize, le: bool) -> u16 {
    let b = [bytes[off], bytes[off + 1]];
    if le {
        u16::from_le_bytes(b)
    } else {
        u16::from_be_bytes(b)
    }
}

fn read_i16_endian(bytes: &[u8], off: usize, le: bool) -> i16 {
    read_u16_endian(bytes, off, le) as i16
}

fn read_u32_endian(bytes: &[u8], off: usize, le: bool) -> u32 {
    let b = [bytes[off], bytes[off + 1], bytes[off + 2], bytes[off + 3]];
    if le {
        u32::from_le_bytes(b)
    } else {
        u32::from_be_bytes(b)
    }
}

fn read_f32_endian(bytes: &[u8], off: usize, le: bool) -> f32 {
    f32::from_bits(read_u32_endian(bytes, off, le))
}

fn comp_byte_size(ty: u32) -> usize {
    match ty {
        GX_U8 | GX_S8 => 1,
        GX_U16 | GX_S16 => 2,
        GX_F32 => 4,
        _ => 4,
    }
}

fn color_byte_size(ty: u32) -> usize {
    match ty {
        GX_RGB565 | GX_RGBA4 => 2,
        GX_RGB8 | GX_RGBA6 => 3,
        GX_RGBX8 | GX_RGBA8 => 4,
        _ => 4,
    }
}

#[inline(always)]
fn read_scalar_scaled(bytes: &[u8], off: usize, ty: u32, scale: f32, le: bool) -> f32 {
    match ty {
        GX_F32 => read_f32_endian(bytes, off, le),
        GX_S16 => (read_i16_endian(bytes, off, le) as f32) * scale,
        GX_U16 => (read_u16_endian(bytes, off, le) as f32) * scale,
        GX_S8 => (bytes[off] as i8 as f32) * scale,
        GX_U8 => (bytes[off] as f32) * scale,
        _ => 0.0,
    }
}

#[inline(always)]
fn read_scalar(bytes: &[u8], off: usize, ty: u32, frac: u8, le: bool) -> f32 {
    let scale = INV_POW2[(frac & 31) as usize];
    read_scalar_scaled(bytes, off, ty, scale, le)
}

fn read_color(bytes: &[u8], off: usize, ty: u32, le: bool) -> [f32; 4] {
    match ty {
        GX_RGB565 => {
            let v = read_u16_endian(bytes, off, le);
            let r = ((v >> 11) & 0x1F) as f32 / 31.0;
            let g = ((v >> 5) & 0x3F) as f32 / 63.0;
            let b = (v & 0x1F) as f32 / 31.0;
            [r, g, b, 1.0]
        }
        GX_RGB8 => [
            bytes[off] as f32 / 255.0,
            bytes[off + 1] as f32 / 255.0,
            bytes[off + 2] as f32 / 255.0,
            1.0,
        ],
        GX_RGBX8 => [
            bytes[off] as f32 / 255.0,
            bytes[off + 1] as f32 / 255.0,
            bytes[off + 2] as f32 / 255.0,
            1.0,
        ],
        GX_RGBA4 => {
            let v = read_u16_endian(bytes, off, le);
            let r = ((v >> 12) & 0xF) as f32 / 15.0;
            let g = ((v >> 8) & 0xF) as f32 / 15.0;
            let b = ((v >> 4) & 0xF) as f32 / 15.0;
            let a = (v & 0xF) as f32 / 15.0;
            [r, g, b, a]
        }
        GX_RGBA6 => {
            let v = ((bytes[off] as u32) << 16)
                | ((bytes[off + 1] as u32) << 8)
                | (bytes[off + 2] as u32);
            let r = ((v >> 18) & 0x3F) as f32 / 63.0;
            let g = ((v >> 12) & 0x3F) as f32 / 63.0;
            let b = ((v >> 6) & 0x3F) as f32 / 63.0;
            let a = (v & 0x3F) as f32 / 63.0;
            [r, g, b, a]
        }
        GX_RGBA8 => [
            bytes[off] as f32 / 255.0,
            bytes[off + 1] as f32 / 255.0,
            bytes[off + 2] as f32 / 255.0,
            bytes[off + 3] as f32 / 255.0,
        ],
        _ => [1.0, 1.0, 1.0, 1.0],
    }
}

/// SAFETY: `arr` must point to valid memory owned by the game for at least
/// `index * stride + elem_bytes` bytes (clamped against `arr.size` when non-zero).
unsafe fn indexed_slice(arr: &VtxArray, index: usize, elem_bytes: usize) -> Option<&'static [u8]> {
    if arr.data.is_null() {
        return None;
    }
    let off = index.checked_mul(arr.stride as usize)?;
    let end = off.checked_add(elem_bytes)?;
    if arr.size != 0 && end > arr.size as usize {
        return None;
    }
    Some(unsafe { std::slice::from_raw_parts(arr.data.add(off), elem_bytes) })
}

fn attr_direct_bytes(attr: u32, fmt: VtxAttrFmt) -> usize {
    match attr {
        GX_VA_PNMTXIDX..=GX_VA_TEX7MTXIDX => 1,
        GX_VA_POS => {
            let comps = if fmt.cnt == GX_POS_XYZ { 3 } else { 2 };
            comps * comp_byte_size(fmt.ty)
        }
        GX_VA_NRM => 3 * comp_byte_size(fmt.ty),
        GX_VA_NBT => 9 * comp_byte_size(fmt.ty),
        GX_VA_CLR0 | GX_VA_CLR1 => color_byte_size(fmt.ty),
        GX_VA_TEX0..=GX_VA_TEX7 => {
            let comps = if fmt.cnt == GX_TEX_ST { 2 } else { 1 };
            comps * comp_byte_size(fmt.ty)
        }
        _ => 0,
    }
}

/// Decode `nverts` vertices from `reader` using `state.vcd`, `state.vat[vtx_fmt]`,
/// and `state.arrays`, appending decoded vertices to `state.decoded_scratch`.
///
/// Returns `true` if all vertices were decoded cleanly.
pub unsafe fn decode_vertices(
    state: &mut GxState,
    vtx_fmt: u8,
    nverts: u16,
    stream: &[u8],
    offset: &mut usize,
) -> bool {
    let fmt_idx = (vtx_fmt as usize) & 7;
    let vat = state.vat[fmt_idx];
    let vcd = state.vcd;
    let arrays = state.arrays;
    let default_mtx = state.current_mtx as u8;
    let has_binrms = state.has_binrms;

    let mut r = Reader::new(&stream[*offset..]);
    state.decoded_scratch.clear();
    state.decoded_scratch.reserve(nverts as usize);

    for _ in 0..nverts {
        let mut v = DecodedVertex {
            pos: [0.0; 3],
            nrm: [0.0, 0.0, 1.0],
            binrm: [0.0, 1.0, 0.0],
            tangent: [1.0, 0.0, 0.0],
            clr: [[1.0; 4]; 2],
            tex: [[0.0; 2]; 8],
            pn_mtx_idx: default_mtx,
            tex_mtx_idx: [GX_IDENTITY as u8; 8],
        };

        // 0: PNMTXIDX
        if vcd[GX_VA_PNMTXIDX as usize] == GX_DIRECT {
            let Some(m) = r.read_u8() else { return false };
            v.pn_mtx_idx = m;
        }
        // 1..=8: TEX0..7 MTXIDX
        for t in 0..8 {
            if vcd[GX_VA_TEX0MTXIDX as usize + t] == GX_DIRECT {
                let Some(m) = r.read_u8() else { return false };
                v.tex_mtx_idx[t] = m;
            }
        }

        // 9: POS
        match vcd[GX_VA_POS as usize] {
            GX_NONE => {}
            GX_DIRECT => {
                let f = vat[GX_VA_POS as usize];
                let comps = if f.cnt == GX_POS_XYZ { 3 } else { 2 };
                let csz = comp_byte_size(f.ty);
                let Some(raw) = r.take(comps * csz) else {
                    return false;
                };
                v.pos[0] = read_scalar(raw, 0, f.ty, f.frac, false);
                v.pos[1] = read_scalar(raw, csz, f.ty, f.frac, false);
                v.pos[2] = if comps == 3 {
                    read_scalar(raw, 2 * csz, f.ty, f.frac, false)
                } else {
                    0.0
                };
            }
            mode @ (GX_INDEX8 | GX_INDEX16) => {
                let idx = if mode == GX_INDEX8 {
                    match r.read_u8() {
                        Some(x) => x as usize,
                        None => return false,
                    }
                } else {
                    match r.read_u16() {
                        Some(x) => x as usize,
                        None => return false,
                    }
                };
                let f = vat[GX_VA_POS as usize];
                let comps = if f.cnt == GX_POS_XYZ { 3 } else { 2 };
                let csz = comp_byte_size(f.ty);
                let arr = &arrays[GX_VA_POS as usize];
                if let Some(raw) = unsafe { indexed_slice(arr, idx, comps * csz) } {
                    v.pos[0] = read_scalar(raw, 0, f.ty, f.frac, arr.le);
                    v.pos[1] = read_scalar(raw, csz, f.ty, f.frac, arr.le);
                    v.pos[2] = if comps == 3 {
                        read_scalar(raw, 2 * csz, f.ty, f.frac, arr.le)
                    } else {
                        0.0
                    };
                }
            }
            _ => {}
        }

        // 10 / 25: NRM or NBT
        let nrm_attr = if has_binrms { GX_VA_NBT } else { GX_VA_NRM };
        let nrm_mode = vcd[nrm_attr as usize];
        if nrm_mode != GX_NONE {
            let f = vat[GX_VA_NRM as usize];
            let csz = comp_byte_size(f.ty);
            let frac = match f.ty {
                GX_S8 => 6,
                GX_S16 => 14,
                _ => 0,
            };
            let is_nbt3 = has_binrms && f.cnt == GX_NRM_NBT3;
            match nrm_mode {
                GX_DIRECT => {
                    let ncomps = if has_binrms { 9 } else { 3 };
                    let Some(raw) = r.take(ncomps * csz) else {
                        return false;
                    };
                    v.nrm[0] = read_scalar(raw, 0, f.ty, frac, false);
                    v.nrm[1] = read_scalar(raw, csz, f.ty, frac, false);
                    v.nrm[2] = read_scalar(raw, 2 * csz, f.ty, frac, false);
                    if has_binrms {
                        v.binrm[0] = read_scalar(raw, 3 * csz, f.ty, frac, false);
                        v.binrm[1] = read_scalar(raw, 4 * csz, f.ty, frac, false);
                        v.binrm[2] = read_scalar(raw, 5 * csz, f.ty, frac, false);
                        v.tangent[0] = read_scalar(raw, 6 * csz, f.ty, frac, false);
                        v.tangent[1] = read_scalar(raw, 7 * csz, f.ty, frac, false);
                        v.tangent[2] = read_scalar(raw, 8 * csz, f.ty, frac, false);
                    }
                }
                mode @ (GX_INDEX8 | GX_INDEX16) => {
                    let read_idx = |r: &mut Reader<'_>| -> Option<usize> {
                        if mode == GX_INDEX8 {
                            r.read_u8().map(|x| x as usize)
                        } else {
                            r.read_u16().map(|x| x as usize)
                        }
                    };
                    let Some(idx_n) = read_idx(&mut r) else {
                        return false;
                    };
                    let arr = &arrays[GX_VA_NRM as usize];
                    if is_nbt3 {
                        // NBT3 carries three separate indices (N, B, T)
                        let Some(idx_b) = read_idx(&mut r) else {
                            return false;
                        };
                        let Some(idx_t) = read_idx(&mut r) else {
                            return false;
                        };
                        if let Some(raw) = unsafe { indexed_slice(arr, idx_n, 3 * csz) } {
                            v.nrm[0] = read_scalar(raw, 0, f.ty, frac, arr.le);
                            v.nrm[1] = read_scalar(raw, csz, f.ty, frac, arr.le);
                            v.nrm[2] = read_scalar(raw, 2 * csz, f.ty, frac, arr.le);
                        }
                        if let Some(raw) = unsafe { indexed_slice(arr, idx_b, 3 * csz) } {
                            v.binrm[0] = read_scalar(raw, 0, f.ty, frac, arr.le);
                            v.binrm[1] = read_scalar(raw, csz, f.ty, frac, arr.le);
                            v.binrm[2] = read_scalar(raw, 2 * csz, f.ty, frac, arr.le);
                        }
                        if let Some(raw) = unsafe { indexed_slice(arr, idx_t, 3 * csz) } {
                            v.tangent[0] = read_scalar(raw, 0, f.ty, frac, arr.le);
                            v.tangent[1] = read_scalar(raw, csz, f.ty, frac, arr.le);
                            v.tangent[2] = read_scalar(raw, 2 * csz, f.ty, frac, arr.le);
                        }
                    } else if has_binrms {
                        // GX_NRM_NBT: single index into 9-component (N, B, T) element
                        if let Some(raw) = unsafe { indexed_slice(arr, idx_n, 9 * csz) } {
                            v.nrm[0] = read_scalar(raw, 0, f.ty, frac, arr.le);
                            v.nrm[1] = read_scalar(raw, csz, f.ty, frac, arr.le);
                            v.nrm[2] = read_scalar(raw, 2 * csz, f.ty, frac, arr.le);
                            v.binrm[0] = read_scalar(raw, 3 * csz, f.ty, frac, arr.le);
                            v.binrm[1] = read_scalar(raw, 4 * csz, f.ty, frac, arr.le);
                            v.binrm[2] = read_scalar(raw, 5 * csz, f.ty, frac, arr.le);
                            v.tangent[0] = read_scalar(raw, 6 * csz, f.ty, frac, arr.le);
                            v.tangent[1] = read_scalar(raw, 7 * csz, f.ty, frac, arr.le);
                            v.tangent[2] = read_scalar(raw, 8 * csz, f.ty, frac, arr.le);
                        }
                    } else if let Some(raw) = unsafe { indexed_slice(arr, idx_n, 3 * csz) } {
                        v.nrm[0] = read_scalar(raw, 0, f.ty, frac, arr.le);
                        v.nrm[1] = read_scalar(raw, csz, f.ty, frac, arr.le);
                        v.nrm[2] = read_scalar(raw, 2 * csz, f.ty, frac, arr.le);
                    }
                }
                _ => {}
            }
        }

        // 11..=12: CLR0, CLR1
        for c in 0..2 {
            let attr = GX_VA_CLR0 as usize + c;
            match vcd[attr] {
                GX_NONE => {}
                GX_DIRECT => {
                    let f = vat[attr];
                    let sz = color_byte_size(f.ty);
                    let Some(raw) = r.take(sz) else { return false };
                    v.clr[c] = read_color(raw, 0, f.ty, false);
                }
                mode @ (GX_INDEX8 | GX_INDEX16) => {
                    let idx = if mode == GX_INDEX8 {
                        match r.read_u8() {
                            Some(x) => x as usize,
                            None => return false,
                        }
                    } else {
                        match r.read_u16() {
                            Some(x) => x as usize,
                            None => return false,
                        }
                    };
                    let f = vat[attr];
                    let sz = color_byte_size(f.ty);
                    let arr = &arrays[attr];
                    if let Some(raw) = unsafe { indexed_slice(arr, idx, sz) } {
                        v.clr[c] = read_color(raw, 0, f.ty, arr.le);
                    }
                }
                _ => {}
            }
        }

        // 13..=20: TEX0..TEX7
        for t in 0..8 {
            let attr = GX_VA_TEX0 as usize + t;
            match vcd[attr] {
                GX_NONE => {}
                GX_DIRECT => {
                    let f = vat[attr];
                    let comps = if f.cnt == GX_TEX_ST { 2 } else { 1 };
                    let csz = comp_byte_size(f.ty);
                    let Some(raw) = r.take(comps * csz) else {
                        return false;
                    };
                    v.tex[t][0] = read_scalar(raw, 0, f.ty, f.frac, false);
                    v.tex[t][1] = if comps == 2 {
                        read_scalar(raw, csz, f.ty, f.frac, false)
                    } else {
                        0.0
                    };
                }
                mode @ (GX_INDEX8 | GX_INDEX16) => {
                    let idx = if mode == GX_INDEX8 {
                        match r.read_u8() {
                            Some(x) => x as usize,
                            None => return false,
                        }
                    } else {
                        match r.read_u16() {
                            Some(x) => x as usize,
                            None => return false,
                        }
                    };
                    let f = vat[attr];
                    let comps = if f.cnt == GX_TEX_ST { 2 } else { 1 };
                    let csz = comp_byte_size(f.ty);
                    let arr = &arrays[attr];
                    if let Some(raw) = unsafe { indexed_slice(arr, idx, comps * csz) } {
                        v.tex[t][0] = read_scalar(raw, 0, f.ty, f.frac, arr.le);
                        v.tex[t][1] = if comps == 2 {
                            read_scalar(raw, csz, f.ty, f.frac, arr.le)
                        } else {
                            0.0
                        };
                    }
                }
                _ => {}
            }
        }

        state.decoded_scratch.push(v);
    }

    *offset += r.pos;
    true
}

/// Decode `nverts` vertices directly into `out: &mut Vec<GpuVertex>` for
/// triangle/quad/strip/fan draws, avoiding the intermediate `DecodedVertex` copy
/// and hoisting active-attribute metadata outside the per-vertex loop.
pub unsafe fn decode_into_gpu_verts(
    state: &GxState,
    vtx_fmt: u8,
    nverts: u16,
    stream: &[u8],
    offset: &mut usize,
    out: &mut Vec<GpuVertex>,
) -> bool {
    let fmt_idx = (vtx_fmt as usize) & 7;
    let vat = &state.vat[fmt_idx];
    let vcd = &state.vcd;
    let arrays = &state.arrays;
    let has_binrms = state.has_binrms;

    let has_pn_direct = vcd[GX_VA_PNMTXIDX as usize] == GX_DIRECT;
    let mut mtx_flags = if vcd[GX_VA_PNMTXIDX as usize] != GX_NONE {
        1u32
    } else {
        0u32
    };
    let mut tex_mtx_mask = 0u8;
    for t in 0..8 {
        let mode = vcd[GX_VA_TEX0MTXIDX as usize + t];
        if mode != GX_NONE {
            mtx_flags |= 1 << (1 + t);
            if mode == GX_DIRECT {
                tex_mtx_mask |= 1 << t;
            }
        }
    }

    let pos_mode = vcd[GX_VA_POS as usize];
    let pos_f = vat[GX_VA_POS as usize];
    let pos_comps = if pos_f.cnt == GX_POS_XYZ { 3 } else { 2 };
    let pos_csz = comp_byte_size(pos_f.ty);
    let pos_scale = INV_POW2[(pos_f.frac & 31) as usize];
    let pos_arr = &arrays[GX_VA_POS as usize];

    let nrm_attr = if has_binrms { GX_VA_NBT } else { GX_VA_NRM };
    let nrm_mode = vcd[nrm_attr as usize];
    let nrm_f = vat[GX_VA_NRM as usize];
    let nrm_csz = comp_byte_size(nrm_f.ty);
    let nrm_frac: u8 = match nrm_f.ty {
        GX_S8 => 6,
        GX_S16 => 14,
        _ => 0,
    };
    let nrm_scale = INV_POW2[nrm_frac as usize];
    let nrm_arr = &arrays[GX_VA_NRM as usize];
    let nrm_nbt3 = has_binrms && nrm_f.cnt == GX_NRM_NBT3;

    let clr0_mode = vcd[GX_VA_CLR0 as usize];
    let clr1_mode = vcd[GX_VA_CLR1 as usize];
    let clr_mask = ((clr0_mode != GX_NONE) as u8) | (((clr1_mode != GX_NONE) as u8) << 1);

    let mut tex_mask = 0u8;
    for t in 0..8 {
        if vcd[GX_VA_TEX0 as usize + t] != GX_NONE {
            tex_mask |= 1 << t;
        }
    }

    let id = GX_IDENTITY as u32;
    let default_tm = id | (id << 8) | (id << 16) | (id << 24);
    let base = GpuVertex {
        pos: [0.0; 3],
        nrm: [0.0, 0.0, 1.0],
        clr0: [1.0; 4],
        clr1: [1.0; 4],
        uv01: [0.0; 4],
        uv23: [0.0; 4],
        uv45: [0.0; 4],
        uv67: [0.0; 4],
        mtx: [state.current_mtx as u8 as u32, default_tm, default_tm, mtx_flags],
        binrm: [0.0, 1.0, 0.0],
        tangent: [1.0, 0.0, 0.0],
        screen_off: [0.0, 0.0],
    };

    let mut r = Reader::new(&stream[*offset..]);
    let start_len = out.len();
    out.reserve(nverts as usize);

    for _ in 0..nverts {
        let mut v = base;

        if has_pn_direct {
            let Some(m) = r.read_u8() else {
                out.truncate(start_len);
                return false;
            };
            v.mtx[0] = m as u32;
        }
        if tex_mtx_mask != 0 {
            let mut m = tex_mtx_mask;
            while m != 0 {
                let t = m.trailing_zeros() as usize;
                m &= m - 1;
                let Some(val) = r.read_u8() else {
                    out.truncate(start_len);
                    return false;
                };
                let shift = (t & 3) * 8;
                if t < 4 {
                    v.mtx[1] = (v.mtx[1] & !(0xFFu32 << shift)) | ((val as u32) << shift);
                } else {
                    v.mtx[2] = (v.mtx[2] & !(0xFFu32 << shift)) | ((val as u32) << shift);
                }
            }
        }

        // POS
        match pos_mode {
            GX_NONE => {}
            GX_DIRECT => {
                let Some(raw) = r.take(pos_comps * pos_csz) else {
                    out.truncate(start_len);
                    return false;
                };
                v.pos[0] = read_scalar_scaled(raw, 0, pos_f.ty, pos_scale, false);
                v.pos[1] = read_scalar_scaled(raw, pos_csz, pos_f.ty, pos_scale, false);
                if pos_comps == 3 {
                    v.pos[2] = read_scalar_scaled(raw, 2 * pos_csz, pos_f.ty, pos_scale, false);
                }
            }
            GX_INDEX8 | GX_INDEX16 => {
                let idx = if pos_mode == GX_INDEX8 {
                    match r.read_u8() {
                        Some(x) => x as usize,
                        None => {
                            out.truncate(start_len);
                            return false;
                        }
                    }
                } else {
                    match r.read_u16() {
                        Some(x) => x as usize,
                        None => {
                            out.truncate(start_len);
                            return false;
                        }
                    }
                };
                if let Some(raw) = unsafe { indexed_slice(pos_arr, idx, pos_comps * pos_csz) } {
                    let le = pos_arr.le;
                    v.pos[0] = read_scalar_scaled(raw, 0, pos_f.ty, pos_scale, le);
                    v.pos[1] = read_scalar_scaled(raw, pos_csz, pos_f.ty, pos_scale, le);
                    if pos_comps == 3 {
                        v.pos[2] = read_scalar_scaled(raw, 2 * pos_csz, pos_f.ty, pos_scale, le);
                    }
                }
            }
            _ => {}
        }

        // NRM / NBT
        if nrm_mode != GX_NONE {
            match nrm_mode {
                GX_DIRECT => {
                    let comps = if has_binrms { 9 } else { 3 };
                    let Some(raw) = r.take(comps * nrm_csz) else {
                        out.truncate(start_len);
                        return false;
                    };
                    v.nrm[0] = read_scalar_scaled(raw, 0, nrm_f.ty, nrm_scale, false);
                    v.nrm[1] = read_scalar_scaled(raw, nrm_csz, nrm_f.ty, nrm_scale, false);
                    v.nrm[2] = read_scalar_scaled(raw, 2 * nrm_csz, nrm_f.ty, nrm_scale, false);
                    if has_binrms {
                        v.binrm[0] = read_scalar_scaled(raw, 3 * nrm_csz, nrm_f.ty, nrm_scale, false);
                        v.binrm[1] = read_scalar_scaled(raw, 4 * nrm_csz, nrm_f.ty, nrm_scale, false);
                        v.binrm[2] = read_scalar_scaled(raw, 5 * nrm_csz, nrm_f.ty, nrm_scale, false);
                        v.tangent[0] = read_scalar_scaled(raw, 6 * nrm_csz, nrm_f.ty, nrm_scale, false);
                        v.tangent[1] = read_scalar_scaled(raw, 7 * nrm_csz, nrm_f.ty, nrm_scale, false);
                        v.tangent[2] = read_scalar_scaled(raw, 8 * nrm_csz, nrm_f.ty, nrm_scale, false);
                    }
                }
                GX_INDEX8 | GX_INDEX16 => {
                    let is_i8 = nrm_mode == GX_INDEX8;
                    let idx_n = if is_i8 {
                        match r.read_u8() {
                            Some(x) => x as usize,
                            None => {
                                out.truncate(start_len);
                                return false;
                            }
                        }
                    } else {
                        match r.read_u16() {
                            Some(x) => x as usize,
                            None => {
                                out.truncate(start_len);
                                return false;
                            }
                        }
                    };
                    let le = nrm_arr.le;
                    if nrm_nbt3 {
                        let idx_b = if is_i8 {
                            match r.read_u8() {
                                Some(x) => x as usize,
                                None => {
                                    out.truncate(start_len);
                                    return false;
                                }
                            }
                        } else {
                            match r.read_u16() {
                                Some(x) => x as usize,
                                None => {
                                    out.truncate(start_len);
                                    return false;
                                }
                            }
                        };
                        let idx_t = if is_i8 {
                            match r.read_u8() {
                                Some(x) => x as usize,
                                None => {
                                    out.truncate(start_len);
                                    return false;
                                }
                            }
                        } else {
                            match r.read_u16() {
                                Some(x) => x as usize,
                                None => {
                                    out.truncate(start_len);
                                    return false;
                                }
                            }
                        };
                        if let Some(raw) = unsafe { indexed_slice(nrm_arr, idx_n, 3 * nrm_csz) } {
                            v.nrm[0] = read_scalar_scaled(raw, 0, nrm_f.ty, nrm_scale, le);
                            v.nrm[1] = read_scalar_scaled(raw, nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.nrm[2] = read_scalar_scaled(raw, 2 * nrm_csz, nrm_f.ty, nrm_scale, le);
                        }
                        if let Some(raw) = unsafe { indexed_slice(nrm_arr, idx_b, 3 * nrm_csz) } {
                            v.binrm[0] = read_scalar_scaled(raw, 0, nrm_f.ty, nrm_scale, le);
                            v.binrm[1] = read_scalar_scaled(raw, nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.binrm[2] = read_scalar_scaled(raw, 2 * nrm_csz, nrm_f.ty, nrm_scale, le);
                        }
                        if let Some(raw) = unsafe { indexed_slice(nrm_arr, idx_t, 3 * nrm_csz) } {
                            v.tangent[0] = read_scalar_scaled(raw, 0, nrm_f.ty, nrm_scale, le);
                            v.tangent[1] = read_scalar_scaled(raw, nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.tangent[2] = read_scalar_scaled(raw, 2 * nrm_csz, nrm_f.ty, nrm_scale, le);
                        }
                    } else if has_binrms {
                        if let Some(raw) = unsafe { indexed_slice(nrm_arr, idx_n, 9 * nrm_csz) } {
                            v.nrm[0] = read_scalar_scaled(raw, 0, nrm_f.ty, nrm_scale, le);
                            v.nrm[1] = read_scalar_scaled(raw, nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.nrm[2] = read_scalar_scaled(raw, 2 * nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.binrm[0] = read_scalar_scaled(raw, 3 * nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.binrm[1] = read_scalar_scaled(raw, 4 * nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.binrm[2] = read_scalar_scaled(raw, 5 * nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.tangent[0] = read_scalar_scaled(raw, 6 * nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.tangent[1] = read_scalar_scaled(raw, 7 * nrm_csz, nrm_f.ty, nrm_scale, le);
                            v.tangent[2] = read_scalar_scaled(raw, 8 * nrm_csz, nrm_f.ty, nrm_scale, le);
                        }
                    } else if let Some(raw) = unsafe { indexed_slice(nrm_arr, idx_n, 3 * nrm_csz) } {
                        v.nrm[0] = read_scalar_scaled(raw, 0, nrm_f.ty, nrm_scale, le);
                        v.nrm[1] = read_scalar_scaled(raw, nrm_csz, nrm_f.ty, nrm_scale, le);
                        v.nrm[2] = read_scalar_scaled(raw, 2 * nrm_csz, nrm_f.ty, nrm_scale, le);
                    }
                }
                _ => {}
            }
        }

        // CLR0..1
        if clr_mask != 0 {
            for c in 0..2 {
                if (clr_mask & (1 << c)) == 0 {
                    continue;
                }
                let attr = GX_VA_CLR0 as usize + c;
                let mode = vcd[attr];
                let f = vat[attr];
                let sz = color_byte_size(f.ty);
                let rgba = match mode {
                    GX_DIRECT => {
                        let Some(raw) = r.take(sz) else {
                            out.truncate(start_len);
                            return false;
                        };
                        read_color(raw, 0, f.ty, false)
                    }
                    GX_INDEX8 | GX_INDEX16 => {
                        let idx = if mode == GX_INDEX8 {
                            match r.read_u8() {
                                Some(x) => x as usize,
                                None => {
                                    out.truncate(start_len);
                                    return false;
                                }
                            }
                        } else {
                            match r.read_u16() {
                                Some(x) => x as usize,
                                None => {
                                    out.truncate(start_len);
                                    return false;
                                }
                            }
                        };
                        let arr = &arrays[attr];
                        if let Some(raw) = unsafe { indexed_slice(arr, idx, sz) } {
                            read_color(raw, 0, f.ty, arr.le)
                        } else {
                            [1.0; 4]
                        }
                    }
                    _ => [1.0; 4],
                };
                if c == 0 {
                    v.clr0 = rgba;
                } else {
                    v.clr1 = rgba;
                }
            }
        }

        // TEX0..7
        if tex_mask != 0 {
            let mut m = tex_mask;
            while m != 0 {
                let t = m.trailing_zeros() as usize;
                m &= m - 1;
                let attr = GX_VA_TEX0 as usize + t;
                let mode = vcd[attr];
                let f = vat[attr];
                let comps = if f.cnt == GX_TEX_ST { 2 } else { 1 };
                let csz = comp_byte_size(f.ty);
                let scale = INV_POW2[(f.frac & 31) as usize];
                let (s, tt) = match mode {
                    GX_DIRECT => {
                        let Some(raw) = r.take(comps * csz) else {
                            out.truncate(start_len);
                            return false;
                        };
                        let s = read_scalar_scaled(raw, 0, f.ty, scale, false);
                        let tt = if comps == 2 {
                            read_scalar_scaled(raw, csz, f.ty, scale, false)
                        } else {
                            0.0
                        };
                        (s, tt)
                    }
                    GX_INDEX8 | GX_INDEX16 => {
                        let idx = if mode == GX_INDEX8 {
                            match r.read_u8() {
                                Some(x) => x as usize,
                                None => {
                                    out.truncate(start_len);
                                    return false;
                                }
                            }
                        } else {
                            match r.read_u16() {
                                Some(x) => x as usize,
                                None => {
                                    out.truncate(start_len);
                                    return false;
                                }
                            }
                        };
                        let arr = &arrays[attr];
                        if let Some(raw) = unsafe { indexed_slice(arr, idx, comps * csz) } {
                            let s = read_scalar_scaled(raw, 0, f.ty, scale, arr.le);
                            let tt = if comps == 2 {
                                read_scalar_scaled(raw, csz, f.ty, scale, arr.le)
                            } else {
                                0.0
                            };
                            (s, tt)
                        } else {
                            (0.0, 0.0)
                        }
                    }
                    _ => (0.0, 0.0),
                };
                match t {
                    0 => { v.uv01[0] = s; v.uv01[1] = tt; }
                    1 => { v.uv01[2] = s; v.uv01[3] = tt; }
                    2 => { v.uv23[0] = s; v.uv23[1] = tt; }
                    3 => { v.uv23[2] = s; v.uv23[3] = tt; }
                    4 => { v.uv45[0] = s; v.uv45[1] = tt; }
                    5 => { v.uv45[2] = s; v.uv45[3] = tt; }
                    6 => { v.uv67[0] = s; v.uv67[1] = tt; }
                    _ => { v.uv67[2] = s; v.uv67[3] = tt; }
                }
            }
        }

        out.push(v);
    }

    *offset += r.pos;
    true
}

/// Compute exact byte stride of one vertex in a display list or immediate stream.
pub fn stream_vertex_bytes(state: &GxState, vtx_fmt: u8) -> usize {
    let vat = &state.vat[(vtx_fmt as usize) & 7];
    let vcd = &state.vcd;
    let mut total = 0usize;

    for attr in GX_VA_PNMTXIDX..=GX_VA_TEX7MTXIDX {
        if vcd[attr as usize] == GX_DIRECT {
            total += 1;
        }
    }
    let pos_mode = vcd[GX_VA_POS as usize];
    total += match pos_mode {
        GX_DIRECT => attr_direct_bytes(GX_VA_POS, vat[GX_VA_POS as usize]),
        GX_INDEX8 => 1,
        GX_INDEX16 => 2,
        _ => 0,
    };
    let nrm_attr = if state.has_binrms { GX_VA_NBT } else { GX_VA_NRM };
    let nrm_mode = vcd[nrm_attr as usize];
    let nrm_fmt = vat[GX_VA_NRM as usize];
    total += match nrm_mode {
        GX_DIRECT => attr_direct_bytes(nrm_attr, nrm_fmt),
        GX_INDEX8 => {
            if state.has_binrms && nrm_fmt.cnt == GX_NRM_NBT3 {
                3
            } else {
                1
            }
        }
        GX_INDEX16 => {
            if state.has_binrms && nrm_fmt.cnt == GX_NRM_NBT3 {
                6
            } else {
                2
            }
        }
        _ => 0,
    };
    for attr in GX_VA_CLR0..=GX_VA_TEX7 {
        total += match vcd[attr as usize] {
            GX_DIRECT => attr_direct_bytes(attr, vat[attr as usize]),
            GX_INDEX8 => 1,
            GX_INDEX16 => 2,
            _ => 0,
        };
    }
    total
}

/// Parse and execute a GameCube GX display list (`GXCallDisplayList`).
///
/// In M1 (`decode_draws == false` when headless), skips vertex decode cleanly
/// while still validating command framing. In M2, `decode_draws == true` decodes
/// vertices and emits draw commands to the GPU queue.
pub unsafe fn call_display_list(state: &mut GxState, list: &[u8], decode_draws: bool) {
    state.dl_calls_this_frame += 1;
    let mut pos = 0usize;

    while pos < list.len() {
        let cmd = list[pos];
        pos += 1;
        match cmd {
            // NOP (32-byte alignment padding at end of display lists)
            0x00 => {}
            // Invalidate vertex cache
            0x48 => {}
            // Load CP register: u8 reg + u32 val
            0x08 => {
                if pos + 5 > list.len() {
                    break;
                }
                pos += 5;
            }
            // Load XF register(s): u16 count_minus_1 + u16 addr + (count)*4 bytes
            0x10 => {
                if pos + 4 > list.len() {
                    break;
                }
                let count = (u16::from_be_bytes([list[pos], list[pos + 1]]) as usize) + 1;
                pos += 4;
                let payload = count * 4;
                if pos + payload > list.len() {
                    break;
                }
                pos += payload;
            }
            // Load indexed A/B/C/D (pos/nrm/tex/light matrix load): u16 idx + u16 cmd
            0x20 | 0x28 | 0x30 | 0x38 => {
                if pos + 4 > list.len() {
                    break;
                }
                pos += 4;
            }
            // Load BP register: u32 (reg << 24 | val)
            0x61 => {
                if pos + 4 > list.len() {
                    break;
                }
                pos += 4;
            }
            // Draw primitive: upper 5 bits = prim type, lower 3 bits = vtx_fmt
            0x80..=0xBF => {
                if pos + 2 > list.len() {
                    break;
                }
                let prim = cmd & 0xF8;
                let vtx_fmt = cmd & 0x07;
                let nverts = u16::from_be_bytes([list[pos], list[pos + 1]]);
                pos += 2;
                state.draws_this_frame += 1;
                if decode_draws {
                    if !unsafe { decode_vertices(state, vtx_fmt, nverts, list, &mut pos) } {
                        break;
                    }
                    unsafe { crate::render::record_draw(state, prim, &state.decoded_scratch) };
                } else {
                    let stride = stream_vertex_bytes(state, vtx_fmt);
                    let skip = (nverts as usize).saturating_mul(stride);
                    if pos + skip > list.len() {
                        break;
                    }
                    pos += skip;
                }
            }
            _ => {
                // Unknown opcode — stop safely instead of reading past buffer.
                break;
            }
        }
    }
}

pub fn begin_immediate(state: &mut GxState, prim: u8, vtx_fmt: u8, nverts: u16) {
    state.in_begin = true;
    state.imm_prim = prim;
    state.imm_fmt = vtx_fmt;
    state.imm_nverts = nverts;
    state.imm_stream.clear();
}

pub fn end_immediate(state: &mut GxState, decode_draws: bool) {
    if !state.in_begin {
        return;
    }
    state.in_begin = false;
    state.draws_this_frame += 1;
    if decode_draws && !state.imm_stream.is_empty() {
        let stream = std::mem::take(&mut state.imm_stream);
        unsafe {
            crate::render::record_draw_stream(
                state,
                state.imm_prim,
                state.imm_fmt,
                state.imm_nverts,
                &stream,
            );
        }
        state.imm_stream = stream;
    }
    state.imm_stream.clear();
}

#[inline]
pub fn push_u8(state: &mut GxState, v: u8) {
    if state.in_begin {
        state.imm_stream.push(v);
    }
}

#[inline]
pub fn push_u16(state: &mut GxState, v: u16) {
    if state.in_begin {
        state.imm_stream.extend_from_slice(&v.to_be_bytes());
    }
}

#[inline]
pub fn push_u32(state: &mut GxState, v: u32) {
    if state.in_begin {
        state.imm_stream.extend_from_slice(&v.to_be_bytes());
    }
}

#[inline]
pub fn push_f32(state: &mut GxState, v: f32) {
    if state.in_begin {
        state.imm_stream.extend_from_slice(&v.to_be_bytes());
    }
}
