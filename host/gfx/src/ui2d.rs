// SPDX-License-Identifier: GPL-3.0-or-later
//! Native-resolution 2D UI batcher (`ui2d`) backing `tgg/draw.h`.
//!
//! Renders shapes (with analytical anti-aliased SDF circles/rings), a single
//! batched SIS font atlas (all 287 32x32 I4 glyphs packed once with 1-px
//! transparent gutters), and GameCube/PNG images directly at swapchain
//! resolution without touching GX state or invalidating HSD's state cache.

use std::ffi::c_void;

use crate::gpu_ffi::{tgg_gpu_tex_create, tgg_gpu_tex_destroy, tgg_gpu_tex_upload, TggGpu};
use crate::tex::{decode_level, TexCache};
use crate::types::{TexObjRepr, TlutObjRepr, GX_TF_I4};

const ATLAS_COLS: usize = 16;
const ATLAS_ROWS: usize = 18; // 16 * 18 = 288 >= 287 SIS glyphs
const GLYPH_SIZE: usize = 32;
const CELL_PAD: usize = 1;
const CELL_STRIDE: usize = GLYPH_SIZE + 2 * CELL_PAD; // 34
const ATLAS_W: usize = ATLAS_COLS * CELL_STRIDE; // 544
const ATLAS_H: usize = ATLAS_ROWS * CELL_STRIDE; // 612

const MODE_SOLID: f32 = 0.0;
const MODE_IMAGE: f32 = 1.0;
const MODE_GLYPH: f32 = 2.0;
const MODE_SDF_CIRCLE: f32 = 3.0;
const MODE_SDF_RING: f32 = 4.0;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Ui2dVertex {
    pub pos: [f32; 2],
    pub uv: [f32; 2],
    pub color: [f32; 4],
    pub params: [f32; 4],
}

const _: () = assert!(std::mem::size_of::<Ui2dVertex>() == 48);

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct TggUi2dOp {
    pub first_vert: u32,
    pub vert_count: u32,
    pub tex_id: u32,
    pub clip_enabled: u32,
    pub clip_x: f32,
    pub clip_y: f32,
    pub clip_w: f32,
    pub clip_h: f32,
}

pub struct Ui2dBatch {
    pub verts: Vec<Ui2dVertex>,
    pub ops: Vec<TggUi2dOp>,
    pub left: f32,
    pub right: f32,
    clip_enabled: bool,
    clip: [f32; 4],
    font_atlas_tex_id: u32,
    font_atlas_src: usize,
    font_atlas_count: usize,
}

impl Ui2dBatch {
    pub fn new() -> Self {
        Self {
            verts: Vec::with_capacity(4096),
            ops: Vec::with_capacity(64),
            left: 0.0,
            right: 640.0,
            clip_enabled: false,
            clip: [0.0; 4],
            font_atlas_tex_id: 0,
            font_atlas_src: 0,
            font_atlas_count: 0,
        }
    }

    pub fn reset_frame(&mut self) {
        self.verts.clear();
        self.ops.clear();
        self.clip_enabled = false;
        self.clip = [0.0; 4];
    }

    pub fn destroy(&mut self, gpu: *mut TggGpu) {
        if self.font_atlas_tex_id != 0 && !gpu.is_null() {
            unsafe { tgg_gpu_tex_destroy(gpu, self.font_atlas_tex_id) };
        }
        self.font_atlas_tex_id = 0;
        self.font_atlas_src = 0;
        self.font_atlas_count = 0;
    }

    pub fn set_bounds(&mut self, left: f32, right: f32) {
        self.left = left;
        self.right = right;
    }

    pub fn set_clip(&mut self, enabled: bool, x: f32, y: f32, w: f32, h: f32) {
        self.clip_enabled = enabled;
        self.clip = [x, y, w, h];
    }

    #[inline]
    fn color_f(r: u8, g: u8, b: u8, a: u8) -> [f32; 4] {
        [
            r as f32 / 255.0,
            g as f32 / 255.0,
            b as f32 / 255.0,
            a as f32 / 255.0,
        ]
    }

    fn record_verts(&mut self, tex_id: u32, first_vert: u32, count: u32) {
        if count == 0 {
            return;
        }
        let ce = if self.clip_enabled { 1u32 } else { 0u32 };
        if let Some(last) = self.ops.last_mut() {
            if last.tex_id == tex_id
                && last.clip_enabled == ce
                && (ce == 0
                    || (last.clip_x == self.clip[0]
                        && last.clip_y == self.clip[1]
                        && last.clip_w == self.clip[2]
                        && last.clip_h == self.clip[3]))
                && last.first_vert + last.vert_count == first_vert
            {
                last.vert_count += count;
                return;
            }
        }
        self.ops.push(TggUi2dOp {
            first_vert,
            vert_count: count,
            tex_id,
            clip_enabled: ce,
            clip_x: self.clip[0],
            clip_y: self.clip[1],
            clip_w: self.clip[2],
            clip_h: self.clip[3],
        });
    }

    #[allow(clippy::too_many_arguments)]
    pub fn push_tri(
        &mut self,
        x0: f32,
        y0: f32,
        x1: f32,
        y1: f32,
        x2: f32,
        y2: f32,
        r: u8,
        g: u8,
        b: u8,
        a: u8,
    ) {
        let first = self.verts.len() as u32;
        let col = Self::color_f(r, g, b, a);
        let params = [MODE_SOLID, 0.0, 0.0, 0.0];
        self.verts.push(Ui2dVertex {
            pos: [x0, y0],
            uv: [0.0, 0.0],
            color: col,
            params,
        });
        self.verts.push(Ui2dVertex {
            pos: [x1, y1],
            uv: [0.0, 0.0],
            color: col,
            params,
        });
        self.verts.push(Ui2dVertex {
            pos: [x2, y2],
            uv: [0.0, 0.0],
            color: col,
            params,
        });
        self.record_verts(0, first, 3);
    }

    #[allow(clippy::too_many_arguments)]
    fn push_quad(
        &mut self,
        tex_id: u32,
        x0: f32,
        y0: f32,
        x1: f32,
        y1: f32,
        u0: f32,
        v0: f32,
        u1: f32,
        v1: f32,
        col: [f32; 4],
        params: [f32; 4],
    ) {
        let first = self.verts.len() as u32;
        let v_tl = Ui2dVertex {
            pos: [x0, y0],
            uv: [u0, v0],
            color: col,
            params,
        };
        let v_tr = Ui2dVertex {
            pos: [x1, y0],
            uv: [u1, v0],
            color: col,
            params,
        };
        let v_br = Ui2dVertex {
            pos: [x1, y1],
            uv: [u1, v1],
            color: col,
            params,
        };
        let v_bl = Ui2dVertex {
            pos: [x0, y1],
            uv: [u0, v1],
            color: col,
            params,
        };
        self.verts.push(v_tl);
        self.verts.push(v_tr);
        self.verts.push(v_br);
        self.verts.push(v_tl);
        self.verts.push(v_br);
        self.verts.push(v_bl);
        self.record_verts(tex_id, first, 6);
    }

    pub fn push_circle(
        &mut self,
        cx: f32,
        cy: f32,
        radius: f32,
        r: u8,
        g: u8,
        b: u8,
        a: u8,
    ) {
        if !(radius > 0.0) {
            return;
        }
        // Pad quad slightly past radius for smooth analytical SDF anti-aliasing
        let pad = 1.5f32;
        let half = radius + pad;
        let r_norm = radius / half;
        let col = Self::color_f(r, g, b, a);
        let params = [MODE_SDF_CIRCLE, r_norm, 0.0, 0.0];
        self.push_quad(
            0,
            cx - half,
            cy - half,
            cx + half,
            cy + half,
            -1.0,
            -1.0,
            1.0,
            1.0,
            col,
            params,
        );
    }

    #[allow(clippy::too_many_arguments)]
    pub fn push_circle_outline(
        &mut self,
        cx: f32,
        cy: f32,
        radius: f32,
        width: f32,
        r: u8,
        g: u8,
        b: u8,
        a: u8,
    ) {
        if !(radius > 0.0 && width > 0.0) {
            return;
        }
        let r_out = radius + width * 0.5;
        let r_in = (radius - width * 0.5).max(0.0);
        let pad = 1.5f32;
        let half = r_out + pad;
        let col = Self::color_f(r, g, b, a);
        let params = [MODE_SDF_RING, r_in / half, r_out / half, 0.0];
        self.push_quad(
            0,
            cx - half,
            cy - half,
            cx + half,
            cy + half,
            -1.0,
            -1.0,
            1.0,
            1.0,
            col,
            params,
        );
    }

    /// Lazily build and upload the 287-glyph SIS font atlas once (544x612 RGBA8).
    unsafe fn ensure_font_atlas(
        &mut self,
        gpu: *mut TggGpu,
        atlas_base: *const c_void,
        glyph_count: usize,
    ) -> u32 {
        if gpu.is_null() || atlas_base.is_null() || glyph_count == 0 {
            return 0;
        }
        let src_addr = atlas_base as usize;
        let count = glyph_count.min(ATLAS_COLS * ATLAS_ROWS);
        if self.font_atlas_tex_id != 0
            && self.font_atlas_src == src_addr
            && self.font_atlas_count == count
        {
            return self.font_atlas_tex_id;
        }
        if self.font_atlas_tex_id != 0 {
            unsafe { tgg_gpu_tex_destroy(gpu, self.font_atlas_tex_id) };
            self.font_atlas_tex_id = 0;
        }

        // Pack each 32x32 I4 glyph into a 34x34 cell with 1-px transparent gutter.
        let mut rgba = vec![0u8; ATLAS_W * ATLAS_H * 4];
        let raw_all = unsafe { std::slice::from_raw_parts(atlas_base.cast::<u8>(), count * 512) };
        for g in 0..count {
            let decoded = decode_level(&raw_all[g * 512..(g + 1) * 512], GLYPH_SIZE, GLYPH_SIZE, GX_TF_I4, None);
            let col = g % ATLAS_COLS;
            let row = g / ATLAS_COLS;
            let ox = col * CELL_STRIDE + CELL_PAD;
            let oy = row * CELL_STRIDE + CELL_PAD;
            for y in 0..GLYPH_SIZE {
                let dst_off = ((oy + y) * ATLAS_W + ox) * 4;
                let src_off = y * GLYPH_SIZE * 4;
                rgba[dst_off..dst_off + GLYPH_SIZE * 4]
                    .copy_from_slice(&decoded[src_off..src_off + GLYPH_SIZE * 4]);
            }
        }

        let tex_id = unsafe { tgg_gpu_tex_create(gpu, ATLAS_W as u32, ATLAS_H as u32, 1, false) };
        if tex_id != 0 {
            unsafe {
                tgg_gpu_tex_upload(
                    gpu,
                    tex_id,
                    0,
                    ATLAS_W as u32,
                    ATLAS_H as u32,
                    rgba.as_ptr(),
                );
            }
            self.font_atlas_tex_id = tex_id;
            self.font_atlas_src = src_addr;
            self.font_atlas_count = count;
        }
        tex_id
    }

    #[allow(clippy::too_many_arguments)]
    pub unsafe fn push_glyph(
        &mut self,
        gpu: *mut TggGpu,
        glyph_idx: i32,
        atlas_base: *const c_void,
        glyph_count: i32,
        x: f32,
        y: f32,
        w: f32,
        h: f32,
        r: u8,
        g: u8,
        b: u8,
        a: u8,
    ) {
        if glyph_idx < 0 || glyph_count <= 0 {
            return;
        }
        let gidx = glyph_idx as usize;
        let count = (glyph_count as usize).min(ATLAS_COLS * ATLAS_ROWS);
        if gidx >= count {
            return;
        }
        let tex_id = unsafe { self.ensure_font_atlas(gpu, atlas_base, count) };
        if tex_id == 0 {
            return;
        }
        let col = gidx % ATLAS_COLS;
        let row = gidx / ATLAS_COLS;
        let px0 = (col * CELL_STRIDE + CELL_PAD) as f32;
        let py0 = (row * CELL_STRIDE + CELL_PAD) as f32;
        let u0 = px0 / (ATLAS_W as f32);
        let v0 = py0 / (ATLAS_H as f32);
        let u1 = (px0 + GLYPH_SIZE as f32) / (ATLAS_W as f32);
        let v1 = (py0 + GLYPH_SIZE as f32) / (ATLAS_H as f32);

        let col_f = Self::color_f(r, g, b, a);
        let params = [MODE_GLYPH, 0.0, 0.0, 0.0];
        self.push_quad(tex_id, x, y, x + w, y + h, u0, v0, u1, v1, col_f, params);
    }

    #[allow(clippy::too_many_arguments)]
    pub unsafe fn push_image(
        &mut self,
        gpu: *mut TggGpu,
        tex_cache: &mut TexCache,
        epoch: u64,
        frame_idx: u64,
        data: *const c_void,
        tex_w: u16,
        tex_h: u16,
        gx_fmt: u32,
        tlut_data: *const c_void,
        tlut_fmt: u32,
        tlut_entries: u16,
        x: f32,
        y: f32,
        w: f32,
        h: f32,
        r: u8,
        g: u8,
        b: u8,
        a: u8,
    ) {
        if gpu.is_null() || data.is_null() || tex_w == 0 || tex_h == 0 {
            return;
        }
        let tex = TexObjRepr {
            data,
            width: tex_w,
            height: tex_h,
            format: gx_fmt,
            wrap_s: 0,
            wrap_t: 0,
            mipmap: 0,
            min_filt: 1,
            mag_filt: 1,
            bias_clamp: 0,
            do_edge_lod: 0,
            max_aniso: 0,
            min_lod: 0.0,
            max_lod: 0.0,
            lod_bias: 0.0,
            tlut: 0,
            version: 0,
            user_data: std::ptr::null_mut(),
        };
        let mut tluts: [Option<TlutObjRepr>; 20] = [None; 20];
        if !tlut_data.is_null() && tlut_entries > 0 {
            tluts[0] = Some(TlutObjRepr {
                data: tlut_data,
                format: tlut_fmt,
                num_entries: tlut_entries,
                _pad: 0,
                version: 0,
            });
        }
        let tex_id = unsafe { tex_cache.resolve(gpu, &tex, &tluts, epoch, frame_idx) };
        if tex_id == 0 {
            return;
        }
        let col_f = Self::color_f(r, g, b, a);
        let params = [MODE_IMAGE, 0.0, 0.0, 0.0];
        self.push_quad(tex_id, x, y, x + w, y + h, 0.0, 0.0, 1.0, 1.0, col_f, params);
    }
}
