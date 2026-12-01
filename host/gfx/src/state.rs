// SPDX-License-Identifier: GPL-3.0-or-later
//! Complete GameCube GX state machine for `tgg-melee`.

use std::ffi::c_void;

use crate::types::*;

#[derive(Clone, Copy, Debug, Default)]
pub struct VtxAttrFmt {
    pub cnt: u32,
    pub ty: u32,
    pub frac: u8,
}

#[derive(Clone, Copy, Debug)]
pub struct VtxArray {
    pub data: *const u8,
    pub size: u32,
    pub stride: u8,
    pub le: bool,
}

impl Default for VtxArray {
    fn default() -> Self {
        Self {
            data: std::ptr::null(),
            size: 0,
            stride: 0,
            le: false,
        }
    }
}

unsafe impl Send for VtxArray {}

#[derive(Clone, Copy, Debug, Default)]
pub struct ChanCtrl {
    pub enable: bool,
    pub amb_src: u32,
    pub mat_src: u32,
    pub light_mask: u32,
    pub diff_fn: u32,
    pub attn_fn: u32,
}

#[derive(Clone, Copy, Debug)]
pub struct TexCoordGen {
    pub func: u32,
    pub src_param: u32,
    pub mtx: u32,
    pub normalize: bool,
    pub post_mtx: u32,
}

impl Default for TexCoordGen {
    fn default() -> Self {
        Self {
            func: 1, // GX_TG_MTX2x4
            src_param: 4, // GX_TG_TEX0
            mtx: GX_IDENTITY,
            normalize: false,
            post_mtx: GX_PTIDENTITY,
        }
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub struct TexCoordScale {
    pub manual: bool,
    pub ss: u16,
    pub ts: u16,
}

#[derive(Clone, Copy, Debug)]
pub struct TevStage {
    pub color_in: [u32; 4],
    pub alpha_in: [u32; 4],
    pub color_op: u32,
    pub color_bias: u32,
    pub color_scale: u32,
    pub color_clamp: bool,
    pub color_out_reg: u32,
    pub alpha_op: u32,
    pub alpha_bias: u32,
    pub alpha_scale: u32,
    pub alpha_clamp: bool,
    pub alpha_out_reg: u32,
    pub tex_coord: u32,
    pub tex_map: u32,
    pub channel: u32,
    pub kcolor_sel: u32,
    pub kalpha_sel: u32,
    pub ras_swap: u32,
    pub tex_swap: u32,
    // Indirect stage config for this TEV stage
    pub ind_stage: u32,
    pub ind_format: u32,
    pub ind_bias: u32,
    pub ind_mtx: u32,
    pub ind_wrap_s: u32,
    pub ind_wrap_t: u32,
    pub ind_add_prev: bool,
    pub ind_lod: bool,
    pub ind_alpha_sel: u32,
}

impl Default for TevStage {
    fn default() -> Self {
        Self {
            color_in: [GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC],
            alpha_in: [GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA],
            color_op: GX_TEV_ADD,
            color_bias: GX_TB_ZERO,
            color_scale: GX_CS_SCALE_1,
            color_clamp: true,
            color_out_reg: GX_TEVPREV,
            alpha_op: GX_TEV_ADD,
            alpha_bias: GX_TB_ZERO,
            alpha_scale: GX_CS_SCALE_1,
            alpha_clamp: true,
            alpha_out_reg: GX_TEVPREV,
            tex_coord: 0xFF, // GX_TEXCOORD_NULL
            tex_map: 0xFF,   // GX_TEXMAP_NULL
            channel: 0xFF,   // GX_COLOR_NULL
            kcolor_sel: 0,
            kalpha_sel: 0,
            ras_swap: 0,
            tex_swap: 0,
            ind_stage: 0,
            ind_format: 0,
            ind_bias: 0,
            ind_mtx: 0,
            ind_wrap_s: 0,
            ind_wrap_t: 0,
            ind_add_prev: false,
            ind_lod: false,
            ind_alpha_sel: 0,
        }
    }
}

#[derive(Clone, Copy, Debug)]
pub struct IndTexOrder {
    pub tex_coord: u32,
    pub tex_map: u32,
}

impl Default for IndTexOrder {
    fn default() -> Self {
        Self {
            tex_coord: 0xFF,
            tex_map: 0xFF,
        }
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub struct IndTexScale {
    pub scale_s: u32,
    pub scale_t: u32,
}

#[derive(Clone, Copy, Debug, Default)]
pub struct IndTexMtx {
    pub offset: [[f32; 3]; 2],
    pub scale_exp: i8,
}

#[derive(Clone, Copy, Debug)]
pub struct AlphaCompare {
    pub comp0: u32,
    pub ref0: u8,
    pub op: u32,
    pub comp1: u32,
    pub ref1: u8,
}

impl Default for AlphaCompare {
    fn default() -> Self {
        Self {
            comp0: 7, // GX_ALWAYS
            ref0: 0,
            op: 0, // GX_AOP_AND
            comp1: 7,
            ref1: 0,
        }
    }
}

#[derive(Clone, Copy, Debug)]
pub struct BlendMode {
    pub ty: u32,
    pub src_factor: u32,
    pub dst_factor: u32,
    pub logic_op: u32,
}

impl Default for BlendMode {
    fn default() -> Self {
        Self {
            ty: 0, // GX_BM_NONE
            src_factor: 1,
            dst_factor: 0,
            logic_op: 3, // GX_LO_COPY
        }
    }
}

#[derive(Clone, Copy, Debug)]
pub struct ZMode {
    pub compare_enable: bool,
    pub func: u32,
    pub update_enable: bool,
}

impl Default for ZMode {
    fn default() -> Self {
        Self {
            compare_enable: true,
            func: 3, // GX_LEQUAL
            update_enable: true,
        }
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub struct FogState {
    pub ty: u32,
    pub start_z: f32,
    pub end_z: f32,
    pub near_z: f32,
    pub far_z: f32,
    pub color: GXColor,
    pub adj_enable: bool,
    pub adj_center: u16,
    pub adj_table: GXFogAdjTable,
}

#[derive(Clone, Copy, Debug, Default)]
pub struct RectU16 {
    pub left: u16,
    pub top: u16,
    pub wd: u16,
    pub ht: u16,
}

#[derive(Clone, Copy, Debug, Default)]
pub struct RectU32 {
    pub left: u32,
    pub top: u32,
    pub wd: u32,
    pub ht: u32,
}

/// Decoded vertex produced by `vtx.rs` from either immediate-mode calls or
/// display lists. Ready for M2 GPU upload without changing layout.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct DecodedVertex {
    pub pos: [f32; 3],
    pub nrm: [f32; 3],
    pub binrm: [f32; 3],
    pub tangent: [f32; 3],
    pub clr: [[f32; 4]; 2],
    pub tex: [[f32; 2]; 8],
    pub pn_mtx_idx: u8,
    pub tex_mtx_idx: [u8; 8],
}

pub struct GxState {
    pub initialized: bool,

    // Projection
    pub proj_type: u32,
    pub proj_mtx: [f32; 6],

    // Viewport
    pub vp_left: f32,
    pub vp_top: f32,
    pub vp_wd: f32,
    pub vp_ht: f32,
    pub vp_near_z: f32,
    pub vp_far_z: f32,
    pub z_scale: f32,
    pub z_offset: f32,

    // Raster state
    pub scissor: RectU32,
    pub cull_mode: u32,
    pub line_width: u8,
    pub line_tex_offsets: u32,
    pub point_size: u8,
    pub point_tex_offsets: u32,
    pub tex_offsets_line: u8,
    pub tex_offsets_point: u8,

    // Matrix memory
    pub pos_mtx: [[[f32; 4]; 3]; 10],
    pub nrm_mtx: [[[f32; 3]; 3]; 10],
    pub tex_mtx: [[[f32; 4]; 3]; 10],
    pub pt_tex_mtx: [[[f32; 4]; 3]; 20],
    pub current_mtx: u32,

    // Lighting & color channels
    pub num_chans: u8,
    pub chan_ctrl: [ChanCtrl; 4],
    pub chan_amb: [GXColor; 2],
    pub chan_mat: [GXColor; 2],
    pub lights: [LightObjRepr; 8],

    // Vertex state
    pub vcd: [u32; GX_VA_MAX_ATTR],
    pub vat: [[VtxAttrFmt; GX_VA_MAX_ATTR]; 8],
    pub arrays: [VtxArray; GX_VA_MAX_ATTR],
    pub has_nrms: bool,
    pub has_binrms: bool,

    // TexGen
    pub num_tex_gens: u8,
    pub tex_gen: [TexCoordGen; 8],
    pub tex_scale: [TexCoordScale; 8],

    // Bound textures & TLUTs
    pub tex_maps: [Option<TexObjRepr>; 8],
    pub tluts: [Option<TlutObjRepr>; 20],
    pub tex_invalidate_epoch: u64,

    // TEV
    pub num_tev_stages: u8,
    pub tev_stages: [TevStage; 16],
    pub tev_colors: [GXColorS10; 4],
    pub tev_kcolors: [GXColor; 4],
    pub tev_swap_table: [[u8; 4]; 4],
    pub alpha_compare: AlphaCompare,
    pub z_tex_op: u32,
    pub z_tex_fmt: u32,
    pub z_tex_bias: u32,

    // Indirect texturing
    pub num_ind_stages: u8,
    pub ind_order: [IndTexOrder; 4],
    pub ind_scale: [IndTexScale; 4],
    pub ind_mtx: [IndTexMtx; 3],

    // Pixel engine
    pub blend: BlendMode,
    pub z_mode: ZMode,
    pub z_comp_loc: bool,
    pub color_update: bool,
    pub alpha_update: bool,
    pub dither: bool,
    pub dst_alpha_enable: bool,
    pub dst_alpha_val: u8,
    pub pixel_fmt: u32,
    pub z_fmt: u32,
    pub field_mode: bool,
    pub half_aspect_ratio: bool,
    pub fog: FogState,

    // Copy / EFB
    pub copy_clear_color: GXColor,
    pub copy_clear_z: u32,
    pub disp_copy_src: RectU16,
    pub disp_copy_dst: (u16, u16),
    pub disp_copy_yscale: f32,
    pub disp_copy_gamma: u32,
    pub copy_clamp: u32,
    pub tex_copy_src: RectU16,
    pub tex_copy_dst: (u16, u16, u32, bool),

    // Callbacks & host control
    pub draw_done_cb: GXDrawDoneCallback,

    // Active immediate-mode GXBegin..GXEnd accumulator
    pub in_begin: bool,
    pub imm_prim: u8,
    pub imm_fmt: u8,
    pub imm_nverts: u16,
    pub imm_stream: Vec<u8>,

    // Reusable scratch buffer for decoded triangles/vertices (avoids per-draw alloc)
    pub decoded_scratch: Vec<DecodedVertex>,
    pub draws_this_frame: u64,
    pub dl_calls_this_frame: u64,

    // Monotonic dirty generations for VS globals, lights, and FS TEV uniforms
    pub vs_gen: u64,
    pub lights_gen: u64,
    pub fs_gen: u64,
}

impl Default for GxState {
    fn default() -> Self {
        let mut pos_mtx = [[[0.0f32; 4]; 3]; 10];
        let mut nrm_mtx = [[[0.0f32; 3]; 3]; 10];
        let mut tex_mtx = [[[0.0f32; 4]; 3]; 10];
        let mut pt_tex_mtx = [[[0.0f32; 4]; 3]; 20];
        for m in &mut pos_mtx {
            m[0][0] = 1.0;
            m[1][1] = 1.0;
            m[2][2] = 1.0;
        }
        for m in &mut nrm_mtx {
            m[0][0] = 1.0;
            m[1][1] = 1.0;
            m[2][2] = 1.0;
        }
        for m in &mut tex_mtx {
            m[0][0] = 1.0;
            m[1][1] = 1.0;
            m[2][2] = 1.0;
        }
        for m in &mut pt_tex_mtx {
            m[0][0] = 1.0;
            m[1][1] = 1.0;
            m[2][2] = 1.0;
        }

        Self {
            initialized: false,
            proj_type: GX_PERSPECTIVE,
            proj_mtx: [1.0, 0.0, 1.0, 0.0, -1.0, 0.0],
            vp_left: 0.0,
            vp_top: 0.0,
            vp_wd: 640.0,
            vp_ht: 480.0,
            vp_near_z: 0.0,
            vp_far_z: 1.0,
            z_scale: 1.6777215e7 + 1.0,
            z_offset: 0.0,
            scissor: RectU32 {
                left: 0,
                top: 0,
                wd: 640,
                ht: 480,
            },
            cull_mode: 0,
            line_width: 6,
            line_tex_offsets: 0,
            point_size: 6,
            point_tex_offsets: 0,
            tex_offsets_line: 0,
            tex_offsets_point: 0,
            pos_mtx,
            nrm_mtx,
            tex_mtx,
            pt_tex_mtx,
            current_mtx: GX_PNMTX0,
            num_chans: 0,
            chan_ctrl: [ChanCtrl::default(); 4],
            chan_amb: [GXColor::default(); 2],
            chan_mat: [GXColor {
                r: 255,
                g: 255,
                b: 255,
                a: 255,
            }; 2],
            lights: [LightObjRepr::default(); 8],
            vcd: [GX_NONE; GX_VA_MAX_ATTR],
            vat: [[VtxAttrFmt::default(); GX_VA_MAX_ATTR]; 8],
            arrays: [VtxArray::default(); GX_VA_MAX_ATTR],
            has_nrms: false,
            has_binrms: false,
            num_tex_gens: 0,
            tex_gen: [TexCoordGen::default(); 8],
            tex_scale: [TexCoordScale::default(); 8],
            tex_maps: [None; 8],
            tluts: [None; 20],
            tex_invalidate_epoch: 1,
            num_tev_stages: 1,
            tev_stages: [TevStage::default(); 16],
            tev_colors: [GXColorS10::default(); 4],
            tev_kcolors: [GXColor::default(); 4],
            tev_swap_table: [[0, 1, 2, 3]; 4],
            alpha_compare: AlphaCompare::default(),
            z_tex_op: 0,
            z_tex_fmt: 0,
            z_tex_bias: 0,
            num_ind_stages: 0,
            ind_order: [IndTexOrder::default(); 4],
            ind_scale: [IndTexScale::default(); 4],
            ind_mtx: [IndTexMtx::default(); 3],
            blend: BlendMode::default(),
            z_mode: ZMode::default(),
            z_comp_loc: true,
            color_update: true,
            alpha_update: false,
            dither: true,
            dst_alpha_enable: false,
            dst_alpha_val: 0,
            pixel_fmt: 0,
            z_fmt: 0,
            field_mode: false,
            half_aspect_ratio: false,
            fog: FogState::default(),
            copy_clear_color: GXColor::default(),
            copy_clear_z: 0x00FF_FFFF,
            disp_copy_src: RectU16 {
                left: 0,
                top: 0,
                wd: 640,
                ht: 480,
            },
            disp_copy_dst: (640, 480),
            disp_copy_yscale: 1.0,
            disp_copy_gamma: 0,
            copy_clamp: 3,
            tex_copy_src: RectU16::default(),
            tex_copy_dst: (0, 0, 0, false),
            draw_done_cb: None,
            in_begin: false,
            imm_prim: 0,
            imm_fmt: 0,
            imm_nverts: 0,
            imm_stream: Vec::with_capacity(4096),
            decoded_scratch: Vec::with_capacity(4096),
            draws_this_frame: 0,
            dl_calls_this_frame: 0,
            vs_gen: 1,
            lights_gen: 1,
            fs_gen: 1,
        }
    }
}

impl GxState {
    pub fn reset(&mut self) {
        let cb = self.draw_done_cb;
        let next_vs = self.vs_gen.wrapping_add(1).max(1);
        let next_lights = self.lights_gen.wrapping_add(1).max(1);
        let next_fs = self.fs_gen.wrapping_add(1).max(1);
        *self = Self::default();
        self.initialized = true;
        self.draw_done_cb = cb;
        self.vs_gen = next_vs;
        self.lights_gen = next_lights;
        self.fs_gen = next_fs;
    }

    pub fn set_projection(&mut self, mtx: &[[f32; 4]; 4], ty: u32) {
        self.proj_type = ty;
        if ty == GX_ORTHOGRAPHIC {
            self.proj_mtx = [
                mtx[0][0], mtx[0][3], mtx[1][1], mtx[1][3], mtx[2][2], mtx[2][3],
            ];
        } else {
            self.proj_mtx = [
                mtx[0][0], mtx[0][2], mtx[1][1], mtx[1][2], mtx[2][2], mtx[2][3],
            ];
        }
    }

    pub fn get_projectionv(&self, out: &mut [f32; 7]) {
        out[0] = if self.proj_type == GX_PERSPECTIVE {
            0.0
        } else {
            1.0
        };
        out[1..7].copy_from_slice(&self.proj_mtx);
    }

    pub fn set_viewport_jitter(
        &mut self,
        left: f32,
        mut top: f32,
        wd: f32,
        ht: f32,
        near_z: f32,
        far_z: f32,
        field: u32,
    ) {
        if field == 0 {
            top -= 0.5;
        }
        self.vp_left = left;
        self.vp_top = top;
        self.vp_wd = wd;
        self.vp_ht = ht;
        self.vp_near_z = near_z;
        self.vp_far_z = far_z;
    }

    pub fn get_viewportv(&self, out: &mut [f32; 6]) {
        out[0] = self.vp_left;
        out[1] = self.vp_top;
        out[2] = self.vp_wd;
        out[3] = self.vp_ht;
        out[4] = self.vp_near_z;
        out[5] = self.vp_far_z;
    }

    pub fn set_vtx_desc(&mut self, attr: u32, ty: u32) {
        let idx = attr as usize;
        if idx >= GX_VA_MAX_ATTR {
            return;
        }
        match attr {
            GX_VA_NRM => {
                self.has_nrms = ty != GX_NONE;
                if self.has_nrms {
                    self.has_binrms = false;
                    self.vcd[GX_VA_NBT as usize] = GX_NONE;
                }
                self.vcd[idx] = ty;
            }
            GX_VA_NBT => {
                self.has_binrms = ty != GX_NONE;
                if self.has_binrms {
                    self.has_nrms = false;
                    self.vcd[GX_VA_NRM as usize] = GX_NONE;
                }
                self.vcd[idx] = ty;
            }
            _ => {
                self.vcd[idx] = ty;
            }
        }
    }

    pub fn clear_vtx_desc(&mut self) {
        self.vcd.fill(GX_NONE);
        self.vcd[GX_VA_POS as usize] = GX_DIRECT;
        self.has_nrms = false;
        self.has_binrms = false;
    }

    pub fn set_array(&mut self, attr: u32, data: *const c_void, size: u32, stride: u8, le: bool) {
        let mapped = if attr == GX_VA_NBT { GX_VA_NRM } else { attr };
        let idx = mapped as usize;
        if idx < GX_VA_MAX_ATTR {
            self.arrays[idx] = VtxArray {
                data: data.cast::<u8>(),
                size,
                stride,
                le,
            };
        }
    }
}

/// Exact Dolphin / Aurora `GXProject` math (used by Melee for screen-space UI
/// positioning and camera checks).
pub fn gx_project(
    x: f32,
    y: f32,
    z: f32,
    mtx: &[[f32; 4]; 3],
    pm: &[f32; 7],
    vp: &[f32; 6],
) -> (f32, f32, f32) {
    let peye_x = mtx[0][3] + ((mtx[0][2] * z) + ((mtx[0][0] * x) + (mtx[0][1] * y)));
    let peye_y = mtx[1][3] + ((mtx[1][2] * z) + ((mtx[1][0] * x) + (mtx[1][1] * y)));
    let peye_z = mtx[2][3] + ((mtx[2][2] * z) + ((mtx[2][0] * x) + (mtx[2][1] * y)));

    let (xc, yc, zc, wc) = if pm[0] == 0.0 {
        (
            (peye_x * pm[1]) + (peye_z * pm[2]),
            (peye_y * pm[3]) + (peye_z * pm[4]),
            pm[6] + (peye_z * pm[5]),
            1.0 / -peye_z,
        )
    } else {
        (
            pm[2] + (peye_x * pm[1]),
            pm[4] + (peye_y * pm[3]),
            pm[6] + (peye_z * pm[5]),
            1.0,
        )
    };

    let sx = (vp[2] / 2.0) + (vp[0] + (wc * (xc * vp[2] / 2.0)));
    let sy = (vp[3] / 2.0) + (vp[1] + (wc * (-yc * vp[3] / 2.0)));
    let sz = vp[5] + (wc * (zc * (vp[5] - vp[4])));
    (sx, sy, sz)
}

/// Exact Dolphin / Aurora `GXGetTexBufferSize` formula (affects Melee's
/// texture buffer allocations).
pub fn gx_get_tex_buffer_size(
    mut width: u16,
    mut height: u16,
    fmt: u32,
    mipmap: bool,
    mut max_lod: u8,
) -> u32 {
    let (shift_x, shift_y) = match fmt {
        GX_TF_I4 | GX_TF_C4 | GX_TF_CMPR | GX_CTF_R4 | GX_CTF_Z4 => (3u32, 3u32),
        GX_TF_I8 | GX_TF_IA4 | GX_TF_C8 | GX_TF_Z8 | GX_CTF_RA4 | GX_CTF_R8 | GX_CTF_G8
        | GX_CTF_B8 | GX_CTF_A8 | GX_CTF_Z8M | GX_CTF_Z8L => (3, 2),
        GX_TF_IA8 | GX_TF_RGB565 | GX_TF_RGB5A3 | GX_TF_RGBA8 | GX_TF_C14X2 | GX_TF_Z16
        | GX_TF_Z24X8 | GX_CTF_RA8 | GX_CTF_RG8 | GX_CTF_GB8 | GX_CTF_Z16L => (2, 2),
        _ => (0, 0),
    };

    let bit_size: u32 = if fmt == GX_TF_RGBA8 || fmt == GX_TF_Z24X8 {
        64
    } else {
        32
    };

    let mut buf_len: u32 = 0;
    if mipmap {
        while max_lod != 0 {
            let tile_x = ((width as u32) + (1 << shift_x) - 1) >> shift_x;
            let tile_y = ((height as u32) + (1 << shift_y) - 1) >> shift_y;
            buf_len += bit_size * tile_x * tile_y;
            if width == 1 && height == 1 {
                return buf_len;
            }
            width = if width < 2 { 1 } else { width / 2 };
            height = if height < 2 { 1 } else { height / 2 };
            max_lod -= 1;
        }
    } else {
        let tile_x = ((width as u32) + (1 << shift_x) - 1) >> shift_x;
        let tile_y = ((height as u32) + (1 << shift_y) - 1) >> shift_y;
        buf_len = bit_size * tile_x * tile_y;
    }
    buf_len
}

/// Exact `GXInitFogAdjTable` from `game/libs/dolphin/src/dolphin/gx/GXPixel.c`.
pub fn gx_init_fog_adj_table(table: &mut GXFogAdjTable, width: u16, proj_mtx: &[[f32; 4]; 4]) {
    let (near_z, side_x) = if proj_mtx[3][3] == 0.0 {
        let nz = proj_mtx[2][3] / (proj_mtx[2][2] - 1.0);
        let sx = (nz * (1.0 + proj_mtx[0][2])) / proj_mtx[0][0];
        (nz, sx)
    } else {
        let nz = (1.0 + proj_mtx[2][3]) / proj_mtx[2][2];
        let sx = -(proj_mtx[0][3] - 1.0) / proj_mtx[0][0];
        (nz, sx)
    };

    let iw = 2.0f32 / (width as f32);
    for i in 0..10 {
        let mut xi = ((i + 1) << 5) as f32;
        xi *= iw;
        xi *= side_x;
        let range_val = (1.0f32 + ((xi * xi) / (near_z * near_z))).sqrt();
        table.r[i] = ((256.0f32 * range_val) as u32 & 0xFFF) as u16;
    }
}
