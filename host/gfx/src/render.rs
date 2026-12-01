// SPDX-License-Identifier: GPL-3.0-or-later
//! Frame recorder and SDL3 GPU submission bridge for `host/gfx`.

use std::ffi::{c_char, c_void, CStr, CString};
use std::fs::File;
use std::io::Write;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;

pub use crate::gpu_ffi::{tgg_gpu_tex_create, tgg_gpu_tex_destroy, tgg_gpu_tex_upload, TggGpu};
use crate::gpu_ffi::{
    tgg_gpu_claim_window, tgg_gpu_create, tgg_gpu_destroy, tgg_gpu_driver_name,
    tgg_gpu_get_window_pixel_size, tgg_gpu_init_resources, tgg_gpu_release_window,
    tgg_gpu_show_fatal_error, tgg_gpu_submit_frame, FsTev, GpuVertex, TggFrameOp, TggFrameSubmit,
    TggGpuConfig, VsGlobals, VsLights, TGG_OP_COPY_DISP, TGG_OP_COPY_TEX, TGG_OP_DRAW,
};
use crate::pack::{
    build_projection_col_major, make_gpu_vertex, pack_fs_tev, pack_pipeline_key, pack_sampler_key,
    pack_vs_globals, pack_vs_lights, transform_to_ndc,
};
use crate::state::{DecodedVertex, GxState};
use crate::tex::TexCache;
use crate::types::*;
use crate::ui2d::{Ui2dBatch, Ui2dVertex};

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
    lp_scratch: Vec<GpuVertex>,
    ops: Vec<TggFrameOp>,
    vs_globals: Vec<VsGlobals>,
    vs_lights: Vec<VsLights>,
    fs_tev: Vec<FsTev>,
    ui2d: Ui2dBatch,

    // Per-frame dirty-generation cache to skip redundant uniform packing and tex lookups
    last_vs_gen: u64,
    last_vs_prim_kind: u8,
    last_vs_ws_bits: u32,
    last_vsg_idx: u32,
    last_lights_gen: u64,
    last_vsl_idx: u32,
    last_fs_gen: u64,
    last_fs_efb_w: u32,
    last_fst_idx: u32,
    last_tex_fs_gen: u64,
    last_tex_epoch: u64,
    last_tex_ids: [u32; 8],
    last_sampler_keys: [u32; 8],

    // Optional automated screenshot capture (TGG_OWN_SHOT_DIR + TGG_OWN_SHOT_FRAMES)
    shot_dir: Option<PathBuf>,
    shot_frames: Vec<u64>,
    readback_buf: Vec<u8>,
    submit_failed_logged: bool,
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
            lp_scratch: Vec::with_capacity(4096),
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
            last_tex_fs_gen: 0,
            last_tex_epoch: 0,
            last_tex_ids: [0; 8],
            last_sampler_keys: [0; 8],
            shot_dir,
            shot_frames,
            readback_buf: Vec::new(),
            submit_failed_logged: false,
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
        // Window minimized or occluded (0x0): keep last valid EFB dimensions.
        if self.has_window && (!got_win || win_w == 0 || win_h == 0) && self.cur_efb_w > 0 && self.cur_efb_h > 0 {
            return;
        }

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
        self.last_tex_fs_gen = 0;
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

fn emit_prim_indices(prim: u8, base_v: u32, n: u32, indices: &mut Vec<u32>) {
    match prim {
        GX_TRIANGLES => {
            let tri_n = n - (n % 3);
            indices.reserve(tri_n as usize);
            for i in 0..tri_n {
                indices.push(base_v + i);
            }
        }
        GX_QUADS => {
            let quads = n / 4;
            indices.reserve((quads * 6) as usize);
            for q in 0..quads {
                let b = base_v + q * 4;
                indices.extend_from_slice(&[b, b + 1, b + 2, b + 2, b + 3, b]);
            }
        }
        GX_TRIANGLESTRIP => {
            if n >= 3 {
                indices.reserve(((n - 2) * 3) as usize);
                indices.extend_from_slice(&[base_v, base_v + 1, base_v + 2]);
                for i in 3..n {
                    let idx = base_v + i;
                    if (i & 1) == 0 {
                        indices.extend_from_slice(&[idx - 2, idx - 1, idx]);
                    } else {
                        indices.extend_from_slice(&[idx - 1, idx - 2, idx]);
                    }
                }
            }
        }
        GX_TRIANGLEFAN => {
            if n >= 3 {
                indices.reserve(((n - 2) * 3) as usize);
                for i in 2..n {
                    indices.extend_from_slice(&[base_v, base_v + i - 1, base_v + i]);
                }
            }
        }
        _ => {}
    }
}

#[inline]
fn transform_gpu_vert_to_ndc(
    st: &GxState,
    proj: &[[f32; 4]; 4],
    v: &GpuVertex,
    has_pn: bool,
) -> [f32; 2] {
    let slot = if has_pn {
        ((v.mtx[0] as usize) / 3).min(9)
    } else {
        ((st.current_mtx as usize) / 3).min(9)
    };
    let m = &st.pos_mtx[slot];
    let p = v.pos;
    let mx = m[0][0] * p[0] + m[0][1] * p[1] + m[0][2] * p[2] + m[0][3];
    let my = m[1][0] * p[0] + m[1][1] * p[1] + m[1][2] * p[2] + m[1][3];
    let mz = m[2][0] * p[0] + m[2][1] * p[1] + m[2][2] * p[2] + m[2][3];
    let cx = proj[0][0] * mx + proj[1][0] * my + proj[2][0] * mz + proj[3][0];
    let cy = proj[0][1] * mx + proj[1][1] * my + proj[2][1] * mz + proj[3][1];
    let cw = proj[0][3] * mx + proj[1][3] * my + proj[2][3] * mz + proj[3][3];
    if cw.abs() > 1e-6 {
        [cx / cw, cy / cw]
    } else {
        [cx, cy]
    }
}

impl Renderer {
    fn expand_gpu_line_or_point(&mut self, st: &GxState, prim: u8) {
        let count = self.lp_scratch.len();
        if count == 0 {
            return;
        }
        if prim == GX_POINTS {
            let vp_w = st.vp_wd.abs().max(1.0);
            let vp_h = st.vp_ht.abs().max(1.0);
            let size_px = (st.point_size.max(1) as f32) / 6.0;
            let hx = size_px / vp_w;
            let hy = size_px / vp_h;
            self.verts.reserve(count * 4);
            self.indices.reserve(count * 6);
            for i in 0..count {
                let mut v0 = self.lp_scratch[i];
                let flags = v0.mtx[3];
                let b = self.verts.len() as u32;
                v0.screen_off = [-hx, hy];
                self.verts.push(v0);
                let mut v1 = v0;
                v1.mtx[3] = flags | (1 << 9);
                v1.screen_off = [hx, hy];
                self.verts.push(v1);
                let mut v2 = v0;
                v2.mtx[3] = flags | (1 << 9) | (1 << 10);
                v2.screen_off = [hx, -hy];
                self.verts.push(v2);
                let mut v3 = v0;
                v3.mtx[3] = flags | (1 << 10);
                v3.screen_off = [-hx, -hy];
                self.verts.push(v3);
                self.indices.extend_from_slice(&[b, b + 1, b + 2, b, b + 2, b + 3]);
            }
        } else {
            let has_pn = st.vcd[GX_VA_PNMTXIDX as usize] != GX_NONE;
            let vp_w = st.vp_wd.abs().max(1.0);
            let vp_h = st.vp_ht.abs().max(1.0);
            let hw_px = (st.line_width.max(1) as f32) / 12.0;
            let proj = build_projection_col_major(st, self.widescreen_scale_x);
            let segs = if prim == GX_LINES {
                count / 2
            } else {
                count.saturating_sub(1)
            };
            self.verts.reserve(segs * 4);
            self.indices.reserve(segs * 6);
            let scale_x = 2.0 / vp_w;
            let scale_y = 2.0 / vp_h;
            for s in 0..segs {
                let (i0, i1) = if prim == GX_LINES {
                    (s * 2, s * 2 + 1)
                } else {
                    (s, s + 1)
                };
                let mut a = self.lp_scratch[i0];
                let mut c = self.lp_scratch[i1];
                let p0 = transform_gpu_vert_to_ndc(st, &proj, &a, has_pn);
                let p1 = transform_gpu_vert_to_ndc(st, &proj, &c, has_pn);
                let dx = (p1[0] - p0[0]) * vp_w * 0.5;
                let dy = (p1[1] - p0[1]) * vp_h * 0.5;
                let len = (dx * dx + dy * dy).sqrt();
                let (nx, ny) = if len > 1e-5 { (-dy / len, dx / len) } else { (0.0, 1.0) };
                let ox = nx * hw_px * scale_x;
                let oy = ny * hw_px * scale_y;
                let b = self.verts.len() as u32;
                let fa = a.mtx[3];
                let fc = c.mtx[3];
                a.screen_off = [-ox, -oy];
                self.verts.push(a);
                let mut a2 = a;
                a2.mtx[3] = fa | (1 << 10);
                a2.screen_off = [ox, oy];
                self.verts.push(a2);
                let mut c2 = c;
                c2.mtx[3] = fc | (1 << 10);
                c2.screen_off = [ox, oy];
                self.verts.push(c2);
                c.screen_off = [-ox, -oy];
                self.verts.push(c);
                self.indices.extend_from_slice(&[b, b + 1, b + 2, b, b + 2, b + 3]);
            }
        }
    }

    fn expand_line_or_point(&mut self, st: &GxState, prim: u8, verts: &[DecodedVertex]) {
        let has_pn = st.vcd[GX_VA_PNMTXIDX as usize] != GX_NONE;
        let mut mtx_flags = if has_pn { 1u32 } else { 0u32 };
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
            self.verts.reserve(verts.len() * 4);
            self.indices.reserve(verts.len() * 6);
            for v in verts {
                let b = self.verts.len() as u32;
                self.verts.push(make_gpu_vertex(v, mtx_flags, [-hx, hy]));
                self.verts.push(make_gpu_vertex(v, mtx_flags | (1 << 9), [hx, hy]));
                self.verts.push(make_gpu_vertex(v, mtx_flags | (1 << 9) | (1 << 10), [hx, -hy]));
                self.verts.push(make_gpu_vertex(v, mtx_flags | (1 << 10), [-hx, -hy]));
                self.indices.extend_from_slice(&[b, b + 1, b + 2, b, b + 2, b + 3]);
            }
        } else {
            let vp_w = st.vp_wd.abs().max(1.0);
            let vp_h = st.vp_ht.abs().max(1.0);
            let hw_px = (st.line_width.max(1) as f32) / 12.0;
            let proj = build_projection_col_major(st, self.widescreen_scale_x);
            let segs = if prim == GX_LINES {
                verts.len() / 2
            } else {
                verts.len().saturating_sub(1)
            };
            self.verts.reserve(segs * 4);
            self.indices.reserve(segs * 6);
            let mut emit_seg = |v0: &DecodedVertex, v1: &DecodedVertex| {
                let p0 = transform_to_ndc(st, &proj, v0, has_pn);
                let p1 = transform_to_ndc(st, &proj, v1, has_pn);
                let dx = (p1[0] - p0[0]) * vp_w * 0.5;
                let dy = (p1[1] - p0[1]) * vp_h * 0.5;
                let len = (dx * dx + dy * dy).sqrt();
                let (nx, ny) = if len > 1e-5 { (-dy / len, dx / len) } else { (0.0, 1.0) };
                let ox = nx * hw_px * (2.0 / vp_w);
                let oy = ny * hw_px * (2.0 / vp_h);
                let b = self.verts.len() as u32;
                self.verts.push(make_gpu_vertex(v0, mtx_flags, [-ox, -oy]));
                self.verts.push(make_gpu_vertex(v0, mtx_flags | (1 << 10), [ox, oy]));
                self.verts.push(make_gpu_vertex(v1, mtx_flags | (1 << 10), [ox, oy]));
                self.verts.push(make_gpu_vertex(v1, mtx_flags, [-ox, -oy]));
                self.indices.extend_from_slice(&[b, b + 1, b + 2, b, b + 2, b + 3]);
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
        }
    }

    unsafe fn emit_draw_op(&mut self, st: &GxState, prim: u8, first_idx: u32, index_count: u32) {
        if index_count == 0 {
            return;
        }
        let is_line_or_point = matches!(prim, GX_LINES | GX_LINESTRIP | GX_POINTS);

        // Resolve textures referenced by active TEV stages and indirect stages
        // (skip when neither fs_gen nor tex_invalidate_epoch changed since the last draw).
        let (tex_ids, sampler_keys) = if st.fs_gen != 0
            && self.last_tex_fs_gen == st.fs_gen
            && self.last_tex_epoch == st.tex_invalidate_epoch
        {
            (self.last_tex_ids, self.last_sampler_keys)
        } else {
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

            let mut tids = [0u32; 8];
            let mut skeys = [0u32; 8];
            let gpu = self.gpu;
            let frame = self.submit_index;
            for i in 0..8 {
                if (used_maps & (1 << i)) == 0 {
                    continue;
                }
                if let Some(tex_obj) = st.tex_maps[i] {
                    tids[i] = unsafe {
                        self.tex_cache
                            .resolve(gpu, &tex_obj, &st.tluts, st.tex_invalidate_epoch, frame)
                    };
                    skeys[i] = pack_sampler_key(&tex_obj);
                }
            }
            self.last_tex_fs_gen = st.fs_gen;
            self.last_tex_epoch = st.tex_invalidate_epoch;
            self.last_tex_ids = tids;
            self.last_sampler_keys = skeys;
            (tids, skeys)
        };

        let ws_x = self.widescreen_scale_x;
        let ws_bits = ws_x.to_bits();
        let prim_kind = match prim {
            GX_POINTS => 2u8,
            GX_LINES | GX_LINESTRIP => 1u8,
            _ => 0u8,
        };
        let vsg_idx = if self.last_vs_gen == st.vs_gen
            && self.last_vs_prim_kind == prim_kind
            && self.last_vs_ws_bits == ws_bits
        {
            self.last_vsg_idx
        } else {
            let idx = self.push_vs_globals(pack_vs_globals(st, prim, ws_x));
            self.last_vs_gen = st.vs_gen;
            self.last_vs_prim_kind = prim_kind;
            self.last_vs_ws_bits = ws_bits;
            self.last_vsg_idx = idx;
            idx
        };
        let vsl_idx = if self.last_lights_gen == st.lights_gen {
            self.last_vsl_idx
        } else {
            let idx = self.push_vs_lights(pack_vs_lights(st));
            self.last_lights_gen = st.lights_gen;
            self.last_vsl_idx = idx;
            idx
        };
        let efb_w = self.cur_efb_w;
        let fst_idx = if self.last_fs_gen == st.fs_gen && self.last_fs_efb_w == efb_w {
            self.last_fst_idx
        } else {
            let idx = self.push_fs_tev(pack_fs_tev(st, efb_w));
            self.last_fs_gen = st.fs_gen;
            self.last_fs_efb_w = efb_w;
            self.last_fst_idx = idx;
            idx
        };

        let pipeline_key = pack_pipeline_key(st, is_line_or_point);
        let sc_x = st.scissor.left as i32;
        let sc_y = st.scissor.top as i32;
        let sc_w = st.scissor.wd as i32;
        let sc_h = st.scissor.ht as i32;

        // Coalesce contiguous draws with identical pipeline, uniforms, textures,
        // viewport, and scissor.
        if let Some(prev) = self.ops.last_mut() {
            if prev.kind == TGG_OP_DRAW
                && prev.first_index + prev.index_count == first_idx
                && prev.pipeline_key == pipeline_key
                && prev.vs_globals_idx == vsg_idx
                && prev.vs_lights_idx == vsl_idx
                && prev.fs_tev_idx == fst_idx
                && prev.tex_ids == tex_ids
                && prev.sampler_keys == sampler_keys
                && prev.sc_x == sc_x
                && prev.sc_y == sc_y
                && prev.sc_w == sc_w
                && prev.sc_h == sc_h
                && prev.vp_x.to_bits() == st.vp_left.to_bits()
                && prev.vp_y.to_bits() == st.vp_top.to_bits()
                && prev.vp_w.to_bits() == st.vp_wd.to_bits()
                && prev.vp_h.to_bits() == st.vp_ht.to_bits()
                && prev.vp_min_z.to_bits() == st.vp_near_z.to_bits()
                && prev.vp_max_z.to_bits() == st.vp_far_z.to_bits()
            {
                prev.index_count += index_count;
                return;
            }
        }

        let op = TggFrameOp {
            kind: TGG_OP_DRAW,
            pipeline_key,
            first_index: first_idx,
            index_count,
            vp_x: st.vp_left,
            vp_y: st.vp_top,
            vp_w: st.vp_wd,
            vp_h: st.vp_ht,
            vp_min_z: st.vp_near_z,
            vp_max_z: st.vp_far_z,
            sc_x,
            sc_y,
            sc_w,
            sc_h,
            tex_ids,
            sampler_keys,
            vs_globals_idx: vsg_idx,
            vs_lights_idx: vsl_idx,
            fs_tev_idx: fst_idx,
            ..Default::default()
        };
        self.ops.push(op);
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
    if is_line_or_point {
        r.expand_line_or_point(st, prim, verts);
    } else {
        let has_pn = st.vcd[GX_VA_PNMTXIDX as usize] != GX_NONE;
        let mut mtx_flags = if has_pn { 1u32 } else { 0u32 };
        for i in 0..8 {
            if st.vcd[GX_VA_TEX0MTXIDX as usize + i] != GX_NONE {
                mtx_flags |= 1 << (1 + i);
            }
        }
        let base_v = r.verts.len() as u32;
        r.verts.reserve(verts.len());
        for v in verts {
            r.verts.push(make_gpu_vertex(v, mtx_flags, [0.0, 0.0]));
        }
        emit_prim_indices(prim, base_v, verts.len() as u32, &mut r.indices);
    }
    let index_count = (r.indices.len() as u32) - first_idx;
    unsafe { r.emit_draw_op(st, prim, first_idx, index_count) };
}

/// Record a single immediate-mode vertex stream directly into `r.verts` when possible.
pub unsafe fn record_draw_stream(
    st: &mut GxState,
    prim: u8,
    vtx_fmt: u8,
    nverts: u16,
    stream: &[u8],
) {
    let is_line_or_point = matches!(prim, GX_LINES | GX_LINESTRIP | GX_POINTS);
    if nverts == 0 || (!is_line_or_point && st.cull_mode == 3 /* GX_CULL_ALL */) {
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
    let mut off = 0usize;
    if is_line_or_point {
        r.lp_scratch.clear();
        if !unsafe {
            crate::vtx::decode_into_gpu_verts(st, vtx_fmt, nverts, stream, &mut off, &mut r.lp_scratch)
        } {
            return;
        }
        r.expand_gpu_line_or_point(st, prim);
    } else {
        let base_v = r.verts.len() as u32;
        if !unsafe {
            crate::vtx::decode_into_gpu_verts(st, vtx_fmt, nverts, stream, &mut off, &mut r.verts)
        } {
            return;
        }
        emit_prim_indices(prim, base_v, nverts as u32, &mut r.indices);
    }
    let index_count = (r.indices.len() as u32) - first_idx;
    unsafe { r.emit_draw_op(st, prim, first_idx, index_count) };
}

/// Parse and record an entire GameCube GX display list under a single `RENDERER` lock,
/// decoding vertices straight into `r.verts` and emitting one draw op per contiguous run.
pub unsafe fn record_display_list(st: &mut GxState, list: &[u8]) {
    st.dl_calls_this_frame += 1;
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    let Some(r) = guard.as_mut() else {
        return;
    };
    if !r.active {
        return;
    }

    let mut pos = 0usize;
    let mut tri_first_idx = r.indices.len() as u32;

    while pos < list.len() {
        let cmd = list[pos];
        pos += 1;
        match cmd {
            0x00 | 0x48 => {}
            0x08 => {
                if pos + 5 > list.len() {
                    break;
                }
                pos += 5;
            }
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
            0x20 | 0x28 | 0x30 | 0x38 | 0x61 => {
                if pos + 4 > list.len() {
                    break;
                }
                pos += 4;
            }
            0x80..=0xBF => {
                if pos + 2 > list.len() {
                    break;
                }
                let prim = cmd & 0xF8;
                let vtx_fmt = cmd & 0x07;
                let nverts = u16::from_be_bytes([list[pos], list[pos + 1]]);
                pos += 2;
                st.draws_this_frame += 1;
                let is_line_or_point = matches!(prim, GX_LINES | GX_LINESTRIP | GX_POINTS);
                if is_line_or_point {
                    let pending_tri = (r.indices.len() as u32) - tri_first_idx;
                    if pending_tri > 0 {
                        unsafe { r.emit_draw_op(st, GX_TRIANGLES, tri_first_idx, pending_tri) };
                    }
                    r.lp_scratch.clear();
                    if !unsafe {
                        crate::vtx::decode_into_gpu_verts(
                            st,
                            vtx_fmt,
                            nverts,
                            list,
                            &mut pos,
                            &mut r.lp_scratch,
                        )
                    } {
                        tri_first_idx = r.indices.len() as u32;
                        break;
                    }
                    let lp_first = r.indices.len() as u32;
                    r.expand_gpu_line_or_point(st, prim);
                    let lp_count = (r.indices.len() as u32) - lp_first;
                    unsafe { r.emit_draw_op(st, prim, lp_first, lp_count) };
                    tri_first_idx = r.indices.len() as u32;
                } else if st.cull_mode == 3 {
                    let stride = crate::vtx::stream_vertex_bytes(st, vtx_fmt);
                    let skip = (nverts as usize).saturating_mul(stride);
                    if pos + skip > list.len() {
                        break;
                    }
                    pos += skip;
                } else {
                    let base_v = r.verts.len() as u32;
                    if !unsafe {
                        crate::vtx::decode_into_gpu_verts(
                            st,
                            vtx_fmt,
                            nverts,
                            list,
                            &mut pos,
                            &mut r.verts,
                        )
                    } {
                        break;
                    }
                    emit_prim_indices(prim, base_v, nverts as u32, &mut r.indices);
                }
            }
            _ => break,
        }
    }

    let pending_tri = (r.indices.len() as u32) - tri_first_idx;
    if pending_tri > 0 {
        unsafe { r.emit_draw_op(st, GX_TRIANGLES, tri_first_idx, pending_tri) };
    }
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
        unsafe {
            r.tex_cache.get_or_create_efb_copy(
                gpu,
                dest as usize,
                dst_w,
                dst_h,
                logical_w as u16,
                logical_h as u16,
                st.tex_copy_dst.2,
                st.tex_invalidate_epoch,
                frame,
            )
        }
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
    r.last_tex_fs_gen = 0;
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

fn preferred_driver_from_env() -> Option<&'static CStr> {
    let val = std::env::var("TGG_BACKEND")
        .ok()
        .filter(|s| !s.is_empty())
        .or_else(|| std::env::var("TGG_GPU_DRIVER").ok().filter(|s| !s.is_empty()))
        .unwrap_or_default();
    match val.as_str() {
        "vulkan" | "VULKAN" => Some(c"vulkan"),
        "d3d12" | "D3D12" | "direct3d12" | "DIRECT3D12" => Some(c"direct3d12"),
        "metal" | "METAL" => Some(c"metal"),
        _ => None,
    }
}

fn fatal_gfx_error(interactive: bool, msg: &str) -> ! {
    if interactive {
        let c_msg = CString::new(msg).unwrap_or_else(|_| CString::new("Graphics error").unwrap());
        unsafe {
            tgg_gpu_show_fatal_error(c"tgg-melee - Graphics Error".as_ptr(), c_msg.as_ptr());
        }
    } else {
        eprintln!("tgg-gfx: fatal: {}", msg);
    }
    std::process::exit(1);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_init(
    sdl_window: *mut c_void,
    headless: bool,
    allow_cpu: bool,
) {
    let want_offscreen = std::env::var_os("TGG_OWN_SHOT_DIR").is_some();
    let backend_env = std::env::var("TGG_BACKEND").ok();
    let backend_str = backend_env.as_deref().unwrap_or("");
    if (headless || backend_str.eq_ignore_ascii_case("null")) && !want_offscreen {
        return;
    }

    let interactive = !headless && !sdl_window.is_null() && !want_offscreen;
    let preferred_driver_c = preferred_driver_from_env();

    let cfg = TggGpuConfig {
        debug: std::env::var_os("TGG_GFX_DEBUG").is_some()
            || std::env::var_os("TGG_GPU_DEBUG").is_some(),
        allow_cpu_adapter: allow_cpu || want_offscreen,
        preferred_driver: preferred_driver_c
            .map(|c| c.as_ptr())
            .unwrap_or(std::ptr::null()),
    };

    let gpu = unsafe { tgg_gpu_create(&cfg) };
    if gpu.is_null() {
        fatal_gfx_error(
            interactive,
            "Failed to initialize an SDL3 GPU device (Vulkan, D3D12, or Metal required). \
             Check your GPU drivers or set TGG_CPU_GPU=1 for software rendering.",
        );
    }

    if !unsafe { tgg_gpu_init_resources(gpu) } {
        unsafe { tgg_gpu_destroy(gpu) };
        fatal_gfx_error(
            interactive,
            "Failed to compile core GX shaders or allocate initial GPU resources.",
        );
    }

    let drv = unsafe { CStr::from_ptr(tgg_gpu_driver_name(gpu)) }.to_string_lossy();
    let mut has_window = false;
    if !headless && !sdl_window.is_null() {
        has_window = unsafe { tgg_gpu_claim_window(gpu, sdl_window) };
        if !has_window {
            unsafe { tgg_gpu_destroy(gpu) };
            fatal_gfx_error(
                interactive,
                "Failed to claim the SDL window for the GPU device.",
            );
        }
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

/// Offscreen initializer for synthetic GX conformance tests (returns false on error instead of exiting).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_init_offscreen(allow_cpu: bool) -> bool {
    let preferred_driver_c = preferred_driver_from_env();
    let cfg = TggGpuConfig {
        debug: std::env::var_os("TGG_GFX_DEBUG").is_some()
            || std::env::var_os("TGG_GPU_DEBUG").is_some(),
        allow_cpu_adapter: allow_cpu,
        preferred_driver: preferred_driver_c
            .map(|c| c.as_ptr())
            .unwrap_or(std::ptr::null()),
    };
    let gpu = unsafe { tgg_gpu_create(&cfg) };
    if gpu.is_null() {
        return false;
    }
    if !unsafe { tgg_gpu_init_resources(gpu) } {
        unsafe { tgg_gpu_destroy(gpu) };
        return false;
    }
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    *guard = Some(Renderer::new(gpu, false));
    RENDERER_ACTIVE.store(true, Ordering::Release);
    RENDERER_UNSHOWN.store(false, Ordering::Release);
    true
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_driver_name() -> *const c_char {
    let guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    match guard.as_ref() {
        Some(r) if !r.gpu.is_null() => unsafe { tgg_gpu_driver_name(r.gpu) },
        _ => c"none".as_ptr(),
    }
}

/// Submit the recorded frame and read back RGBA8 pixels into `out_rgba` (`w * h * 4` bytes).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gfx_end_frame_readback(
    out_rgba: *mut u8,
    w: u32,
    h: u32,
) -> bool {
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    let Some(r) = guard.as_mut() else {
        return false;
    };
    if !r.active || out_rgba.is_null() || w == 0 || h == 0 {
        r.reset_frame();
        return false;
    }
    r.shown_frame_index += 1;
    r.submit_index += 1;
    let submit_idx = r.submit_index;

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
        efb_w: w,
        efb_h: h,
        present: false,
        readback_rgba: out_rgba,
    };

    let ok = unsafe { tgg_gpu_submit_frame(r.gpu, &submit) };
    let gpu = r.gpu;
    r.tex_cache.flush_pending_destroys(gpu);
    r.tex_cache.sweep_stale(gpu, submit_idx);
    r.reset_frame();
    ok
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

    // Unshown rollback / fast-forward frame: drop all GPU work completely.
    // Rollback and fast-forward only run inside active matches where every
    // EFB copy (shadows, FoD mirror, PS jumbotron, refraction, magnify) is
    // redrawn on the displayed frame.
    if !shown {
        let gpu = r.gpu;
        r.tex_cache.flush_pending_destroys(gpu);
        r.reset_frame();
        return;
    }
    r.shown_frame_index += 1;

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

    let ok = unsafe { tgg_gpu_submit_frame(r.gpu, &submit) };
    if !ok {
        if !r.submit_failed_logged {
            eprintln!("tgg-gfx: tgg_gpu_submit_frame failed (suppressing repeat errors)");
            r.submit_failed_logged = true;
        }
    } else if want_shot {
        if let Some(dir) = &r.shot_dir {
            let p = dir.join(format!("frame_{:05}.ppm", shown_idx));
            write_ppm(&p, efb_w, efb_h, &r.readback_buf);
            eprintln!("tgg-gfx: captured {} ({}x{})", p.display(), efb_w, efb_h);
        }
    }

    let gpu = r.gpu;
    r.tex_cache.flush_pending_destroys(gpu);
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
// Native-res 2D UI C FFI (called by host/draw.c)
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
    let epoch = crate::gx_api::current_tex_invalidate_epoch();
    let mut guard = RENDERER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(ren) = guard.as_mut() {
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
}
