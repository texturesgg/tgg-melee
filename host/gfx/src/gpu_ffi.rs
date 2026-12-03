// SPDX-License-Identifier: GPL-3.0-or-later
//! C FFI bindings to `host/gfx/gpu.h` and `#[repr(C)]` std140/vertex structs.

use std::ffi::{c_char, c_void};

use crate::ui2d::TggUi2dOp;

#[repr(C)]
pub struct TggGpu {
    _opaque: [u8; 0],
}

#[repr(C)]
pub struct TggGpuConfig {
    pub debug: bool,
    pub allow_cpu_adapter: bool,
    pub preferred_driver: *const c_char,
}

pub const TGG_OP_DRAW: u32 = 0;
pub const TGG_OP_COPY_DISP: u32 = 1;
pub const TGG_OP_COPY_TEX: u32 = 2;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TggFrameOp {
    pub kind: u32,
    pub pipeline_key: u32,
    pub first_index: u32,
    pub index_count: u32,

    pub vp_x: f32,
    pub vp_y: f32,
    pub vp_w: f32,
    pub vp_h: f32,
    pub vp_min_z: f32,
    pub vp_max_z: f32,
    pub sc_x: i32,
    pub sc_y: i32,
    pub sc_w: i32,
    pub sc_h: i32,

    pub tex_ids: [u32; 8],
    pub sampler_keys: [u32; 8],

    pub vs_globals_idx: u32,
    pub vs_lights_idx: u32,
    pub fs_tev_idx: u32,

    pub dst_tex_id: u32,
    pub dst_fmt: u32,
    pub src_x: u32,
    pub src_y: u32,
    pub src_w: u32,
    pub src_h: u32,
    pub dst_w: u32,
    pub dst_h: u32,
    pub clear_flags: u32,
    pub clear_rgba: [f32; 4],
    pub clear_z: f32,
}

impl Default for TggFrameOp {
    fn default() -> Self {
        unsafe { std::mem::zeroed() }
    }
}

#[repr(C)]
pub struct TggFrameSubmit {
    pub verts: *const c_void,
    pub vert_count: u32,
    pub vert_stride: u32,

    pub indices: *const u32,
    pub index_count: u32,

    pub ops: *const TggFrameOp,
    pub op_count: u32,

    pub vs_globals: *const u8,
    pub vs_globals_count: u32,
    pub vs_globals_stride: u32,
    pub vs_lights: *const u8,
    pub vs_lights_count: u32,
    pub vs_lights_stride: u32,
    pub fs_tev: *const u8,
    pub fs_tev_count: u32,
    pub fs_tev_stride: u32,

    pub ui2d_verts: *const c_void,
    pub ui2d_vert_count: u32,
    pub ui2d_vert_stride: u32,
    pub ui2d_ops: *const TggUi2dOp,
    pub ui2d_op_count: u32,
    pub ui2d_left: f32,
    pub ui2d_right: f32,

    pub efb_w: u32,
    pub efb_h: u32,
    pub present: bool,
    pub readback_rgba: *mut u8,
}

#[cfg(not(test))]
unsafe extern "C" {
    pub fn tgg_gpu_create(cfg: *const TggGpuConfig) -> *mut TggGpu;
    pub fn tgg_gpu_init_resources(gpu: *mut TggGpu) -> bool;
    pub fn tgg_gpu_destroy(gpu: *mut TggGpu);
    pub fn tgg_gpu_driver_name(gpu: *const TggGpu) -> *const c_char;
    pub fn tgg_gpu_show_fatal_error(title: *const c_char, message: *const c_char);
    pub fn tgg_gpu_claim_window(gpu: *mut TggGpu, sdl_window: *mut c_void) -> bool;
    pub fn tgg_gpu_release_window(gpu: *mut TggGpu);
    pub fn tgg_gpu_get_window_pixel_size(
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
    pub fn tgg_gpu_submit_frame(gpu: *mut TggGpu, frame: *const TggFrameSubmit) -> bool;
}

#[cfg(test)]
pub unsafe fn tgg_gpu_create(_cfg: *const TggGpuConfig) -> *mut TggGpu { std::ptr::null_mut() }
#[cfg(test)]
pub unsafe fn tgg_gpu_init_resources(_gpu: *mut TggGpu) -> bool { false }
#[cfg(test)]
pub unsafe fn tgg_gpu_destroy(_gpu: *mut TggGpu) {}
#[cfg(test)]
pub unsafe fn tgg_gpu_driver_name(_gpu: *const TggGpu) -> *const c_char { c"test".as_ptr() }
#[cfg(test)]
pub unsafe fn tgg_gpu_show_fatal_error(_title: *const c_char, _message: *const c_char) {}
#[cfg(test)]
pub unsafe fn tgg_gpu_claim_window(_gpu: *mut TggGpu, _sdl_window: *mut c_void) -> bool { false }
#[cfg(test)]
pub unsafe fn tgg_gpu_release_window(_gpu: *mut TggGpu) {}
#[cfg(test)]
pub unsafe fn tgg_gpu_get_window_pixel_size(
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
pub unsafe fn tgg_gpu_submit_frame(_gpu: *mut TggGpu, _frame: *const TggFrameSubmit) -> bool { false }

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
pub struct VsGlobals {
    pub proj: [[f32; 4]; 4],
    pub pos_mtx: [[f32; 4]; 30],
    pub nrm_mtx: [[f32; 4]; 30],
    pub tex_mtx: [[f32; 4]; 30],
    pub pt_tex_mtx: [[f32; 4]; 60],
    pub meta: [u32; 4],
    pub chan_amb: [[f32; 4]; 2],
    pub chan_mat: [[f32; 4]; 2],
    pub chan_ctrl: [[u32; 4]; 4],
    pub tex_gen: [[u32; 4]; 8],
    pub tex_scale: [[f32; 4]; 8],
    pub line_point: [f32; 4],
}

#[repr(C)]
#[derive(Clone, Copy, PartialEq)]
pub struct GpuLight {
    pub color: [f32; 4],
    pub pos: [f32; 4],
    pub dir: [f32; 4],
    pub cos_attn: [f32; 4],
    pub dist_attn: [f32; 4],
}

#[repr(C)]
#[derive(Clone, Copy, PartialEq)]
pub struct VsLights {
    pub lights: [GpuLight; 8],
}

#[repr(C)]
#[derive(Clone, Copy, PartialEq)]
pub struct FsTev {
    pub meta: [u32; 4],
    pub tev_reg: [[i32; 4]; 4],
    pub tev_kcolor: [[i32; 4]; 4],
    pub swap_table: [[u32; 4]; 4],
    pub fog_params: [f32; 4],
    pub fog_color: [f32; 4],
    pub fog_range_k: [[f32; 4]; 3],
    pub ind_meta: [u32; 4],
    pub ind_order: [[u32; 4]; 4],
    pub ind_mtx_r0: [[f32; 4]; 3],
    pub ind_mtx_r1: [[f32; 4]; 3],
    pub stage_a: [[u32; 4]; 16],
    pub stage_b: [[u32; 4]; 16],
    pub tex_size: [[f32; 4]; 8],
}

// Compile-time checks against GLSL std140 reflected block sizes (verified in
// host/gfx/shaders/compile.py and host/gfx/gpu_frame.c).
const _: () = assert!(std::mem::size_of::<VsGlobals>() == 2880);
const _: () = assert!(std::mem::size_of::<GpuLight>() == 80);
const _: () = assert!(std::mem::size_of::<VsLights>() == 640);
const _: () = assert!(std::mem::size_of::<FsTev>() == 1104);
