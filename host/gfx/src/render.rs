// SPDX-License-Identifier: GPL-3.0-or-later
//! Frame recorder, uniform packer, and SDL3 GPU submission bridge for `host/gfx`.

use std::ffi::{c_char, c_void, CStr};
use std::fs::File;
use std::io::Write;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;

use crate::state::{DecodedVertex, GxState};
use crate::tex::TexCache;
use crate::types::*;
use crate::ui2d::{TggUi2dOp, Ui2dBatch, Ui2dVertex};

// ---------------------------------------------------------------------------
// FFI to host/gfx/gpu.c (the only TU that touches SDL3 GPU)
// ---------------------------------------------------------------------------

#[repr(C)]
pub struct TggGpu {
    _opaque: [u8; 0],
}

#[repr(C)]
struct TggGpuConfig {
    debug: bool,
    allow_cpu_adapter: bool,
    preferred_driver: *const c_char,
}

const TGG_OP_DRAW: u32 = 0;
const TGG_OP_COPY_DISP: u32 = 1;
const TGG_OP_COPY_TEX: u32 = 2;

#[repr(C)]
#[derive(Clone, Copy)]
struct TggFrameOp {
    kind: u32,
    pipeline_key: u32,
    first_index: u32,
    index_count: u32,

    vp_x: f32,
    vp_y: f32,
    vp_w: f32,
    vp_h: f32,
    vp_min_z: f32,
    vp_max_z: f32,
    sc_x: i32,
    sc_y: i32,
    sc_w: i32,
    sc_h: i32,

    tex_ids: [u32; 8],
    sampler_keys: [u32; 8],

    vs_globals_idx: u32,
    vs_lights_idx: u32,
    fs_tev_idx: u32,

    dst_tex_id: u32,
    dst_fmt: u32,
    src_x: u32,
    src_y: u32,
    src_w: u32,
    src_h: u32,
    dst_w: u32,
    dst_h: u32,
    clear_flags: u32,
    clear_rgba: [f32; 4],
    clear_z: f32,
}

impl Default for TggFrameOp {
    fn default() -> Self {
        unsafe { std::mem::zeroed() }
    }
}

#[repr(C)]
struct TggFrameSubmit {
    verts: *const c_void,
    vert_count: u32,
    vert_stride: u32,

    indices: *const u32,
    index_count: u32,

    ops: *const TggFrameOp,
    op_count: u32,

    vs_globals: *const u8,
    vs_globals_stride: u32,
    vs_lights: *const u8,
    vs_lights_stride: u32,
    fs_tev: *const u8,
    fs_tev_stride: u32,

    ui2d_verts: *const c_void,
    ui2d_vert_count: u32,
    ui2d_vert_stride: u32,
    ui2d_ops: *const TggUi2dOp,
    ui2d_op_count: u32,
    ui2d_left: f32,
    ui2d_right: f32,

    efb_w: u32,
    efb_h: u32,
    present: bool,
    readback_rgba: *mut u8,
}

#[cfg(not(test))]
unsafe extern "C" {
    fn tgg_gpu_create(cfg: *const TggGpuConfig) -> *mut TggGpu;
    fn tgg_gpu_destroy(gpu: *mut TggGpu);
    fn tgg_gpu_driver_name(gpu: *const TggGpu) -> *const c_char;
    fn tgg_gpu_claim_window(gpu: *mut TggGpu, sdl_window: *mut c_void) -> bool;
    fn tgg_gpu_release_window(gpu: *mut TggGpu);
    fn tgg_gpu_get_window_pixel_size(
        gpu: *const TggGpu,
        out_w: *mut u32,
        out_h: *mut u32,
    ) -> bool;
    pub fn tgg_gpu_tex_create(
        gpu: *mut TggGpu,
        w: u32,
        h: u32,
        mips: u32,
        render_target: bool,
    ) -> u32;
    pub fn tgg_gpu_tex_upload(
        gpu: *mut TggGpu,
        tex_id: u32,
        mip: u32,
        w: u32,
        h: u32,
        rgba8: *const u8,
    );
    pub fn tgg_gpu_tex_destroy(gpu: *mut TggGpu, tex_id: u32);
    fn tgg_gpu_submit_frame(gpu: *mut TggGpu, frame: *const TggFrameSubmit) -> bool;
}

#[cfg(test)]
unsafe fn tgg_gpu_create(_cfg: *const TggGpuConfig) -> *mut TggGpu { std::ptr::null_mut() }
#[cfg(test)]
unsafe fn tgg_gpu_destroy(_gpu: *mut TggGpu) {}
#[cfg(test)]
unsafe fn tgg_gpu_driver_name(_gpu: *const TggGpu) -> *const c_char { c"test".as_ptr() }
#[cfg(test)]
unsafe fn tgg_gpu_claim_window(_gpu: *mut TggGpu, _sdl_window: *mut c_void) -> bool { false }
#[cfg(test)]
unsafe fn tgg_gpu_release_window(_gpu: *mut TggGpu) {}
#[cfg(test)]
unsafe fn tgg_gpu_get_window_pixel_size(
    _gpu: *const TggGpu,
    _out_w: *mut u32,
    _out_h: *mut u32,
) -> bool {
    false
}
#[cfg(test)]
pub unsafe fn tgg_gpu_tex_create(_gpu: *mut TggGpu, _w: u32, _h: u32, _mips: u32, _rt: bool) -> u32 { 0 }
#[cfg(test)]
pub unsafe fn tgg_gpu_tex_upload(_gpu: *mut TggGpu, _id: u32, _mip: u32, _w: u32, _h: u32, _rgba8: *const u8) {}
#[cfg(test)]
pub unsafe fn tgg_gpu_tex_destroy(_gpu: *mut TggGpu, _id: u32) {}
#[cfg(test)]
unsafe fn tgg_gpu_submit_frame(_gpu: *mut TggGpu, _frame: *const TggFrameSubmit) -> bool { false }

// ---------------------------------------------------------------------------
// GPU vertex & uniform layouts (must match gx.vert / gx.frag std140 exactly)
// ---------------------------------------------------------------------------

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct GpuVertex {
    pub pos: [f32; 3],
    pub nrm: [f32; 3],
    pub clr0: [f32; 4],
    pub clr1: [f32; 4],
    pub uv01: [f32; 4],
    pub uv23: [f32; 4],
    pub uv45: [f32; 4],
    pub uv67: [f32; 4],
    pub mtx: [u32; 4],
    pub binrm: [f32; 3],
    pub tangent: [f32; 3],
    pub screen_off: [f32; 2],
}

const _: () = assert!(std::mem::size_of::<GpuVertex>() == 168);

#[repr(C)]
#[derive(Clone, Copy, PartialEq)]
struct VsGlobals {
    proj: [[f32; 4]; 4],
    pos_mtx: [[f32; 4]; 30],
    nrm_mtx: [[f32; 4]; 30],
    tex_mtx: [[f32; 4]; 30],
    pt_tex_mtx: [[f32; 4]; 60],
    meta: [u32; 4],
    chan_amb: [[f32; 4]; 2],
    chan_mat: [[f32; 4]; 2],
    chan_ctrl: [[u32; 4]; 4],
    tex_gen: [[u32; 4]; 8],
    tex_scale: [[f32; 4]; 8],
    line_point: [f32; 4],
}

#[repr(C)]
#[derive(Clone, Copy, PartialEq)]
struct GpuLight {
    color: [f32; 4],
    pos: [f32; 4],
    dir: [f32; 4],
    cos_attn: [f32; 4],
    dist_attn: [f32; 4],
}

#[repr(C)]
#[derive(Clone, Copy, PartialEq)]
struct VsLights {
    lights: [GpuLight; 8],
}

#[repr(C)]
#[derive(Clone, Copy, PartialEq)]
struct FsTev {
    meta: [u32; 4],
    tev_reg: [[i32; 4]; 4],
    tev_kcolor: [[i32; 4]; 4],
    swap_table: [[u32; 4]; 4],
    fog_params: [f32; 4],
    fog_color: [f32; 4],
    fog_range_k: [[f32; 4]; 3],
    ind_meta: [u32; 4],
    ind_order: [[u32; 4]; 4],
    ind_mtx_r0: [[f32; 4]; 3],
    ind_mtx_r1: [[f32; 4]; 3],
    stage_a: [[u32; 4]; 16],
    stage_b: [[u32; 4]; 16],
    tex_size: [[f32; 4]; 8],
}

// ---------------------------------------------------------------------------
// Renderer state
// ---------------------------------------------------------------------------

pub struct Renderer {
    gpu: *mut TggGpu,
    active: bool,
    has_window: bool,
    submit_index: u64,
    shown_frame_index: u64,

    // Internal resolution & widescreen state
    res_scale_override: Option<u32>,
    widescreen: bool,
    aspect_override: Option<f32>,
    cur_efb_scale: u32,
    cur_efb_w: u32,
    cur_efb_h: u32,
    widescreen_scale_x: f32,

    tex_cache: TexCache,

    verts: Vec<GpuVertex>,
    indices: Vec<u32>,
    ops: Vec<TggFrameOp>,
    vs_globals: Vec<VsGlobals>,
    vs_lights: Vec<VsLights>,
    fs_tev: Vec<FsTev>,
    ui2d: Ui2dBatch,

    // Per-frame dirty-generation cache to skip redundant uniform packing
    last_vs_gen: u64,
    last_vs_prim_kind: u8,
    last_vs_ws_bits: u32,
    last_vsg_idx: u32,
    last_lights_gen: u64,
    last_vsl_idx: u32,
    last_fs_gen: u64,
    last_fs_efb_w: u32,
    last_fst_idx: u32,

    // Optional automated screenshot capture (TGG_OWN_SHOT_DIR + TGG_OWN_SHOT_FRAMES)
    shot_dir: Option<PathBuf>,
    shot_frames: Vec<u64>,
    readback_buf: Vec<u8>,
}

unsafe impl Send for Renderer {}

static RENDERER: Mutex<Option<Renderer>> = Mutex::new(None);

impl Renderer {
    fn new(gpu: *mut TggGpu, has_window: bool) -> Self {
        let shot_dir = std::env::var_os("TGG_OWN_SHOT_DIR").map(PathBuf::from);
        let mut shot_frames = Vec::new();
        if let Ok(s) = std::env::var("TGG_OWN_SHOT_FRAMES") {
            for part in s.split(',') {
                if let Ok(f) = part.trim().parse::<u64>() {
                    shot_frames.push(f);
                }
            }
            shot_frames.sort_unstable();
            shot_frames.dedup();
        }
        let res_scale_override = std::env::var("TGG_RES_SCALE")
            .ok()
            .and_then(|s| s.trim().parse::<u32>().ok())
            .map(|v| v.clamp(1, 6));
        let widescreen = std::env::var("TGG_WIDESCREEN")
            .ok()
            .is_some_and(|s| s.trim() == "1" || s.trim().eq_ignore_ascii_case("true"));
        let aspect_override = std::env::var("TGG_ASPECT")
            .ok()
            .and_then(|s| {
                let s = s.trim();
                if let Some((a, b)) = s.split_once(':') {
                    let num = a.trim().parse::<f32>().ok()?;
                    let den = b.trim().parse::<f32>().ok()?;
                    if den > 0.0 {
                        Some(num / den)
                    } else {
                        None
                    }
                } else {
                    s.parse::<f32>().ok()
                }
            })
            .filter(|a| a.is_finite() && *a >= 1.0 && *a <= 4.0);

        let mut r = Self {
            gpu,
            active: !gpu.is_null(),
            has_window,
            submit_index: 0,
            shown_frame_index: 0,
            res_scale_override,
            widescreen,
            aspect_override,
            cur_efb_scale: 1,
            cur_efb_w: 640,
            cur_efb_h: 480,
            widescreen_scale_x: 1.0,
            tex_cache: TexCache::new(),
            verts: Vec::with_capacity(65536),
            indices: Vec::with_capacity(131072),
            ops: Vec::with_capacity(2048),
            vs_globals: Vec::with_capacity(1024),
            vs_lights: Vec::with_capacity(64),
            fs_tev: Vec::with_capacity(1024),
            ui2d: Ui2dBatch::new(),
            last_vs_gen: 0,
            last_vs_prim_kind: 0xFF,
            last_vs_ws_bits: 0,
            last_vsg_idx: 0,
            last_lights_gen: 0,
            last_vsl_idx: 0,
            last_fs_gen: 0,
            last_fs_efb_w: 0,
            last_fst_idx: 0,
            shot_dir,
            shot_frames,
            readback_buf: Vec::new(),
        };
        r.refresh_efb_size();
        r
    }

    fn refresh_efb_size(&mut self) {
        let mut win_w = 0u32;
        let mut win_h = 0u32;
        let got_win = if self.has_window && !self.gpu.is_null() {
            unsafe { tgg_gpu_get_window_pixel_size(self.gpu, &mut win_w, &mut win_h) }
        } else {
            false
        };

        let scale = if let Some(ov) = self.res_scale_override {
            ov
        } else if got_win && win_h > 0 {
            ((win_h + 239) / 480).clamp(1, 4)
        } else {
            1
        };

        let mut aspect = 4.0f32 / 3.0f32;
        if self.widescreen {
            if let Some(a) = self.aspect_override {
                aspect = a.max(4.0 / 3.0);
            } else if got_win && win_h > 0 {
                aspect = ((win_w as f32) / (win_h as f32)).max(4.0 / 3.0).min(3.5);
            } else {
                aspect = 16.0 / 9.0;
            }
        }

        let efb_h = (480 * scale).clamp(480, 3072);
        let efb_w = if self.widescreen && aspect > (4.0 / 3.0) + 1e-3 {
            let raw_w = ((efb_h as f32) * aspect).round() as u32;
            ((raw_w + 1) & !1).clamp(640, 4096)
        } else {
            (640 * scale).clamp(640, 4096)
        };

        self.cur_efb_scale = scale;
        self.cur_efb_w = efb_w;
        self.cur_efb_h = efb_h;
        let actual_aspect = (efb_w as f32) / (efb_h as f32);
        self.widescreen_scale_x = if self.widescreen && actual_aspect > (4.0 / 3.0) + 1e-3 {
            (4.0 / 3.0) / actual_aspect
        } else {
            1.0
        };
    }

    fn compute_ui2d_bounds(&self) -> (f32, f32) {
        let mut aspect = 4.0f32 / 3.0f32;
        if self.shot_dir.is_some() && self.cur_efb_h > 0 {
            aspect = (self.cur_efb_w as f32 / self.cur_efb_h as f32).max(4.0 / 3.0);
        } else if self.has_window && !self.gpu.is_null() {
            let mut win_w = 0u32;
            let mut win_h = 0u32;
            if unsafe { tgg_gpu_get_window_pixel_size(self.gpu, &mut win_w, &mut win_h) }
                && win_h > 0
            {
                aspect = (win_w as f32 / win_h as f32).max(4.0 / 3.0);
            }
        }
        let half = 240.0 * aspect;
        (320.0 - half, 320.0 + half)
    }

    fn reset_frame(&mut self) {
        self.verts.clear();
        self.indices.clear();
        self.ops.clear();
        self.vs_globals.clear();
        self.vs_lights.clear();
        self.fs_tev.clear();
        self.ui2d.reset_frame();
        self.last_vs_gen = 0;
        self.last_vs_prim_kind = 0xFF;
        self.last_lights_gen = 0;
        self.last_fs_gen = 0;
    }

    fn push_vs_globals(&mut self, v: VsGlobals) -> u32 {
        if let Some(last) = self.vs_globals.last() {
            if *last == v {
                return (self.vs_globals.len() - 1) as u32;
            }
        }
        let idx = self.vs_globals.len() as u32;
        self.vs_globals.push(v);
        idx
    }

    fn push_vs_lights(&mut self, v: VsLights) -> u32 {
        if let Some(last) = self.vs_lights.last() {
            if *last == v {
                return (self.vs_lights.len() - 1) as u32;
            }
        }
        let idx = self.vs_lights.len() as u32;
        self.vs_lights.push(v);
        idx
    }

    fn push_fs_tev(&mut self, v: FsTev) -> u32 {
        if let Some(last) = self.fs_tev.last() {
            if *last == v {
                return (self.fs_tev.len() - 1) as u32;
            }
        }
        let idx = self.fs_tev.len() as u32;
        self.fs_tev.push(v);
        idx
    }
}

static RENDERER_ACTIVE: AtomicBool = AtomicBool::new(false);
static RENDERER_UNSHOWN: AtomicBool = AtomicBool::new(false);

#[inline]
pub fn is_active() -> bool {
    RENDERER_ACTIVE.load(Ordering::Relaxed) && !RENDERER_UNSHOWN.load(Ordering::Relaxed)
}

fn build_projection_col_major(st: &GxState, widescreen_scale_x: f32) -> [[f32; 4]; 4] {
    let p = st.proj_mtx;
    let is_ortho = st.proj_type == GX_ORTHOGRAPHIC;
    let (r0, r1, r2, r3) = if is_ortho {
        (
            [p[0], 0.0, 0.0, p[1]],
            [0.0, p[2], 0.0, p[3]],
            // Shift GX NDC z [-1, 0] -> SDL3 GPU NDC z [0, 1]: row2' = row2 + row3
            [0.0, 0.0, p[4], p[5] + 1.0],
            [0.0, 0.0, 0.0, 1.0],
        )
    } else {
        (
            [p[0] * widescreen_scale_x, 0.0, p[1] * widescreen_scale_x, 0.0],
            [0.0, p[2], p[3], 0.0],
            // row2' = row2 + row3 (where row3 = [0, 0, -1, 0])
            [0.0, 0.0, p[4] - 1.0, p[5]],
            [0.0, 0.0, -1.0, 0.0],
        )
    };
    // GLSL mat4 is column-major: m[col][row]
    [
        [r0[0], r1[0], r2[0], r3[0]],
        [r0[1], r1[1], r2[1], r3[1]],
        [r0[2], r1[2], r2[2], r3[2]],
        [r0[3], r1[3], r2[3], r3[3]],
    ]
}

fn gx_tex_offset_val(sel: u32) -> f32 {
    match sel {
        1 => 1.0 / 16.0, // GX_TO_SIXTEENTH
        2 => 1.0 / 8.0,  // GX_TO_EIGHTH
        3 => 1.0 / 4.0,  // GX_TO_FOURTH
        4 => 1.0 / 2.0,  // GX_TO_HALF
        5 => 1.0,        // GX_TO_ONE
        _ => 0.0,        // GX_TO_ZERO
    }
}

fn pack_vs_globals(st: &GxState, prim: u8, widescreen_scale_x: f32) -> VsGlobals {
    let mut pos_mtx = [[0.0f32; 4]; 30];
    let mut nrm_mtx = [[0.0f32; 4]; 30];
    let mut tex_mtx = [[0.0f32; 4]; 30];
    let mut pt_tex_mtx = [[0.0f32; 4]; 60];

    for i in 0..10 {
        for r in 0..3 {
            pos_mtx[i * 3 + r] = st.pos_mtx[i][r];
            let nr = st.nrm_mtx[i][r];
            nrm_mtx[i * 3 + r] = [nr[0], nr[1], nr[2], 0.0];
            tex_mtx[i * 3 + r] = st.tex_mtx[i][r];
        }
    }
    for i in 0..20 {
        for r in 0..3 {
            pt_tex_mtx[i * 3 + r] = st.pt_tex_mtx[i][r];
        }
    }

    let cur_pn_slot = (st.current_mtx / 3).min(9);
    let has_nrms = if st.vcd[GX_VA_NRM as usize] != GX_NONE || st.vcd[GX_VA_NBT as usize] != GX_NONE
    {
        1u32
    } else {
        0u32
    };
    let (lp_mask, lp_off_u, lp_off_v) = match prim {
        GX_POINTS => {
            let off = gx_tex_offset_val(st.point_tex_offsets);
            (st.tex_offsets_point as u32, off, off)
        }
        GX_LINES | GX_LINESTRIP => {
            let off = gx_tex_offset_val(st.line_tex_offsets);
            (st.tex_offsets_line as u32, 0.0, off)
        }
        _ => (0u32, 0.0, 0.0),
    };
    let meta_w = has_nrms | ((st.has_binrms as u32) << 1) | ((lp_mask & 0xFF) << 8);

    let color_to_f4 = |c: GXColor| -> [f32; 4] {
        [
            c.r as f32 / 255.0,
            c.g as f32 / 255.0,
            c.b as f32 / 255.0,
            c.a as f32 / 255.0,
        ]
    };

    let mut chan_ctrl = [[0u32; 4]; 4];
    for i in 0..4 {
        let cc = st.chan_ctrl[i];
        let flags = (cc.enable as u32)
            | ((cc.amb_src & 1) << 1)
            | ((cc.mat_src & 1) << 2)
            | ((cc.diff_fn & 3) << 3)
            | ((cc.attn_fn & 3) << 5);
        chan_ctrl[i] = [flags, cc.light_mask & 0xFF, 0, 0];
    }

    let mut tex_gen = [[0u32; 4]; 8];
    let mut tex_scale = [[1.0f32, 1.0, 0.0, 0.0]; 8];
    for i in 0..8 {
        let tg = st.tex_gen[i];
        let w = (tg.post_mtx & 0xFF) | (if tg.normalize { 0x100 } else { 0 });
        tex_gen[i] = [tg.func, tg.src_param, tg.mtx, w];
        let ts = st.tex_scale[i];
        if ts.manual {
            let sx = if ts.ss > 0 { 1.0 / (ts.ss as f32) } else { 1.0 };
            let sy = if ts.ts > 0 { 1.0 / (ts.ts as f32) } else { 1.0 };
            tex_scale[i] = [sx, sy, 0.0, 0.0];
        }
    }

    VsGlobals {
        proj: build_projection_col_major(st, widescreen_scale_x),
        pos_mtx,
        nrm_mtx,
        tex_mtx,
        pt_tex_mtx,
        meta: [cur_pn_slot, st.num_chans as u32, st.num_tex_gens as u32, meta_w],
        chan_amb: [color_to_f4(st.chan_amb[0]), color_to_f4(st.chan_amb[1])],
        chan_mat: [color_to_f4(st.chan_mat[0]), color_to_f4(st.chan_mat[1])],
        chan_ctrl,
        tex_gen,
        tex_scale,
        line_point: [lp_off_u, lp_off_v, 0.0, 0.0],
    }
}

fn pack_vs_lights(st: &GxState) -> VsLights {
    let mut lights = [GpuLight {
        color: [0.0; 4],
        pos: [0.0; 4],
        dir: [0.0; 4],
        cos_attn: [0.0; 4],
        dist_attn: [0.0; 4],
    }; 8];

    for i in 0..8 {
        let l = st.lights[i];
        // Normalize light direction in f64 to avoid f32 overflow on GX_LARGE_NUMBER (1048576)
        let dx = l.nx as f64;
        let dy = l.ny as f64;
        let dz = l.nz as f64;
        let len = (dx * dx + dy * dy + dz * dz).sqrt();
        let (nx, ny, nz) = if len.is_finite() && len > 0.0 {
            ((dx / len) as f32, (dy / len) as f32, (dz / len) as f32)
        } else {
            (0.0, 0.0, 0.0)
        };
        lights[i] = GpuLight {
            color: [
                l.color.r as f32 / 255.0,
                l.color.g as f32 / 255.0,
                l.color.b as f32 / 255.0,
                l.color.a as f32 / 255.0,
            ],
            pos: [l.px, l.py, l.pz, 0.0],
            dir: [nx, ny, nz, 0.0],
            cos_attn: [l.a0, l.a1, l.a2, 0.0],
            dist_attn: [l.k0, l.k1, l.k2, 0.0],
        };
    }

    VsLights { lights }
}

fn pack_fs_tev(st: &GxState, efb_w: u32) -> FsTev {
    let ac = st.alpha_compare;
    let acmp_packed = (ac.comp0 & 7)
        | ((ac.ref0 as u32) << 4)
        | ((ac.op & 3) << 12)
        | ((ac.comp1 & 7) << 16)
        | ((ac.ref1 as u32) << 20);

    let fog_meta = (st.fog.ty & 0xFF) | ((st.fog.adj_enable as u32) << 8);
    let mut fog_params = [0.0f32, 0.0, 0.0, st.fog.adj_center as f32];
    if st.fog.ty != 0 {
        let near = st.fog.near_z;
        let far = st.fog.far_z;
        let start = st.fog.start_z;
        let end = st.fog.end_z;
        if far != near && end != start {
            if (st.fog.ty & 0x08) != 0 {
                let scale = 1.0 / (end - start);
                fog_params[0] = scale * (far - near);
                fog_params[1] = 0.0;
                fog_params[2] = scale * (start - near);
            } else {
                fog_params[0] = (far * near) / ((far - near) * (end - start));
                fog_params[1] = far / (far - near);
                fog_params[2] = start / (end - start);
            }
        }
    }

    let mut fog_range_k = [[1.0f32; 4]; 3];
    if st.fog.adj_enable {
        let mut ks = [1.0f32; 12];
        ks[0] = 1.0;
        for i in 0..10 {
            ks[i + 1] = (st.fog.adj_table.r[i] as f32) / 256.0;
        }
        ks[11] = ks[10];
        fog_range_k[0] = [ks[0], ks[1], ks[2], ks[3]];
        fog_range_k[1] = [ks[4], ks[5], ks[6], ks[7]];
        fog_range_k[2] = [ks[8], ks[9], ks[10], ks[11]];
    }

    let mut ind_order = [[0xFFu32, 0xFF, 0, 0]; 4];
    for i in 0..4 {
        let io = st.ind_order[i];
        let isc = st.ind_scale[i];
        ind_order[i] = [io.tex_coord, io.tex_map, isc.scale_s, isc.scale_t];
    }
    let mut ind_mtx_r0 = [[0.0f32; 4]; 3];
    let mut ind_mtx_r1 = [[0.0f32; 4]; 3];
    for i in 0..3 {
        let m = st.ind_mtx[i];
        let scale = (m.scale_exp as f32).exp2();
        ind_mtx_r0[i] = [m.offset[0][0], m.offset[0][1], m.offset[0][2], scale];
        ind_mtx_r1[i] = [m.offset[1][0], m.offset[1][1], m.offset[1][2], 0.0];
    }

    let ztex_packed = (st.z_tex_op & 0xF) | ((st.z_tex_fmt & 0xFF) << 4);
    let ind_meta = [st.num_ind_stages as u32, ztex_packed, st.z_tex_bias, 0];

    let mut tev_reg = [[0i32; 4]; 4];
    for i in 0..4 {
        let c = st.tev_colors[i];
        tev_reg[i] = [c.r as i32, c.g as i32, c.b as i32, c.a as i32];
    }

    let mut tev_kcolor = [[0i32; 4]; 4];
    for i in 0..4 {
        let c = st.tev_kcolors[i];
        tev_kcolor[i] = [c.r as i32, c.g as i32, c.b as i32, c.a as i32];
    }

    let mut swap_table = [[0u32; 4]; 4];
    for i in 0..4 {
        let sw = st.tev_swap_table[i];
        swap_table[i] = [sw[0] as u32, sw[1] as u32, sw[2] as u32, sw[3] as u32];
    }

    let mut stage_a = [[0u32; 4]; 16];
    let mut stage_b = [[0u32; 4]; 16];
    let nstages = (st.num_tev_stages as usize).clamp(1, 16);
    for s in 0..nstages {
        let ts = &st.tev_stages[s];
        let ci = (ts.color_in[0] & 0xFF)
            | ((ts.color_in[1] & 0xFF) << 8)
            | ((ts.color_in[2] & 0xFF) << 16)
            | ((ts.color_in[3] & 0xFF) << 24);
        let ai = (ts.alpha_in[0] & 0xFF)
            | ((ts.alpha_in[1] & 0xFF) << 8)
            | ((ts.alpha_in[2] & 0xFF) << 16)
            | ((ts.alpha_in[3] & 0xFF) << 24);
        let ops = (ts.color_op & 0xF)
            | ((ts.color_bias & 3) << 4)
            | ((ts.color_scale & 3) << 6)
            | ((ts.color_clamp as u32) << 8)
            | ((ts.color_out_reg & 3) << 9)
            | ((ts.alpha_op & 0xF) << 12)
            | ((ts.alpha_bias & 3) << 16)
            | ((ts.alpha_scale & 3) << 18)
            | ((ts.alpha_clamp as u32) << 20)
            | ((ts.alpha_out_reg & 3) << 21);
        let order = (ts.tex_coord & 0xFF)
            | ((ts.tex_map & 0xFF) << 8)
            | ((ts.channel & 0xFF) << 16)
            | ((ts.ras_swap & 3) << 24)
            | ((ts.tex_swap & 3) << 26);
        let ind_p = (ts.ind_stage & 3)
            | ((ts.ind_format & 3) << 2)
            | ((ts.ind_bias & 7) << 4)
            | ((ts.ind_alpha_sel & 3) << 7)
            | ((ts.ind_mtx & 15) << 9)
            | ((ts.ind_wrap_s & 7) << 13)
            | ((ts.ind_wrap_t & 7) << 16)
            | ((ts.ind_add_prev as u32) << 19);
        stage_a[s] = [ci, ai, ops, order];
        stage_b[s] = [(ts.kcolor_sel & 0xFF) | ((ts.kalpha_sel & 0xFF) << 8), ind_p, 0, 0];
    }

    let mut tex_size = [[1.0f32, 1.0, 1.0, 1.0]; 8];
    for i in 0..8 {
        if let Some(t) = st.tex_maps[i] {
            let w = (t.width as f32).max(1.0);
            let h = (t.height as f32).max(1.0);
            tex_size[i] = [1.0 / w, 1.0 / h, w, h];
        }
    }

    let dst_alpha_meta = (st.dst_alpha_enable as u32) | ((st.dst_alpha_val as u32) << 8);

    FsTev {
        meta: [nstages as u32, acmp_packed, fog_meta, dst_alpha_meta],
        tev_reg,
        tev_kcolor,
        swap_table,
        fog_params,
        fog_color: [
            st.fog.color.r as f32,
            st.fog.color.g as f32,
            st.fog.color.b as f32,
            640.0 / (efb_w.max(1) as f32),
        ],
        fog_range_k,
        ind_meta,
        ind_order,
        ind_mtx_r0,
        ind_mtx_r1,
        stage_a,
        stage_b,
        tex_size,
    }
}

fn pack_sampler_key(t: &TexObjRepr) -> u32 {
    let max_lod = if t.mipmap != 0 {
        (t.max_lod.clamp(0.0, 15.0).round() as u32) & 0xF
    } else {
        0
    };
    let min_lod = if t.mipmap != 0 {
        (t.min_lod.clamp(0.0, 15.0).round() as u32) & 0xF
    } else {
        0
    };
    ((t.wrap_s as u32) & 3)
        | (((t.wrap_t as u32) & 3) << 2)
        | (((t.min_filt as u32) & 7) << 4)
        | (((t.mag_filt as u32) & 1) << 7)
        | (((t.max_aniso as u32) & 3) << 8)
        | (min_lod << 10)
        | (max_lod << 14)
}

fn pack_pipeline_key(st: &GxState, force_no_cull: bool) -> u32 {
    let cull = if force_no_cull { 0 } else { st.cull_mode & 3 };
    let use_ztex = (st.z_tex_op != 0) as u32;
    cull
        | ((st.z_mode.compare_enable as u32) << 2)
        | ((st.z_mode.func & 7) << 3)
        | ((st.z_mode.update_enable as u32) << 6)
        | ((st.blend.ty & 3) << 7)
        | ((st.blend.src_factor & 7) << 9)
        | ((st.blend.dst_factor & 7) << 12)
        | ((st.color_update as u32) << 15)
        | ((st.alpha_update as u32) << 16)
        | (use_ztex << 19)
}

fn make_gpu_vertex(v: &DecodedVertex, mtx_flags: u32, screen_off: [f32; 2]) -> GpuVertex {
    let tm0 = (v.tex_mtx_idx[0] as u32)
        | ((v.tex_mtx_idx[1] as u32) << 8)
        | ((v.tex_mtx_idx[2] as u32) << 16)
        | ((v.tex_mtx_idx[3] as u32) << 24);
    let tm1 = (v.tex_mtx_idx[4] as u32)
        | ((v.tex_mtx_idx[5] as u32) << 8)
        | ((v.tex_mtx_idx[6] as u32) << 16)
        | ((v.tex_mtx_idx[7] as u32) << 24);
    GpuVertex {
        pos: v.pos,
        nrm: v.nrm,
        clr0: v.clr[0],
        clr1: v.clr[1],
        uv01: [v.tex[0][0], v.tex[0][1], v.tex[1][0], v.tex[1][1]],
        uv23: [v.tex[2][0], v.tex[2][1], v.tex[3][0], v.tex[3][1]],
        uv45: [v.tex[4][0], v.tex[4][1], v.tex[5][0], v.tex[5][1]],
        uv67: [v.tex[6][0], v.tex[6][1], v.tex[7][0], v.tex[7][1]],
        mtx: [v.pn_mtx_idx as u32, tm0, tm1, mtx_flags],
        binrm: v.binrm,
        tangent: v.tangent,
        screen_off,
    }
}

fn transform_to_ndc(st: &GxState, proj: &[[f32; 4]; 4], v: &DecodedVertex, has_pn: bool) -> [f32; 2] {
    let slot = if has_pn {
        ((v.pn_mtx_idx as usize) / 3).min(9)
    } else {
        ((st.current_mtx as usize) / 3).min(9)
    };
    let m = &st.pos_mtx[slot];
    let p = v.pos;
    let mx = m[0][0] * p[0] + m[0][1] * p[1] + m[0][2] * p[2] + m[0][3];
    let my = m[1][0] * p[0] + m[1][1] * p[1] + m[1][2] * p[2] + m[1][3];
    let mz = m[2][0] * p[0] + m[2][1] * p[1] + m[2][2] * p[2] + m[2][3];
    // proj is column-major
    let cx = proj[0][0] * mx + proj[1][0] * my + proj[2][0] * mz + proj[3][0];
    let cy = proj[0][1] * mx + proj[1][1] * my + proj[2][1] * mz + proj[3][1];
    let cw = proj[0][3] * mx + proj[1][3] * my + proj[2][3] * mz + proj[3][3];
    if cw.abs() > 1e-6 {
        [cx / cw, cy / cw]
    } else {
        [cx, cy]
    }
}

/// Record a decoded primitive draw into the current frame command list.
pub unsafe fn record_draw(st: &GxState, prim: u8, verts: &[DecodedVertex]) {
    let is_line_or_point = matches!(prim, GX_LINES | GX_LINESTRIP | GX_POINTS);
    if verts.is_empty() || (!is_line_or_point && st.cull_mode == 3 /* GX_CULL_ALL */) {
        return;
    }
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    let Some(r) = guard.as_mut() else {
        return;
    };
    if !r.active {
        return;
    }

    let first_idx = r.indices.len() as u32;

    // Build mtx flags mask from current VCD
    let has_pn = st.vcd[GX_VA_PNMTXIDX as usize] != GX_NONE;
    let mut mtx_flags = 0u32;
    if has_pn {
        mtx_flags |= 1;
    }
    for i in 0..8 {
        if st.vcd[GX_VA_TEX0MTXIDX as usize + i] != GX_NONE {
            mtx_flags |= 1 << (1 + i);
        }
    }

    if prim == GX_POINTS {
        let vp_w = st.vp_wd.abs().max(1.0);
        let vp_h = st.vp_ht.abs().max(1.0);
        let size_px = (st.point_size.max(1) as f32) / 6.0;
        let hx = size_px / vp_w;
        let hy = size_px / vp_h;
        r.verts.reserve(verts.len() * 4);
        r.indices.reserve(verts.len() * 6);
        for v in verts {
            let b = r.verts.len() as u32;
            r.verts.push(make_gpu_vertex(v, mtx_flags, [-hx, hy]));
            r.verts.push(make_gpu_vertex(v, mtx_flags | (1 << 9), [hx, hy]));
            r.verts.push(make_gpu_vertex(v, mtx_flags | (1 << 9) | (1 << 10), [hx, -hy]));
            r.verts.push(make_gpu_vertex(v, mtx_flags | (1 << 10), [-hx, -hy]));
            r.indices.extend_from_slice(&[b, b + 1, b + 2, b, b + 2, b + 3]);
        }
    } else if prim == GX_LINES || prim == GX_LINESTRIP {
        let vp_w = st.vp_wd.abs().max(1.0);
        let vp_h = st.vp_ht.abs().max(1.0);
        let hw_px = (st.line_width.max(1) as f32) / 12.0;
        let proj = build_projection_col_major(st, r.widescreen_scale_x);
        let segs = if prim == GX_LINES {
            verts.len() / 2
        } else {
            verts.len().saturating_sub(1)
        };
        r.verts.reserve(segs * 4);
        r.indices.reserve(segs * 6);
        let mut emit_seg = |v0: &DecodedVertex, v1: &DecodedVertex| {
            let p0 = transform_to_ndc(st, &proj, v0, has_pn);
            let p1 = transform_to_ndc(st, &proj, v1, has_pn);
            let dx = (p1[0] - p0[0]) * vp_w * 0.5;
            let dy = (p1[1] - p0[1]) * vp_h * 0.5;
            let len = (dx * dx + dy * dy).sqrt();
            let (nx, ny) = if len > 1e-5 { (-dy / len, dx / len) } else { (0.0, 1.0) };
            let ox = nx * hw_px * (2.0 / vp_w);
            let oy = ny * hw_px * (2.0 / vp_h);
            let b = r.verts.len() as u32;
            r.verts.push(make_gpu_vertex(v0, mtx_flags, [-ox, -oy]));
            r.verts.push(make_gpu_vertex(v0, mtx_flags | (1 << 10), [ox, oy]));
            r.verts.push(make_gpu_vertex(v1, mtx_flags | (1 << 10), [ox, oy]));
            r.verts.push(make_gpu_vertex(v1, mtx_flags, [-ox, -oy]));
            r.indices.extend_from_slice(&[b, b + 1, b + 2, b, b + 2, b + 3]);
        };
        if prim == GX_LINES {
            for i in 0..segs {
                emit_seg(&verts[i * 2], &verts[i * 2 + 1]);
            }
        } else {
            for i in 0..segs {
                emit_seg(&verts[i], &verts[i + 1]);
            }
        }
    } else {
        let base_v = r.verts.len() as u32;
        r.verts.reserve(verts.len());
        for v in verts {
            r.verts.push(make_gpu_vertex(v, mtx_flags, [0.0, 0.0]));
        }

        let n = verts.len() as u32;
        match prim {
            GX_TRIANGLES => {
                let tri_n = n - (n % 3);
                r.indices.reserve(tri_n as usize);
                for i in 0..tri_n {
                    r.indices.push(base_v + i);
                }
            }
            GX_QUADS => {
                let quads = n / 4;
                r.indices.reserve((quads * 6) as usize);
                for q in 0..quads {
                    let b = base_v + q * 4;
                    r.indices.extend_from_slice(&[b, b + 1, b + 2, b + 2, b + 3, b]);
                }
            }
            GX_TRIANGLESTRIP => {
                if n >= 3 {
                    r.indices.reserve(((n - 2) * 3) as usize);
                    r.indices.extend_from_slice(&[base_v, base_v + 1, base_v + 2]);
                    for i in 3..n {
                        let idx = base_v + i;
                        if (i & 1) == 0 {
                            r.indices.extend_from_slice(&[idx - 2, idx - 1, idx]);
                        } else {
                            r.indices.extend_from_slice(&[idx - 1, idx - 2, idx]);
                        }
                    }
                }
            }
            GX_TRIANGLEFAN => {
                if n >= 3 {
                    r.indices.reserve(((n - 2) * 3) as usize);
                    for i in 2..n {
                        r.indices.extend_from_slice(&[base_v, base_v + i - 1, base_v + i]);
                    }
                }
            }
            _ => {}
        }
    }

    let index_count = (r.indices.len() as u32) - first_idx;
    if index_count == 0 {
        return;
    }

    // Resolve textures referenced by active TEV stages and indirect stages
    let mut used_maps = 0u8;
    let nstages = (st.num_tev_stages as usize).clamp(1, 16);
    for s in 0..nstages {
        let m = st.tev_stages[s].tex_map;
        if m < 8 {
            used_maps |= 1 << m;
        }
    }
    let nind = (st.num_ind_stages as usize).min(4);
    for i in 0..nind {
        let m = st.ind_order[i].tex_map;
        if m < 8 {
            used_maps |= 1 << m;
        }
    }

    let mut tex_ids = [0u32; 8];
    let mut sampler_keys = [0u32; 8];
    let gpu = r.gpu;
    let frame = r.submit_index;
    for i in 0..8 {
        if (used_maps & (1 << i)) == 0 {
            continue;
        }
        if let Some(tex_obj) = st.tex_maps[i] {
            tex_ids[i] = unsafe {
                r.tex_cache
                    .resolve(gpu, &tex_obj, &st.tluts, st.tex_invalidate_epoch, frame)
            };
            sampler_keys[i] = pack_sampler_key(&tex_obj);
        }
    }

    let ws_x = r.widescreen_scale_x;
    let ws_bits = ws_x.to_bits();
    let prim_kind = match prim {
        GX_POINTS => 2u8,
        GX_LINES | GX_LINESTRIP => 1u8,
        _ => 0u8,
    };
    let vsg_idx = if r.last_vs_gen == st.vs_gen
        && r.last_vs_prim_kind == prim_kind
        && r.last_vs_ws_bits == ws_bits
    {
        r.last_vsg_idx
    } else {
        let idx = r.push_vs_globals(pack_vs_globals(st, prim, ws_x));
        r.last_vs_gen = st.vs_gen;
        r.last_vs_prim_kind = prim_kind;
        r.last_vs_ws_bits = ws_bits;
        r.last_vsg_idx = idx;
        idx
    };
    let vsl_idx = if r.last_lights_gen == st.lights_gen {
        r.last_vsl_idx
    } else {
        let idx = r.push_vs_lights(pack_vs_lights(st));
        r.last_lights_gen = st.lights_gen;
        r.last_vsl_idx = idx;
        idx
    };
    let efb_w = r.cur_efb_w;
    let fst_idx = if r.last_fs_gen == st.fs_gen && r.last_fs_efb_w == efb_w {
        r.last_fst_idx
    } else {
        let idx = r.push_fs_tev(pack_fs_tev(st, efb_w));
        r.last_fs_gen = st.fs_gen;
        r.last_fs_efb_w = efb_w;
        r.last_fst_idx = idx;
        idx
    };

    let op = TggFrameOp {
        kind: TGG_OP_DRAW,
        pipeline_key: pack_pipeline_key(st, is_line_or_point),
        first_index: first_idx,
        index_count,
        vp_x: st.vp_left,
        vp_y: st.vp_top,
        vp_w: st.vp_wd,
        vp_h: st.vp_ht,
        vp_min_z: st.vp_near_z,
        vp_max_z: st.vp_far_z,
        sc_x: st.scissor.left as i32,
        sc_y: st.scissor.top as i32,
        sc_w: st.scissor.wd as i32,
        sc_h: st.scissor.ht as i32,
        tex_ids,
        sampler_keys,
        vs_globals_idx: vsg_idx,
        vs_lights_idx: vsl_idx,
        fs_tev_idx: fst_idx,
        ..Default::default()
    };
    r.ops.push(op);
}

pub fn record_copy_disp(st: &GxState, clear: bool) {
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    let Some(r) = guard.as_mut() else {
        return;
    };
    if !r.active {
        return;
    }
    let clear_flags = (clear as u32)
        | ((st.color_update as u32) << 1)
        | ((st.alpha_update as u32) << 2)
        | ((st.z_mode.update_enable as u32) << 3);
    let c = st.copy_clear_color;
    let op = TggFrameOp {
        kind: TGG_OP_COPY_DISP,
        src_x: st.disp_copy_src.left as u32,
        src_y: st.disp_copy_src.top as u32,
        src_w: st.disp_copy_src.wd as u32,
        src_h: st.disp_copy_src.ht as u32,
        clear_flags,
        clear_rgba: [
            c.r as f32 / 255.0,
            c.g as f32 / 255.0,
            c.b as f32 / 255.0,
            c.a as f32 / 255.0,
        ],
        clear_z: ((st.copy_clear_z & 0x00FF_FFFF) as f32) / 16777215.0,
        ..Default::default()
    };
    r.ops.push(op);
}

pub fn record_copy_tex(st: &GxState, dest: *mut c_void, clear: bool) {
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    let Some(r) = guard.as_mut() else {
        return;
    };
    if !r.active {
        return;
    }
    let logical_w = if st.tex_copy_dst.0 > 0 {
        st.tex_copy_dst.0 as u32
    } else {
        st.tex_copy_src.wd as u32
    };
    let logical_h = if st.tex_copy_dst.1 > 0 {
        st.tex_copy_dst.1 as u32
    } else {
        st.tex_copy_src.ht as u32
    };
    // Scale EFB copies (FoD mirror, Pokemon Stadium jumbotron, HSD shadows) with internal res
    let copy_scale = r.cur_efb_scale.max(1);
    let dst_w = (logical_w.saturating_mul(copy_scale)).min(2048);
    let dst_h = (logical_h.saturating_mul(copy_scale)).min(2048);
    let gpu = r.gpu;
    let frame = r.submit_index;
    let dst_tex_id = if !dest.is_null() && dst_w > 0 && dst_h > 0 {
        r.tex_cache
            .get_or_create_efb_copy(gpu, dest as usize, dst_w, dst_h, frame)
    } else {
        0
    };

    let clear_flags = (clear as u32)
        | ((st.color_update as u32) << 1)
        | ((st.alpha_update as u32) << 2)
        | ((st.z_mode.update_enable as u32) << 3);
    let c = st.copy_clear_color;
    let op = TggFrameOp {
        kind: TGG_OP_COPY_TEX,
        dst_tex_id,
        dst_fmt: st.tex_copy_dst.2,
        src_x: st.tex_copy_src.left as u32,
        src_y: st.tex_copy_src.top as u32,
        src_w: st.tex_copy_src.wd as u32,
        src_h: st.tex_copy_src.ht as u32,
        dst_w,
        dst_h,
        clear_flags,
        clear_rgba: [
            c.r as f32 / 255.0,
            c.g as f32 / 255.0,
            c.b as f32 / 255.0,
            c.a as f32 / 255.0,
        ],
        clear_z: ((st.copy_clear_z & 0x00FF_FFFF) as f32) / 16777215.0,
        ..Default::default()
    };
    r.ops.push(op);
}

fn write_ppm(path: &PathBuf, w: u32, h: u32, rgba: &[u8]) {
    if let Some(parent) = path.parent() {
        let _ = std::fs::create_dir_all(parent);
    }
    let Ok(mut f) = File::create(path) else {
        return;
    };
    let _ = write!(f, "P6\n{} {}\n255\n", w, h);
    let mut rgb = Vec::with_capacity((w * h * 3) as usize);
    for px in rgba.chunks_exact(4) {
        rgb.push(px[0]);
        rgb.push(px[1]);
        rgb.push(px[2]);
    }
    let _ = f.write_all(&rgb);
}

// ---------------------------------------------------------------------------
// C lifecycle hooks called by host/main.c and host/sdk/vi.c
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_init(
    sdl_window: *mut c_void,
    headless: bool,
    allow_cpu: bool,
) {
    let want_offscreen = std::env::var_os("TGG_OWN_SHOT_DIR").is_some();
    if headless && !want_offscreen {
        return;
    }

    let cfg = TggGpuConfig {
        debug: std::env::var_os("TGG_GFX_DEBUG").is_some(),
        allow_cpu_adapter: allow_cpu || want_offscreen,
        preferred_driver: std::ptr::null(),
    };

    let gpu = unsafe { tgg_gpu_create(&cfg) };
    if gpu.is_null() {
        eprintln!("tgg-gfx: failed to create SDL3 GPU device; falling back to null renderer");
        return;
    }

    let drv = unsafe { CStr::from_ptr(tgg_gpu_driver_name(gpu)) }.to_string_lossy();
    let mut has_window = false;
    if !headless && !sdl_window.is_null() {
        has_window = unsafe { tgg_gpu_claim_window(gpu, sdl_window) };
    }
    eprintln!(
        "tgg-gfx: initialized SDL3 GPU driver={} window={}",
        drv, has_window
    );

    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    *guard = Some(Renderer::new(gpu, has_window));
    RENDERER_ACTIVE.store(true, Ordering::Release);
    RENDERER_UNSHOWN.store(false, Ordering::Release);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_set_unshown(unshown: bool) {
    RENDERER_UNSHOWN.store(unshown, Ordering::Release);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_begin_frame() {
    RENDERER_UNSHOWN.store(false, Ordering::Release);
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(r) = guard.as_mut() {
        r.reset_frame();
        r.refresh_efb_size();
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_end_frame(shown: bool) {
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    let Some(r) = guard.as_mut() else {
        return;
    };
    if !r.active {
        return;
    }

    // Unshown rollback re-run frame: skip GPU submission completely unless it
    // contains a GXCopyTex; when it does, truncate ops right after the last
    // GXCopyTex so one-shot EFB grabs survive fast-forward with minimal work.
    if !shown {
        if let Some(last_copy) = r.ops.iter().rposition(|o| o.kind == TGG_OP_COPY_TEX) {
            r.ops.truncate(last_copy + 1);
        } else {
            r.reset_frame();
            return;
        }
    } else {
        r.shown_frame_index += 1;
    }

    r.submit_index += 1;
    let submit_idx = r.submit_index;
    let shown_idx = r.shown_frame_index;
    let efb_w = r.cur_efb_w;
    let efb_h = r.cur_efb_h;

    let want_shot = shown
        && r.shot_dir.is_some()
        && r.shot_frames.binary_search(&shown_idx).is_ok();
    let readback_ptr = if want_shot {
        r.readback_buf.resize((efb_w * efb_h * 4) as usize, 0);
        r.readback_buf.as_mut_ptr()
    } else {
        std::ptr::null_mut()
    };

    let submit = TggFrameSubmit {
        verts: r.verts.as_ptr().cast(),
        vert_count: r.verts.len() as u32,
        vert_stride: std::mem::size_of::<GpuVertex>() as u32,
        indices: r.indices.as_ptr(),
        index_count: r.indices.len() as u32,
        ops: r.ops.as_ptr(),
        op_count: r.ops.len() as u32,
        vs_globals: r.vs_globals.as_ptr().cast(),
        vs_globals_stride: std::mem::size_of::<VsGlobals>() as u32,
        vs_lights: r.vs_lights.as_ptr().cast(),
        vs_lights_stride: std::mem::size_of::<VsLights>() as u32,
        fs_tev: r.fs_tev.as_ptr().cast(),
        fs_tev_stride: std::mem::size_of::<FsTev>() as u32,
        ui2d_verts: r.ui2d.verts.as_ptr().cast(),
        ui2d_vert_count: r.ui2d.verts.len() as u32,
        ui2d_vert_stride: std::mem::size_of::<Ui2dVertex>() as u32,
        ui2d_ops: r.ui2d.ops.as_ptr(),
        ui2d_op_count: r.ui2d.ops.len() as u32,
        ui2d_left: r.ui2d.left,
        ui2d_right: r.ui2d.right,
        efb_w,
        efb_h,
        present: shown && r.has_window,
        readback_rgba: readback_ptr,
    };

    unsafe { tgg_gpu_submit_frame(r.gpu, &submit) };

    if want_shot {
        if let Some(dir) = &r.shot_dir {
            let p = dir.join(format!("frame_{:05}.ppm", shown_idx));
            write_ppm(&p, efb_w, efb_h, &r.readback_buf);
            eprintln!("tgg-gfx: captured {} ({}x{})", p.display(), efb_w, efb_h);
        }
    }

    let gpu = r.gpu;
    r.tex_cache.sweep_stale(gpu, submit_idx);
    r.reset_frame();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_shutdown() {
    RENDERER_ACTIVE.store(false, Ordering::Release);
    RENDERER_UNSHOWN.store(false, Ordering::Release);
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(mut r) = guard.take() {
        r.ui2d.destroy(r.gpu);
        r.tex_cache.clear(r.gpu);
        if !r.gpu.is_null() {
            unsafe {
                tgg_gpu_release_window(r.gpu);
                tgg_gpu_destroy(r.gpu);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// M5 Native-res 2D UI C FFI (called by host/draw.c)
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_bounds(out_left: *mut f32, out_right: *mut f32) {
    let guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    let (left, right) = guard
        .as_ref()
        .map(|r| r.compute_ui2d_bounds())
        .unwrap_or((0.0, 640.0));
    if !out_left.is_null() {
        unsafe { *out_left = left };
    }
    if !out_right.is_null() {
        unsafe { *out_right = right };
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_begin(out_left: *mut f32, out_right: *mut f32) {
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    let (left, right) = if let Some(r) = guard.as_mut() {
        let b = r.compute_ui2d_bounds();
        r.ui2d.reset_frame();
        r.ui2d.set_bounds(b.0, b.1);
        b
    } else {
        (0.0, 640.0)
    };
    if !out_left.is_null() {
        unsafe { *out_left = left };
    }
    if !out_right.is_null() {
        unsafe { *out_right = right };
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_end() {
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(r) = guard.as_mut() {
        r.ui2d.set_clip(false, 0.0, 0.0, 0.0, 0.0);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_ui2d_clip(enabled: bool, x: f32, y: f32, w: f32, h: f32) {
    if !is_active() {
        return;
    }
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(r) = guard.as_mut() {
        r.ui2d.set_clip(enabled, x, y, w, h);
    }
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
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(ren) = guard.as_mut() {
        ren.ui2d.push_tri(x0, y0, x1, y1, x2, y2, r, g, b, a);
    }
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
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(ren) = guard.as_mut() {
        ren.ui2d.push_circle(cx, cy, radius, r, g, b, a);
    }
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
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(ren) = guard.as_mut() {
        ren.ui2d.push_circle_outline(cx, cy, radius, width, r, g, b, a);
    }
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
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(ren) = guard.as_mut() {
        let gpu = ren.gpu;
        unsafe {
            ren.ui2d
                .push_glyph(gpu, glyph_idx, atlas_base, glyph_count, x, y, w, h, r, g, b, a);
        }
    }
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
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(ren) = guard.as_mut() {
        let gpu = ren.gpu;
        let frame = ren.submit_index;
        unsafe {
            ren.ui2d.push_image(
                gpu,
                &mut ren.tex_cache,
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
}
