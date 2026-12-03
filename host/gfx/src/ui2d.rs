// SPDX-License-Identifier: GPL-3.0-or-later
//! Native-resolution 2D UI batcher (`ui2d`) backing `tgg/draw.h`.
//!
//! Renders shapes (with analytical anti-aliased SDF circles, rings, and rounded
//! rectangles), a single batched SIS font atlas (all 287 32x32 I4 glyphs packed
//! once with 1-px transparent gutters), GameCube textures, and direct RGBA8 mod
//! PNG images directly at swapchain resolution without touching GX state or
//! invalidating HSD's state cache.

use std::collections::HashMap;
use std::ffi::c_void;

use crate::gpu_ffi::{tgg_gpu_tex_create, tgg_gpu_tex_destroy, tgg_gpu_tex_upload, TggGpu};
use crate::render::{is_active, with_renderer};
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
const MODE_SDF_ROUNDED_RECT: f32 = 5.0;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Ui2dVertex {
    pub pos: [f32; 2],
    pub uv: [f32; 2],
    pub color: [u8; 4],
    pub border_color: [u8; 4],
    pub params: [f32; 4],
    pub extra: [f32; 2],
}

const _: () = assert!(std::mem::size_of::<Ui2dVertex>() == 48);
const _: () = assert!(std::mem::offset_of!(Ui2dVertex, pos) == 0);
const _: () = assert!(std::mem::offset_of!(Ui2dVertex, uv) == 8);
const _: () = assert!(std::mem::offset_of!(Ui2dVertex, color) == 16);
const _: () = assert!(std::mem::offset_of!(Ui2dVertex, border_color) == 20);
const _: () = assert!(std::mem::offset_of!(Ui2dVertex, params) == 24);
const _: () = assert!(std::mem::offset_of!(Ui2dVertex, extra) == 40);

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

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct TggUi2dGlyph {
    pub glyph_idx: i32,
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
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
    rgba8_textures: HashMap<(usize, u16, u16), u32>,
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
            rgba8_textures: HashMap::new(),
        }
    }

    pub fn reset_frame(&mut self) {
        self.verts.clear();
        self.ops.clear();
        self.clip_enabled = false;
        self.clip = [0.0; 4];
    }

    pub fn destroy(&mut self, gpu: *mut TggGpu) {
        if !gpu.is_null() {
            if self.font_atlas_tex_id != 0 {
                unsafe { tgg_gpu_tex_destroy(gpu, self.font_atlas_tex_id) };
            }
            for tex_id in self.rgba8_textures.values().copied() {
                if tex_id != 0 {
                    unsafe { tgg_gpu_tex_destroy(gpu, tex_id) };
                }
            }
        }
        self.font_atlas_tex_id = 0;
        self.font_atlas_src = 0;
        self.font_atlas_count = 0;
        self.rgba8_textures.clear();
    }

    pub fn set_bounds(&mut self, left: f32, right: f32) {
        self.left = left;
        self.right = right;
    }

    pub fn set_clip(&mut self, enabled: bool, x: f32, y: f32, w: f32, h: f32) {
        self.clip_enabled = enabled;
        self.clip = [x, y, w, h];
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
        let col = [r, g, b, a];
        let params = [MODE_SOLID, 0.0, 0.0, 0.0];
        self.verts.push(Ui2dVertex {
            pos: [x0, y0],
            uv: [0.0, 0.0],
            color: col,
            border_color: [0; 4],
            params,
            extra: [0.0; 2],
        });
        self.verts.push(Ui2dVertex {
            pos: [x1, y1],
            uv: [0.0, 0.0],
            color: col,
            border_color: [0; 4],
            params,
            extra: [0.0; 2],
        });
        self.verts.push(Ui2dVertex {
            pos: [x2, y2],
            uv: [0.0, 0.0],
            color: col,
            border_color: [0; 4],
            params,
            extra: [0.0; 2],
        });
        self.record_verts(0, first, 3);
    }

    /// Push a batch of solid colored triangles (`xy` has 6 floats per triangle).
    pub fn push_tris(&mut self, xy: &[f32], r: u8, g: u8, b: u8, a: u8) {
        let tri_count = xy.len() / 6;
        if tri_count == 0 {
            return;
        }
        let first = self.verts.len() as u32;
        let col = [r, g, b, a];
        let params = [MODE_SOLID, 0.0, 0.0, 0.0];
        self.verts.reserve(tri_count * 3);
        for tri in xy.chunks_exact(6) {
            self.verts.push(Ui2dVertex {
                pos: [tri[0], tri[1]],
                uv: [0.0, 0.0],
                color: col,
                border_color: [0; 4],
                params,
                extra: [0.0; 2],
            });
            self.verts.push(Ui2dVertex {
                pos: [tri[2], tri[3]],
                uv: [0.0, 0.0],
                color: col,
                border_color: [0; 4],
                params,
                extra: [0.0; 2],
            });
            self.verts.push(Ui2dVertex {
                pos: [tri[4], tri[5]],
                uv: [0.0, 0.0],
                color: col,
                border_color: [0; 4],
                params,
                extra: [0.0; 2],
            });
        }
        self.record_verts(0, first, (tri_count * 3) as u32);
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
        col: [u8; 4],
        border_col: [u8; 4],
        params: [f32; 4],
        extra: [f32; 2],
    ) {
        let first = self.verts.len() as u32;
        let v_tl = Ui2dVertex {
            pos: [x0, y0],
            uv: [u0, v0],
            color: col,
            border_color: border_col,
            params,
            extra,
        };
        let v_tr = Ui2dVertex {
            pos: [x1, y0],
            uv: [u1, v0],
            color: col,
            border_color: border_col,
            params,
            extra,
        };
        let v_br = Ui2dVertex {
            pos: [x1, y1],
            uv: [u1, v1],
            color: col,
            border_color: border_col,
            params,
            extra,
        };
        let v_bl = Ui2dVertex {
            pos: [x0, y1],
            uv: [u0, v1],
            color: col,
            border_color: border_col,
            params,
            extra,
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
        let col = [r, g, b, a];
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
            [0; 4],
            params,
            [0.0; 2],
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
        let col = [r, g, b, a];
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
            [0; 4],
            params,
            [0.0; 2],
        );
    }

    #[allow(clippy::too_many_arguments)]
    pub fn push_rounded_rect(
        &mut self,
        x: f32,
        y: f32,
        w: f32,
        h: f32,
        radius: f32,
        border_w: f32,
        fill_r: u8,
        fill_g: u8,
        fill_b: u8,
        fill_a: u8,
        border_r: u8,
        border_g: u8,
        border_b: u8,
        border_a: u8,
    ) {
        if !(w > 0.0 && h > 0.0) {
            return;
        }
        let bw = if border_w > 0.0 && border_a > 0 {
            border_w
        } else {
            0.0
        };
        if fill_a == 0 && bw == 0.0 {
            return;
        }
        let half_w = w * 0.5;
        let half_h = h * 0.5;
        let r = radius.clamp(0.0, half_w.min(half_h));
        let pad = 1.5f32;
        let params = [MODE_SDF_ROUNDED_RECT, half_w, half_h, r];
        self.push_quad(
            0,
            x - pad,
            y - pad,
            x + w + pad,
            y + h + pad,
            -(half_w + pad),
            -(half_h + pad),
            half_w + pad,
            half_h + pad,
            [fill_r, fill_g, fill_b, fill_a],
            [border_r, border_g, border_b, border_a],
            params,
            [bw, 0.0],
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
            let decoded = decode_level(
                &raw_all[g * 512..(g + 1) * 512],
                GLYPH_SIZE,
                GLYPH_SIZE,
                GX_TF_I4,
                None,
            );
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
        let single = TggUi2dGlyph {
            glyph_idx,
            x,
            y,
            w,
            h,
        };
        unsafe {
            self.push_glyphs(gpu, &[single], atlas_base, glyph_count, r, g, b, a);
        }
    }

    #[allow(clippy::too_many_arguments)]
    pub unsafe fn push_glyphs(
        &mut self,
        gpu: *mut TggGpu,
        glyphs: &[TggUi2dGlyph],
        atlas_base: *const c_void,
        glyph_count: i32,
        r: u8,
        g: u8,
        b: u8,
        a: u8,
    ) {
        if glyphs.is_empty() || glyph_count <= 0 {
            return;
        }
        let count = (glyph_count as usize).min(ATLAS_COLS * ATLAS_ROWS);
        let tex_id = unsafe { self.ensure_font_atlas(gpu, atlas_base, count) };
        if tex_id == 0 {
            return;
        }
        let col = [r, g, b, a];
        let params = [MODE_GLYPH, 0.0, 0.0, 0.0];
        let first = self.verts.len() as u32;
        self.verts.reserve(glyphs.len() * 6);
        let mut emitted = 0u32;
        for gl in glyphs {
            if gl.glyph_idx < 0 {
                continue;
            }
            let gidx = gl.glyph_idx as usize;
            if gidx >= count {
                continue;
            }
            let c = gidx % ATLAS_COLS;
            let row = gidx / ATLAS_COLS;
            let px0 = (c * CELL_STRIDE + CELL_PAD) as f32;
            let py0 = (row * CELL_STRIDE + CELL_PAD) as f32;
            let u0 = px0 / (ATLAS_W as f32);
            let v0 = py0 / (ATLAS_H as f32);
            let u1 = (px0 + GLYPH_SIZE as f32) / (ATLAS_W as f32);
            let v1 = (py0 + GLYPH_SIZE as f32) / (ATLAS_H as f32);
            let x0 = gl.x;
            let y0 = gl.y;
            let x1 = gl.x + gl.w;
            let y1 = gl.y + gl.h;
            let v_tl = Ui2dVertex {
                pos: [x0, y0],
                uv: [u0, v0],
                color: col,
                border_color: [0; 4],
                params,
                extra: [0.0; 2],
            };
            let v_tr = Ui2dVertex {
                pos: [x1, y0],
                uv: [u1, v0],
                color: col,
                border_color: [0; 4],
                params,
                extra: [0.0; 2],
            };
            let v_br = Ui2dVertex {
                pos: [x1, y1],
                uv: [u1, v1],
                color: col,
                border_color: [0; 4],
                params,
                extra: [0.0; 2],
            };
            let v_bl = Ui2dVertex {
                pos: [x0, y1],
                uv: [u0, v1],
                color: col,
                border_color: [0; 4],
                params,
                extra: [0.0; 2],
            };
            self.verts.push(v_tl);
            self.verts.push(v_tr);
            self.verts.push(v_br);
            self.verts.push(v_tl);
            self.verts.push(v_br);
            self.verts.push(v_bl);
            emitted += 6;
        }
        self.record_verts(tex_id, first, emitted);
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
        let col = [r, g, b, a];
        let params = [MODE_IMAGE, 0.0, 0.0, 0.0];
        self.push_quad(
            tex_id,
            x,
            y,
            x + w,
            y + h,
            0.0,
            0.0,
            1.0,
            1.0,
            col,
            [0; 4],
            params,
            [0.0; 2],
        );
    }

    /// Direct linear RGBA8 image upload & draw (skips GameCube 4x4 tiling round-trip).
    #[allow(clippy::too_many_arguments)]
    pub unsafe fn push_rgba8_tex(
        &mut self,
        gpu: *mut TggGpu,
        rgba8: *const u8,
        tex_w: u16,
        tex_h: u16,
        x: f32,
        y: f32,
        w: f32,
        h: f32,
        r: u8,
        g: u8,
        b: u8,
        a: u8,
    ) {
        if gpu.is_null() || rgba8.is_null() || tex_w == 0 || tex_h == 0 {
            return;
        }
        let key = (rgba8 as usize, tex_w, tex_h);
        let tex_id = if let Some(&id) = self.rgba8_textures.get(&key) {
            id
        } else {
            let id = unsafe { tgg_gpu_tex_create(gpu, tex_w as u32, tex_h as u32, 1, false) };
            if id == 0 {
                return;
            }
            unsafe {
                tgg_gpu_tex_upload(gpu, id, 0, tex_w as u32, tex_h as u32, rgba8);
            }
            self.rgba8_textures.insert(key, id);
            id
        };
        let col = [r, g, b, a];
        let params = [MODE_IMAGE, 0.0, 0.0, 0.0];
        self.push_quad(
            tex_id,
            x,
            y,
            x + w,
            y + h,
            0.0,
            0.0,
            1.0,
            1.0,
            col,
            [0; 4],
            params,
            [0.0; 2],
        );
    }
}

// ---------------------------------------------------------------------------
// Native-res 2D UI C FFI (called by host/draw.c and conformance_main.c)
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_bounds(out_left: *mut f32, out_right: *mut f32) {
    let (left, right) = with_renderer(|r| {
        r.as_ref()
            .map(|ren| ren.compute_ui2d_bounds())
            .unwrap_or((0.0, 640.0))
    });
    if !out_left.is_null() {
        unsafe { *out_left = left };
    }
    if !out_right.is_null() {
        unsafe { *out_right = right };
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_begin(out_left: *mut f32, out_right: *mut f32) {
    let (left, right) = with_renderer(|r| {
        if let Some(ren) = r.as_mut() {
            let b = ren.compute_ui2d_bounds();
            ren.ui2d.reset_frame();
            ren.ui2d.set_bounds(b.0, b.1);
            b
        } else {
            (0.0, 640.0)
        }
    });
    if !out_left.is_null() {
        unsafe { *out_left = left };
    }
    if !out_right.is_null() {
        unsafe { *out_right = right };
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_end() {
    with_renderer(|r| {
        if let Some(ren) = r.as_mut() {
            ren.ui2d.set_clip(false, 0.0, 0.0, 0.0, 0.0);
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_clip(enabled: bool, x: f32, y: f32, w: f32, h: f32) {
    if !is_active() {
        return;
    }
    with_renderer(|r| {
        if let Some(ren) = r.as_mut() {
            ren.ui2d.set_clip(enabled, x, y, w, h);
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_tri(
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
    if !is_active() {
        return;
    }
    with_renderer(|ren| {
        if let Some(ren) = ren.as_mut() {
            ren.ui2d.push_tri(x0, y0, x1, y1, x2, y2, r, g, b, a);
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_tris(
    xy: *const f32,
    tri_count: u32,
    r: u8,
    g: u8,
    b: u8,
    a: u8,
) {
    if !is_active() || xy.is_null() || tri_count == 0 {
        return;
    }
    let Some(n_floats) = (tri_count as usize).checked_mul(6) else {
        return;
    };
    let slice = unsafe { std::slice::from_raw_parts(xy, n_floats) };
    with_renderer(|ren| {
        if let Some(ren) = ren.as_mut() {
            ren.ui2d.push_tris(slice, r, g, b, a);
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_circle(
    cx: f32,
    cy: f32,
    radius: f32,
    r: u8,
    g: u8,
    b: u8,
    a: u8,
) {
    if !is_active() {
        return;
    }
    with_renderer(|ren| {
        if let Some(ren) = ren.as_mut() {
            ren.ui2d.push_circle(cx, cy, radius, r, g, b, a);
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_circle_outline(
    cx: f32,
    cy: f32,
    radius: f32,
    width: f32,
    r: u8,
    g: u8,
    b: u8,
    a: u8,
) {
    if !is_active() {
        return;
    }
    with_renderer(|ren| {
        if let Some(ren) = ren.as_mut() {
            ren.ui2d.push_circle_outline(cx, cy, radius, width, r, g, b, a);
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_rounded_rect(
    x: f32,
    y: f32,
    w: f32,
    h: f32,
    radius: f32,
    border_w: f32,
    fill_r: u8,
    fill_g: u8,
    fill_b: u8,
    fill_a: u8,
    border_r: u8,
    border_g: u8,
    border_b: u8,
    border_a: u8,
) {
    if !is_active() {
        return;
    }
    with_renderer(|ren| {
        if let Some(ren) = ren.as_mut() {
            ren.ui2d.push_rounded_rect(
                x, y, w, h, radius, border_w, fill_r, fill_g, fill_b, fill_a, border_r, border_g,
                border_b, border_a,
            );
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_glyph(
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
    if !is_active() {
        return;
    }
    with_renderer(|ren| {
        if let Some(ren) = ren.as_mut() {
            let gpu = ren.gpu;
            unsafe {
                ren.ui2d
                    .push_glyph(gpu, glyph_idx, atlas_base, glyph_count, x, y, w, h, r, g, b, a);
            }
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_glyphs(
    glyphs: *const TggUi2dGlyph,
    count: u32,
    atlas_base: *const c_void,
    glyph_count: i32,
    r: u8,
    g: u8,
    b: u8,
    a: u8,
) {
    if !is_active() || glyphs.is_null() || count == 0 {
        return;
    }
    let slice = unsafe { std::slice::from_raw_parts(glyphs, count as usize) };
    with_renderer(|ren| {
        if let Some(ren) = ren.as_mut() {
            let gpu = ren.gpu;
            unsafe {
                ren.ui2d
                    .push_glyphs(gpu, slice, atlas_base, glyph_count, r, g, b, a);
            }
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_image(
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
    if !is_active() {
        return;
    }
    let epoch = crate::gx_api::current_tex_invalidate_epoch();
    with_renderer(|ren| {
        if let Some(ren) = ren.as_mut() {
            let gpu = ren.gpu;
            let frame = ren.submit_index;
            unsafe {
                ren.ui2d.push_image(
                    gpu,
                    &mut ren.tex_cache,
                    epoch,
                    frame,
                    data,
                    tex_w,
                    tex_h,
                    gx_fmt,
                    tlut_data,
                    tlut_fmt,
                    tlut_entries,
                    x,
                    y,
                    w,
                    h,
                    r,
                    g,
                    b,
                    a,
                );
            }
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_rgba8_tex(
    rgba8: *const u8,
    tex_w: u16,
    tex_h: u16,
    x: f32,
    y: f32,
    w: f32,
    h: f32,
    r: u8,
    g: u8,
    b: u8,
    a: u8,
) {
    if !is_active() {
        return;
    }
    with_renderer(|ren| {
        if let Some(ren) = ren.as_mut() {
            let gpu = ren.gpu;
            unsafe {
                ren.ui2d
                    .push_rgba8_tex(gpu, rgba8, tex_w, tex_h, x, y, w, h, r, g, b, a);
            }
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rounded_rect_emits_single_sdf_quad() {
        let mut batch = Ui2dBatch::new();
        batch.push_rounded_rect(
            10.0, 20.0, 100.0, 40.0, 8.0, 1.5, 12, 17, 42, 218, 106, 134, 226, 105,
        );
        assert_eq!(batch.verts.len(), 6);
        assert_eq!(batch.ops.len(), 1);
        assert_eq!(batch.ops[0].vert_count, 6);
        assert_eq!(batch.ops[0].tex_id, 0);
        let v = batch.verts[0];
        assert_eq!(v.params[0], MODE_SDF_ROUNDED_RECT);
        assert_eq!(v.params[1], 50.0);
        assert_eq!(v.params[2], 20.0);
        assert_eq!(v.params[3], 8.0);
        assert_eq!(v.extra[0], 1.5);
        assert_eq!(v.color, [12, 17, 42, 218]);
        assert_eq!(v.border_color, [106, 134, 226, 105]);
    }

    #[test]
    fn rounded_rect_clamps_radius_and_skips_invisible() {
        let mut batch = Ui2dBatch::new();
        // Completely transparent fill + border -> no verts
        batch.push_rounded_rect(0.0, 0.0, 50.0, 20.0, 5.0, 0.0, 0, 0, 0, 0, 0, 0, 0, 0);
        assert!(batch.verts.is_empty());

        // Oversized radius clamps to min(w, h) * 0.5
        batch.push_rounded_rect(0.0, 0.0, 50.0, 20.0, 99.0, 0.0, 255, 0, 0, 255, 0, 0, 0, 0);
        assert_eq!(batch.verts.len(), 6);
        assert_eq!(batch.verts[0].params[3], 10.0);
        assert_eq!(batch.verts[0].extra[0], 0.0);
    }

    #[test]
    fn batched_tris_coalesce_into_single_op() {
        let mut batch = Ui2dBatch::new();
        let xy = [
            0.0, 0.0, 10.0, 0.0, 10.0, 10.0, 0.0, 0.0, 10.0, 10.0, 0.0, 10.0,
        ];
        batch.push_tris(&xy, 200, 100, 50, 255);
        assert_eq!(batch.verts.len(), 6);
        assert_eq!(batch.ops.len(), 1);
        assert_eq!(batch.ops[0].first_vert, 0);
        assert_eq!(batch.ops[0].vert_count, 6);
        assert_eq!(batch.verts[0].color, [200, 100, 50, 255]);
    }
}
