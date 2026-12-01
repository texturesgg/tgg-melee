// SPDX-License-Identifier: GPL-3.0-or-later
//! C ABI entry points for the GameCube GX API called by `melee` and `host/`.

use std::ffi::c_void;
use std::sync::Mutex;

use crate::state::{
    GxState, RectU16, RectU32, gx_get_tex_buffer_size, gx_init_fog_adj_table, gx_project,
};
use crate::types::*;
use crate::vtx;

static GX_STATE: Mutex<Option<Box<GxState>>> = Mutex::new(None);
static mut DUMMY_FIFO: GXFifoObj = GXFifoObj { pad: [0; 128] };

#[inline]
fn with_state<R>(f: impl FnOnce(&mut GxState) -> R) -> R {
    let mut guard = GX_STATE.lock().unwrap_or_else(|e| e.into_inner());
    let st = guard.get_or_insert_with(|| Box::new(GxState::default()));
    f(st)
}

#[inline]
fn with_vs_state<R>(f: impl FnOnce(&mut GxState) -> R) -> R {
    with_state(|st| {
        st.vs_gen = st.vs_gen.wrapping_add(1).max(1);
        f(st)
    })
}

#[inline]
fn with_lights_state<R>(f: impl FnOnce(&mut GxState) -> R) -> R {
    with_state(|st| {
        st.lights_gen = st.lights_gen.wrapping_add(1).max(1);
        f(st)
    })
}

#[inline]
fn with_fs_state<R>(f: impl FnOnce(&mut GxState) -> R) -> R {
    with_state(|st| {
        st.fs_gen = st.fs_gen.wrapping_add(1).max(1);
        f(st)
    })
}

// C's GXTexObj, GXTlutObj, and GXLightObj have 4-byte alignment (u32 dummy[]),
// while TexObjRepr / TlutObjRepr contain 8-byte pointers. Never form Rust
// references directly to those pointers — always copy via read/write_unaligned.
#[inline]
unsafe fn read_tex(obj: *const GXTexObj) -> TexObjRepr {
    unsafe { std::ptr::read_unaligned(obj.cast::<TexObjRepr>()) }
}

#[inline]
unsafe fn write_tex(obj: *mut GXTexObj, val: TexObjRepr) {
    unsafe { std::ptr::write_unaligned(obj.cast::<TexObjRepr>(), val) }
}

#[inline]
unsafe fn modify_tex(obj: *mut GXTexObj, f: impl FnOnce(&mut TexObjRepr)) {
    let mut val = unsafe { read_tex(obj) };
    f(&mut val);
    unsafe { write_tex(obj, val) };
}

#[inline]
unsafe fn read_tlut(obj: *const GXTlutObj) -> TlutObjRepr {
    unsafe { std::ptr::read_unaligned(obj.cast::<TlutObjRepr>()) }
}

#[inline]
unsafe fn write_tlut(obj: *mut GXTlutObj, val: TlutObjRepr) {
    unsafe { std::ptr::write_unaligned(obj.cast::<TlutObjRepr>(), val) }
}

#[inline]
unsafe fn read_light(obj: *const GXLightObj) -> LightObjRepr {
    unsafe { std::ptr::read_unaligned(obj.cast::<LightObjRepr>()) }
}

#[inline]
unsafe fn write_light(obj: *mut GXLightObj, val: LightObjRepr) {
    unsafe { std::ptr::write_unaligned(obj.cast::<LightObjRepr>(), val) }
}

#[inline]
unsafe fn modify_light(obj: *mut GXLightObj, f: impl FnOnce(&mut LightObjRepr)) {
    let mut val = unsafe { read_light(obj) };
    f(&mut val);
    unsafe { write_light(obj, val) };
}

// ---------------------------------------------------------------------------
// Init / Manage / Sync
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInit(_base: *mut c_void, _size: u32) -> *mut GXFifoObj {
    with_state(|st| st.reset());
    std::ptr::addr_of_mut!(DUMMY_FIFO)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetDrawDoneCallback(cb: GXDrawDoneCallback) -> GXDrawDoneCallback {
    with_state(|st| std::mem::replace(&mut st.draw_done_cb, cb))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetDrawDone() {
    let cb = with_state(|st| st.draw_done_cb);
    if let Some(f) = cb {
        unsafe { f() };
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXDrawDone() {
    unsafe { GXSetDrawDone() };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXWaitDrawDone() {
    // M1 executes synchronously on the calling thread; M2 will drain GPU queue here.
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXFlush() {}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXPixModeSync() {}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXTexModeSync() {}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetMisc(_token: u32, _val: u32) {}

// ---------------------------------------------------------------------------
// Transform / Projection / Viewport / Scissor / Cull
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetProjection(mtx: *const c_void, ty: u32) {
    if mtx.is_null() {
        return;
    }
    let m = unsafe { &*(mtx.cast::<[[f32; 4]; 4]>()) };
    with_vs_state(|st| st.set_projection(m, ty));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetProjectionv(ptr: *const f32) {
    if ptr.is_null() {
        return;
    }
    let p = unsafe { &*(ptr.cast::<[f32; 7]>()) };
    with_vs_state(|st| {
        st.proj_type = if p[0] == 0.0 {
            GX_PERSPECTIVE
        } else {
            GX_ORTHOGRAPHIC
        };
        st.proj_mtx.copy_from_slice(&p[1..7]);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXGetProjectionv(out: *mut f32) {
    if out.is_null() {
        return;
    }
    let dst = unsafe { &mut *(out.cast::<[f32; 7]>()) };
    with_state(|st| st.get_projectionv(dst));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetViewport(
    left: f32,
    top: f32,
    wd: f32,
    ht: f32,
    near_z: f32,
    far_z: f32,
) {
    unsafe { GXSetViewportJitter(left, top, wd, ht, near_z, far_z, 1) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetViewportJitter(
    left: f32,
    top: f32,
    wd: f32,
    ht: f32,
    near_z: f32,
    far_z: f32,
    field: u32,
) {
    with_state(|st| st.set_viewport_jitter(left, top, wd, ht, near_z, far_z, field));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXGetViewportv(vp: *mut f32) {
    if vp.is_null() {
        return;
    }
    let dst = unsafe { &mut *(vp.cast::<[f32; 6]>()) };
    with_state(|st| st.get_viewportv(dst));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXProject(
    x: f32,
    y: f32,
    z: f32,
    mtx: *const [[f32; 4]; 3],
    pm: *const f32,
    vp: *const f32,
    sx: *mut f32,
    sy: *mut f32,
    sz: *mut f32,
) {
    if mtx.is_null() || pm.is_null() || vp.is_null() {
        return;
    }
    let (ox, oy, oz) = gx_project(
        x,
        y,
        z,
        unsafe { &*mtx },
        unsafe { &*(pm.cast::<[f32; 7]>()) },
        unsafe { &*(vp.cast::<[f32; 6]>()) },
    );
    if !sx.is_null() {
        unsafe { *sx = ox };
    }
    if !sy.is_null() {
        unsafe { *sy = oy };
    }
    if !sz.is_null() {
        unsafe { *sz = oz };
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetScissor(left: u32, top: u32, wd: u32, ht: u32) {
    with_state(|st| {
        st.scissor = RectU32 { left, top, wd, ht };
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXGetScissor(left: *mut u32, top: *mut u32, wd: *mut u32, ht: *mut u32) {
    with_state(|st| {
        if !left.is_null() {
            unsafe { *left = st.scissor.left };
        }
        if !top.is_null() {
            unsafe { *top = st.scissor.top };
        }
        if !wd.is_null() {
            unsafe { *wd = st.scissor.wd };
        }
        if !ht.is_null() {
            unsafe { *ht = st.scissor.ht };
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetCullMode(mode: u32) {
    with_state(|st| st.cull_mode = mode);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXGetCullMode(mode: *mut u32) {
    if !mode.is_null() {
        with_state(|st| unsafe { *mode = st.cull_mode });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXLoadPosMtxImm(mtx: *const c_void, id: u32) {
    if mtx.is_null() || id > GX_PNMTX9 || (id % 3) != 0 {
        return;
    }
    let m = unsafe { *(mtx.cast::<[[f32; 4]; 3]>()) };
    with_vs_state(|st| st.pos_mtx[(id / 3) as usize] = m);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXLoadNrmMtxImm(mtx: *const c_void, id: u32) {
    if mtx.is_null() || id > GX_PNMTX9 || (id % 3) != 0 {
        return;
    }
    let m = unsafe { &*(mtx.cast::<[[f32; 4]; 3]>()) };
    let nrm = [
        [m[0][0], m[0][1], m[0][2]],
        [m[1][0], m[1][1], m[1][2]],
        [m[2][0], m[2][1], m[2][2]],
    ];
    with_vs_state(|st| st.nrm_mtx[(id / 3) as usize] = nrm);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXLoadTexMtxImm(mtx: *const c_void, id: u32, ty: u32) {
    if mtx.is_null() {
        return;
    }
    let f = mtx.cast::<f32>();
    let mut m = [[0.0f32; 4]; 3];
    let rows = if ty == GX_MTX2X4 { 2 } else { 3 };
    for r in 0..rows {
        for c in 0..4 {
            m[r][c] = unsafe { *f.add(r * 4 + c) };
        }
    }
    if rows == 2 {
        m[2] = [0.0, 0.0, 1.0, 0.0];
    }
    with_vs_state(|st| {
        if id >= GX_PTTEXMTX0 && id < GX_PTIDENTITY && ((id - GX_PTTEXMTX0) % 3) == 0 {
            let slot = ((id - GX_PTTEXMTX0) / 3) as usize;
            if slot < st.pt_tex_mtx.len() {
                st.pt_tex_mtx[slot] = m;
            }
        } else if id >= GX_TEXMTX0 && id < GX_IDENTITY && ((id - GX_TEXMTX0) % 3) == 0 {
            let slot = ((id - GX_TEXMTX0) / 3) as usize;
            if slot < st.tex_mtx.len() {
                st.tex_mtx[slot] = m;
            }
        } else if id <= GX_PNMTX9 && (id % 3) == 0 {
            let slot = (id / 3) as usize;
            if slot < st.pos_mtx.len() {
                st.pos_mtx[slot] = m;
            }
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetCurrentMtx(id: u32) {
    with_vs_state(|st| st.current_mtx = id);
}

// ---------------------------------------------------------------------------
// Vertex descriptors / formats / arrays / primitives / display lists
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXClearVtxDesc() {
    with_vs_state(|st| st.clear_vtx_desc());
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetVtxDesc(attr: u32, ty: u32) {
    with_vs_state(|st| st.set_vtx_desc(attr, ty));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetVtxAttrFmt(
    vtx_fmt: u32,
    attr: u32,
    cnt: u32,
    ty: u32,
    frac: u8,
) {
    let fidx = vtx_fmt as usize;
    let aidx = (if attr == GX_VA_NBT { GX_VA_NRM } else { attr }) as usize;
    if fidx < 8 && aidx < GX_VA_MAX_ATTR {
        with_state(|st| {
            st.vat[fidx][aidx] = crate::state::VtxAttrFmt { cnt, ty, frac };
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetArray(
    attr: u32,
    data: *const c_void,
    size: u32,
    stride: u8,
    le: GXBool,
) {
    with_state(|st| st.set_array(attr, data, size, stride, le != 0));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInvalidateVtxCache() {}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetLineWidth(width: u8, tex_offsets: u32) {
    with_vs_state(|st| {
        st.line_width = width;
        st.line_tex_offsets = tex_offsets;
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetPointSize(point_size: u8, tex_offsets: u32) {
    with_vs_state(|st| {
        st.point_size = point_size;
        st.point_tex_offsets = tex_offsets;
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXEnableTexOffsets(
    coord: u32,
    line_enable: GXBool,
    point_enable: GXBool,
) {
    if coord < 8 {
        let bit = 1u8 << coord;
        with_vs_state(|st| {
            if line_enable != 0 {
                st.tex_offsets_line |= bit;
            } else {
                st.tex_offsets_line &= !bit;
            }
            if point_enable != 0 {
                st.tex_offsets_point |= bit;
            } else {
                st.tex_offsets_point &= !bit;
            }
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXBegin(prim: u32, vtx_fmt: u32, nverts: u16) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| vtx::begin_immediate(st, prim as u8, vtx_fmt as u8, nverts));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXEnd() {
    let active = crate::render::is_active();
    if !active {
        return;
    }
    with_state(|st| vtx::end_immediate(st, active));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXCallDisplayList(list: *const c_void, nbytes: u32) {
    if list.is_null() || nbytes == 0 || !crate::render::is_active() {
        return;
    }
    let slice = unsafe { std::slice::from_raw_parts(list.cast::<u8>(), nbytes as usize) };
    with_state(|st| unsafe { crate::render::record_display_list(st, slice) });
}

// Immediate-mode vertex writers
#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXPosition3f32(x: f32, y: f32, z: f32) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        vtx::push_f32(st, x);
        vtx::push_f32(st, y);
        vtx::push_f32(st, z);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXPosition2f32(x: f32, y: f32) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        vtx::push_f32(st, x);
        vtx::push_f32(st, y);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXPosition2u8(x: u8, y: u8) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        vtx::push_u8(st, x);
        vtx::push_u8(st, y);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXNormal3f32(x: f32, y: f32, z: f32) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        vtx::push_f32(st, x);
        vtx::push_f32(st, y);
        vtx::push_f32(st, z);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXColor4u8(r: u8, g: u8, b: u8, a: u8) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        vtx::push_u8(st, r);
        vtx::push_u8(st, g);
        vtx::push_u8(st, b);
        vtx::push_u8(st, a);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXColor3u8(r: u8, g: u8, b: u8) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        vtx::push_u8(st, r);
        vtx::push_u8(st, g);
        vtx::push_u8(st, b);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXColor1u16(clr: u16) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| vtx::push_u16(st, clr));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXColor1u32(clr: u32) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| vtx::push_u32(st, clr));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXColor1x8(idx: u8) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| vtx::push_u8(st, idx));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXColor1x16(idx: u16) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| vtx::push_u16(st, idx));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXTexCoord2f32(s: f32, t: f32) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        vtx::push_f32(st, s);
        vtx::push_f32(st, t);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXTexCoord1f32(s: f32) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| vtx::push_f32(st, s));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXTexCoord2u8(s: u8, t: u8) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        vtx::push_u8(st, s);
        vtx::push_u8(st, t);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXTexCoord1u8(s: u8) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| vtx::push_u8(st, s));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXTexCoord1x8(idx: u8) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| vtx::push_u8(st, idx));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXTexCoord1x16(idx: u16) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| vtx::push_u16(st, idx));
}

// ---------------------------------------------------------------------------
// Lighting & Color Channels
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetNumChans(n_chans: u8) {
    with_vs_state(|st| st.num_chans = n_chans);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetChanCtrl(
    chan: u32,
    enable: GXBool,
    amb_src: u32,
    mat_src: u32,
    light_mask: u32,
    diff_fn: u32,
    attn_fn: u32,
) {
    // Real GX hardware (GXLight.c:GXSetChanCtrl) forces GX_DF_NONE (0) whenever
    // attn_fn == GX_AF_SPEC (0). Preserving a non-zero diff_fn would trigger
    // dist_attn normalization and diffuse multiplication on specular channels.
    let eff_diff_fn = if attn_fn == 0 { 0 } else { diff_fn };
    let ctrl = crate::state::ChanCtrl {
        enable: enable != 0,
        amb_src,
        mat_src,
        light_mask,
        diff_fn: eff_diff_fn,
        attn_fn,
    };
    with_vs_state(|st| match chan {
        GX_COLOR0A0 => {
            st.chan_ctrl[GX_COLOR0 as usize] = ctrl;
            st.chan_ctrl[GX_ALPHA0 as usize] = ctrl;
        }
        GX_COLOR1A1 => {
            st.chan_ctrl[GX_COLOR1 as usize] = ctrl;
            st.chan_ctrl[GX_ALPHA1 as usize] = ctrl;
        }
        c if (c as usize) < 4 => st.chan_ctrl[c as usize] = ctrl,
        _ => {}
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetChanAmbColor(chan: u32, color: GXColor) {
    with_vs_state(|st| match chan {
        GX_COLOR0 => {
            st.chan_amb[0].r = color.r;
            st.chan_amb[0].g = color.g;
            st.chan_amb[0].b = color.b;
        }
        GX_ALPHA0 => st.chan_amb[0].a = color.a,
        GX_COLOR0A0 => st.chan_amb[0] = color,
        GX_COLOR1 => {
            st.chan_amb[1].r = color.r;
            st.chan_amb[1].g = color.g;
            st.chan_amb[1].b = color.b;
        }
        GX_ALPHA1 => st.chan_amb[1].a = color.a,
        GX_COLOR1A1 => st.chan_amb[1] = color,
        _ => {}
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetChanMatColor(chan: u32, color: GXColor) {
    with_vs_state(|st| match chan {
        GX_COLOR0 => {
            st.chan_mat[0].r = color.r;
            st.chan_mat[0].g = color.g;
            st.chan_mat[0].b = color.b;
        }
        GX_ALPHA0 => st.chan_mat[0].a = color.a,
        GX_COLOR0A0 => st.chan_mat[0] = color,
        GX_COLOR1 => {
            st.chan_mat[1].r = color.r;
            st.chan_mat[1].g = color.g;
            st.chan_mat[1].b = color.b;
        }
        GX_ALPHA1 => st.chan_mat[1].a = color.a,
        GX_COLOR1A1 => st.chan_mat[1] = color,
        _ => {}
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitLightAttn(
    lt: *mut GXLightObj,
    a0: f32,
    a1: f32,
    a2: f32,
    k0: f32,
    k1: f32,
    k2: f32,
) {
    if lt.is_null() {
        return;
    }
    unsafe {
        modify_light(lt, |l| {
            l.a0 = a0;
            l.a1 = a1;
            l.a2 = a2;
            l.k0 = k0;
            l.k1 = k1;
            l.k2 = k2;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitLightSpot(lt: *mut GXLightObj, cutoff: f32, mut spot_fn: u32) {
    if lt.is_null() {
        return;
    }
    if cutoff <= 0.0 || cutoff > 90.0 {
        spot_fn = GX_SP_OFF;
    }
    let cr = (cutoff * std::f32::consts::PI / 180.0).cos();
    let (a0, a1, a2) = match spot_fn {
        GX_SP_FLAT => (-1000.0 * cr, 1000.0, 0.0),
        GX_SP_COS => (-cr / (1.0 - cr), 1.0 / (1.0 - cr), 0.0),
        GX_SP_COS2 => (0.0, -cr / (1.0 - cr), 1.0 / (1.0 - cr)),
        GX_SP_SHARP => {
            let d = (1.0 - cr) * (1.0 - cr);
            (cr * (cr - 2.0), 2.0 / d, -1.0 / d)
        }
        GX_SP_RING1 => {
            let d = (1.0 - cr) * (1.0 - cr);
            (4.0 * cr / d, 4.0 * (1.0 + cr) / d, -4.0 / d)
        }
        GX_SP_RING2 => {
            let d = (1.0 - cr) * (1.0 - cr);
            (1.0 - 2.0 * cr * cr / d, 4.0 * cr / d, -2.0 / d)
        }
        _ => (1.0, 0.0, 0.0),
    };
    unsafe {
        modify_light(lt, |l| {
            l.a0 = a0;
            l.a1 = a1;
            l.a2 = a2;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitLightDistAttn(
    lt: *mut GXLightObj,
    ref_distance: f32,
    ref_brightness: f32,
    mut dist_fn: u32,
) {
    if lt.is_null() {
        return;
    }
    if ref_distance < 0.0 || ref_brightness < 0.0 || ref_brightness >= 1.0 {
        dist_fn = GX_DA_OFF;
    }
    let (k0, k1, k2) = match dist_fn {
        GX_DA_GENTLE => (
            1.0,
            (1.0 - ref_brightness) / (ref_brightness * ref_distance),
            0.0,
        ),
        GX_DA_MEDIUM => (
            1.0,
            0.5 * (1.0 - ref_brightness) / (ref_brightness * ref_distance),
            0.5 * (1.0 - ref_brightness) / (ref_brightness * ref_distance * ref_distance),
        ),
        GX_DA_STEEP => (
            1.0,
            0.0,
            (1.0 - ref_brightness) / (ref_brightness * ref_distance * ref_distance),
        ),
        _ => (1.0, 0.0, 0.0),
    };
    unsafe {
        modify_light(lt, |l| {
            l.k0 = k0;
            l.k1 = k1;
            l.k2 = k2;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitLightPos(lt: *mut GXLightObj, x: f32, y: f32, z: f32) {
    if lt.is_null() {
        return;
    }
    unsafe {
        modify_light(lt, |l| {
            l.px = x;
            l.py = y;
            l.pz = z;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitLightDir(lt: *mut GXLightObj, nx: f32, ny: f32, nz: f32) {
    if lt.is_null() {
        return;
    }
    unsafe {
        modify_light(lt, |l| {
            l.nx = -nx;
            l.ny = -ny;
            l.nz = -nz;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitLightColor(lt: *mut GXLightObj, color: GXColor) {
    if lt.is_null() {
        return;
    }
    unsafe { modify_light(lt, |l| l.color = color) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXLoadLightObjImm(lt: *const GXLightObj, light_id: u32) {
    if lt.is_null() || light_id == 0 {
        return;
    }
    let idx = light_id.trailing_zeros() as usize;
    if idx < 8 {
        let copy = unsafe { read_light(lt) };
        with_lights_state(|st| st.lights[idx] = copy);
    }
}

// ---------------------------------------------------------------------------
// Textures & TexGen
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitTexObj(
    obj: *mut GXTexObj,
    data: *const c_void,
    width: u16,
    height: u16,
    format: u32,
    wrap_s: u32,
    wrap_t: u32,
    mipmap: GXBool,
) {
    if obj.is_null() {
        return;
    }
    unsafe { std::ptr::write_bytes(obj.cast::<u8>(), 0, std::mem::size_of::<GXTexObj>()) };
    let mut t: TexObjRepr = unsafe { std::mem::zeroed() };
    t.data = data;
    t.width = width;
    t.height = height;
    t.format = format;
    t.wrap_s = wrap_s as u8;
    t.wrap_t = wrap_t as u8;
    t.mipmap = if mipmap != 0 { 1 } else { 0 };
    t.min_filt = if mipmap != 0 { 5 } else { 1 }; // GX_LIN_MIP_LIN / GX_LINEAR
    t.mag_filt = 1; // GX_LINEAR
    if mipmap != 0 {
        // Matches Dolphin GXInitTexObj: default max_lod = floor(log2(max(width, height))).
        let max_dim = width.max(height).max(1) as u32;
        t.max_lod = (31 - max_dim.leading_zeros()) as f32;
    }
    t.version = 1;
    unsafe { write_tex(obj, t) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitTexObjCI(
    obj: *mut GXTexObj,
    data: *const c_void,
    width: u16,
    height: u16,
    format: u32,
    wrap_s: u32,
    wrap_t: u32,
    mipmap: GXBool,
    tlut: u32,
) {
    unsafe { GXInitTexObj(obj, data, width, height, format, wrap_s, wrap_t, mipmap) };
    if !obj.is_null() {
        unsafe { modify_tex(obj, |t| t.tlut = tlut) };
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitTexObjLOD(
    obj: *mut GXTexObj,
    min_filt: u32,
    mag_filt: u32,
    min_lod: f32,
    max_lod: f32,
    lod_bias: f32,
    bias_clamp: GXBool,
    do_edge_lod: GXBool,
    max_aniso: u32,
) {
    if obj.is_null() {
        return;
    }
    unsafe {
        modify_tex(obj, |t| {
            t.min_filt = min_filt as u8;
            t.mag_filt = mag_filt as u8;
            t.min_lod = min_lod.clamp(0.0, 10.0);
            t.max_lod = max_lod.clamp(0.0, 10.0);
            t.lod_bias = lod_bias.clamp(-4.0, 3.99);
            t.bias_clamp = if bias_clamp != 0 { 1 } else { 0 };
            t.do_edge_lod = if do_edge_lod != 0 { 1 } else { 0 };
            t.max_aniso = max_aniso as u8;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXLoadTexObj(obj: *const GXTexObj, id: u32) {
    if obj.is_null() || (id as usize) >= 8 {
        return;
    }
    let copy = unsafe { read_tex(obj) };
    with_fs_state(|st| st.tex_maps[id as usize] = Some(copy));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXGetTexObjWidth(obj: *const GXTexObj) -> u16 {
    if obj.is_null() {
        return 0;
    }
    unsafe { read_tex(obj) }.width
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXGetTexObjHeight(obj: *const GXTexObj) -> u16 {
    if obj.is_null() {
        return 0;
    }
    unsafe { read_tex(obj) }.height
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXGetTexObjFmt(obj: *const GXTexObj) -> u32 {
    if obj.is_null() {
        return 0;
    }
    unsafe { read_tex(obj) }.format
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXGetTexBufferSize(
    width: u16,
    height: u16,
    format: u32,
    mipmap: GXBool,
    max_lod: u8,
) -> u32 {
    gx_get_tex_buffer_size(width, height, format, mipmap != 0, max_lod)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInvalidateTexAll() {
    with_state(|st| {
        st.tex_invalidate_epoch = st.tex_invalidate_epoch.wrapping_add(1);
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitTlutObj(
    obj: *mut GXTlutObj,
    data: *const c_void,
    format: u32,
    entries: u16,
) {
    if obj.is_null() {
        return;
    }
    unsafe { std::ptr::write_bytes(obj.cast::<u8>(), 0, std::mem::size_of::<GXTlutObj>()) };
    let mut t: TlutObjRepr = unsafe { std::mem::zeroed() };
    t.data = data;
    t.format = format;
    t.num_entries = entries;
    t.version = 1;
    unsafe { write_tlut(obj, t) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXLoadTlut(obj: *const GXTlutObj, idx: u32) {
    if obj.is_null() || (idx as usize) >= 20 {
        return;
    }
    let copy = unsafe { read_tlut(obj) };
    with_fs_state(|st| st.tluts[idx as usize] = Some(copy));
}

pub fn current_tex_invalidate_epoch() -> u64 {
    with_state(|st| st.tex_invalidate_epoch)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetNumTexGens(n_tex_gens: u8) {
    with_vs_state(|st| st.num_tex_gens = n_tex_gens);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTexCoordGen2(
    dst_coord: u32,
    func: u32,
    src_param: u32,
    mtx: u32,
    normalize: GXBool,
    post_mtx: u32,
) {
    if (dst_coord as usize) < 8 {
        with_vs_state(|st| {
            st.tex_gen[dst_coord as usize] = crate::state::TexCoordGen {
                func,
                src_param,
                mtx,
                normalize: normalize != 0,
                post_mtx,
            };
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTexCoordScaleManually(
    coord: u32,
    enable: GXBool,
    ss: u16,
    ts: u16,
) {
    if (coord as usize) < 8 {
        with_vs_state(|st| {
            st.fs_gen = st.fs_gen.wrapping_add(1).max(1);
            st.tex_scale[coord as usize] = crate::state::TexCoordScale {
                manual: enable != 0,
                ss,
                ts,
            };
        });
    }
}

// ---------------------------------------------------------------------------
// TEV & Indirect Texturing
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetNumTevStages(n_stages: u8) {
    with_fs_state(|st| st.num_tev_stages = n_stages);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevOrder(stage: u32, coord: u32, map: u32, color: u32) {
    if (stage as usize) < 16 {
        with_fs_state(|st| {
            let s = &mut st.tev_stages[stage as usize];
            s.tex_coord = coord;
            s.tex_map = map;
            s.channel = color;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevColorIn(stage: u32, a: u32, b: u32, c: u32, d: u32) {
    if (stage as usize) < 16 {
        with_fs_state(|st| st.tev_stages[stage as usize].color_in = [a, b, c, d]);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevAlphaIn(stage: u32, a: u32, b: u32, c: u32, d: u32) {
    if (stage as usize) < 16 {
        with_fs_state(|st| st.tev_stages[stage as usize].alpha_in = [a, b, c, d]);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevColorOp(
    stage: u32,
    op: u32,
    bias: u32,
    scale: u32,
    clamp: GXBool,
    out_reg: u32,
) {
    if (stage as usize) < 16 {
        with_fs_state(|st| {
            let s = &mut st.tev_stages[stage as usize];
            s.color_op = op;
            s.color_bias = bias;
            s.color_scale = scale;
            s.color_clamp = clamp != 0;
            s.color_out_reg = out_reg;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevAlphaOp(
    stage: u32,
    op: u32,
    bias: u32,
    scale: u32,
    clamp: GXBool,
    out_reg: u32,
) {
    if (stage as usize) < 16 {
        with_fs_state(|st| {
            let s = &mut st.tev_stages[stage as usize];
            s.alpha_op = op;
            s.alpha_bias = bias;
            s.alpha_scale = scale;
            s.alpha_clamp = clamp != 0;
            s.alpha_out_reg = out_reg;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevOp(id: u32, mode: u32) {
    let (in_c, in_a) = if id == 0 {
        (GX_CC_RASC, GX_CA_RASA)
    } else {
        (GX_CC_CPREV, GX_CA_APREV)
    };
    let (cin, ain) = match mode {
        GX_MODULATE => (
            [GX_CC_ZERO, GX_CC_TEXC, in_c, GX_CC_ZERO],
            [GX_CA_ZERO, GX_CA_TEXA, in_a, GX_CA_ZERO],
        ),
        GX_DECAL => (
            [in_c, GX_CC_TEXC, GX_CC_TEXA, GX_CC_ZERO],
            [GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, in_a],
        ),
        GX_BLEND => (
            [in_c, GX_CC_ONE, GX_CC_TEXC, GX_CC_ZERO],
            [GX_CA_ZERO, GX_CA_TEXA, in_a, GX_CA_ZERO],
        ),
        GX_REPLACE => (
            [GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC],
            [GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA],
        ),
        GX_PASSCLR => (
            [GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, in_c],
            [GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, in_a],
        ),
        _ => return,
    };
    unsafe {
        GXSetTevColorIn(id, cin[0], cin[1], cin[2], cin[3]);
        GXSetTevAlphaIn(id, ain[0], ain[1], ain[2], ain[3]);
        GXSetTevColorOp(id, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaOp(id, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevColor(id: u32, color: GXColor) {
    if (id as usize) < 4 {
        with_fs_state(|st| {
            st.tev_colors[id as usize] = GXColorS10 {
                r: color.r as i16,
                g: color.g as i16,
                b: color.b as i16,
                a: color.a as i16,
            };
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevColorS10(id: u32, color: GXColorS10) {
    if (id as usize) < 4 {
        with_fs_state(|st| st.tev_colors[id as usize] = color);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevKColor(id: u32, color: GXColor) {
    if (id as usize) < 4 {
        with_fs_state(|st| st.tev_kcolors[id as usize] = color);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevKColorSel(stage: u32, sel: u32) {
    if (stage as usize) < 16 {
        with_fs_state(|st| st.tev_stages[stage as usize].kcolor_sel = sel);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevKAlphaSel(stage: u32, sel: u32) {
    if (stage as usize) < 16 {
        with_fs_state(|st| st.tev_stages[stage as usize].kalpha_sel = sel);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevSwapMode(stage: u32, ras_sel: u32, tex_sel: u32) {
    if (stage as usize) < 16 {
        with_fs_state(|st| {
            st.tev_stages[stage as usize].ras_swap = ras_sel;
            st.tev_stages[stage as usize].tex_swap = tex_sel;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevSwapModeTable(
    table: u32,
    red: u32,
    green: u32,
    blue: u32,
    alpha: u32,
) {
    if (table as usize) < 4 {
        with_fs_state(|st| {
            st.tev_swap_table[table as usize] = [red as u8, green as u8, blue as u8, alpha as u8];
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetAlphaCompare(
    comp0: u32,
    ref0: u8,
    op: u32,
    comp1: u32,
    ref1: u8,
) {
    with_fs_state(|st| {
        st.alpha_compare = crate::state::AlphaCompare {
            comp0,
            ref0,
            op,
            comp1,
            ref1,
        };
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetZTexture(op: u32, fmt: u32, bias: u32) {
    with_fs_state(|st| {
        st.z_tex_op = op;
        st.z_tex_fmt = fmt;
        st.z_tex_bias = bias;
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetNumIndStages(n_stages: u8) {
    with_fs_state(|st| st.num_ind_stages = n_stages);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetIndTexOrder(ind_stage: u32, tex_coord: u32, tex_map: u32) {
    if (ind_stage as usize) < 4 {
        with_fs_state(|st| {
            st.ind_order[ind_stage as usize] = crate::state::IndTexOrder { tex_coord, tex_map };
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetIndTexCoordScale(ind_stage: u32, scale_s: u32, scale_t: u32) {
    if (ind_stage as usize) < 4 {
        with_fs_state(|st| {
            st.ind_scale[ind_stage as usize] = crate::state::IndTexScale { scale_s, scale_t };
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetIndTexMtx(mtx_sel: u32, offset: *const c_void, scale_exp: i8) {
    if offset.is_null() {
        return;
    }
    let slot = match mtx_sel {
        1 | 5 | 9 => 0,
        2 | 6 | 10 => 1,
        3 | 7 | 11 => 2,
        _ => return,
    };
    let m = unsafe { *(offset.cast::<[[f32; 3]; 2]>()) };
    with_fs_state(|st| {
        st.ind_mtx[slot] = crate::state::IndTexMtx {
            offset: m,
            scale_exp,
        };
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevDirect(stage: u32) {
    if (stage as usize) < 16 {
        with_fs_state(|st| {
            let s = &mut st.tev_stages[stage as usize];
            s.ind_stage = 0;
            s.ind_format = 0;
            s.ind_bias = 0;
            s.ind_mtx = 0;
            s.ind_wrap_s = 0;
            s.ind_wrap_t = 0;
            s.ind_add_prev = false;
            s.ind_lod = false;
            s.ind_alpha_sel = 0;
        });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTevIndirect(
    stage: u32,
    ind_stage: u32,
    format: u32,
    bias_sel: u32,
    matrix_sel: u32,
    wrap_s: u32,
    wrap_t: u32,
    add_prev: GXBool,
    ind_lod: GXBool,
    alpha_sel: u32,
) {
    if (stage as usize) < 16 {
        with_fs_state(|st| {
            let s = &mut st.tev_stages[stage as usize];
            s.ind_stage = ind_stage;
            s.ind_format = format;
            s.ind_bias = bias_sel;
            s.ind_mtx = matrix_sel;
            s.ind_wrap_s = wrap_s;
            s.ind_wrap_t = wrap_t;
            s.ind_add_prev = add_prev != 0;
            s.ind_lod = ind_lod != 0;
            s.ind_alpha_sel = alpha_sel;
        });
    }
}

// ---------------------------------------------------------------------------
// Pixel Engine / Fog / Framebuffer Copies
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetBlendMode(
    ty: u32,
    src_factor: u32,
    dst_factor: u32,
    logic_op: u32,
) {
    with_state(|st| {
        st.blend = crate::state::BlendMode {
            ty,
            src_factor,
            dst_factor,
            logic_op,
        };
        if st.dst_alpha_enable {
            st.fs_gen = st.fs_gen.wrapping_add(1).max(1);
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetColorUpdate(enable: GXBool) {
    with_state(|st| st.color_update = enable != 0);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetAlphaUpdate(enable: GXBool) {
    with_state(|st| {
        st.alpha_update = enable != 0;
        if st.dst_alpha_enable {
            st.fs_gen = st.fs_gen.wrapping_add(1).max(1);
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetZMode(
    compare_enable: GXBool,
    func: u32,
    update_enable: GXBool,
) {
    with_state(|st| {
        st.z_mode = crate::state::ZMode {
            compare_enable: compare_enable != 0,
            func,
            update_enable: update_enable != 0,
        };
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetZCompLoc(before_tex: GXBool) {
    with_state(|st| st.z_comp_loc = before_tex != 0);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetPixelFmt(pix_fmt: u32, z_fmt: u32) {
    with_state(|st| {
        st.pixel_fmt = pix_fmt;
        st.z_fmt = z_fmt;
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetDither(dither: GXBool) {
    with_state(|st| st.dither = dither != 0);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetDstAlpha(enable: GXBool, alpha: u8) {
    with_fs_state(|st| {
        st.dst_alpha_enable = enable != 0;
        st.dst_alpha_val = alpha;
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetFieldMode(field_mode: GXBool, half_aspect_ratio: GXBool) {
    with_state(|st| {
        st.field_mode = field_mode != 0;
        st.half_aspect_ratio = half_aspect_ratio != 0;
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetFog(
    ty: u32,
    start_z: f32,
    end_z: f32,
    near_z: f32,
    far_z: f32,
    color: GXColor,
) {
    with_fs_state(|st| {
        st.fog.ty = ty;
        st.fog.start_z = start_z;
        st.fog.end_z = end_z;
        st.fog.near_z = near_z;
        st.fog.far_z = far_z;
        st.fog.color = color;
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetFogRangeAdj(
    enable: GXBool,
    center: u16,
    table: *const GXFogAdjTable,
) {
    with_fs_state(|st| {
        st.fog.adj_enable = enable != 0;
        st.fog.adj_center = center;
        if !table.is_null() {
            st.fog.adj_table = unsafe { *table };
        }
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXInitFogAdjTable(
    table: *mut GXFogAdjTable,
    width: u16,
    proj_mtx: *const [[f32; 4]; 4],
) {
    if table.is_null() || proj_mtx.is_null() {
        return;
    }
    gx_init_fog_adj_table(unsafe { &mut *table }, width, unsafe { &*proj_mtx });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetCopyClear(clear_clr: GXColor, clear_z: u32) {
    with_state(|st| {
        st.copy_clear_color = clear_clr;
        st.copy_clear_z = clear_z;
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetDispCopySrc(left: u16, top: u16, wd: u16, ht: u16) {
    with_state(|st| st.disp_copy_src = RectU16 { left, top, wd, ht });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetDispCopyDst(wd: u16, ht: u16) {
    with_state(|st| st.disp_copy_dst = (wd, ht));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetDispCopyYScale(vscale: f32) -> u32 {
    with_state(|st| st.disp_copy_yscale = vscale);
    0
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetDispCopyGamma(gamma: u32) {
    with_state(|st| st.disp_copy_gamma = gamma);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetCopyClamp(clamp: u32) {
    with_state(|st| st.copy_clamp = clamp);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetCopyFilter(
    _aa: GXBool,
    _sample_pattern: *const [[u8; 2]; 12],
    _vf: GXBool,
    _vfilter: *const [u8; 7],
) {
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXCopyDisp(_dest: *mut c_void, clear: GXBool) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        crate::render::record_copy_disp(st, clear != 0);
        st.draws_this_frame = 0;
        st.dl_calls_this_frame = 0;
    });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTexCopySrc(left: u16, top: u16, wd: u16, ht: u16) {
    with_state(|st| st.tex_copy_src = RectU16 { left, top, wd, ht });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXSetTexCopyDst(wd: u16, ht: u16, fmt: u32, mipmap: GXBool) {
    with_state(|st| st.tex_copy_dst = (wd, ht, fmt, mipmap != 0));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn GXCopyTex(dest: *mut c_void, clear: GXBool) {
    if !crate::render::is_active() {
        return;
    }
    with_state(|st| {
        crate::render::record_copy_tex(st, dest, clear != 0);
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn chan_ctrl_forces_df_none_for_specular() {
        unsafe {
            // Specular channel (attn_fn = GX_AF_SPEC = 0) must force diff_fn = GX_DF_NONE (0)
            GXSetChanCtrl(GX_COLOR1A1, GX_TRUE, 0, 0, 0x2, 2, 0);
            // Diffuse spotlight channel (attn_fn = GX_AF_SPOT = 1) keeps diff_fn = GX_DF_CLAMP (2)
            GXSetChanCtrl(GX_COLOR0A0, GX_TRUE, 0, 0, 0x1, 2, 1);
        }
        with_state(|st| {
            assert_eq!(st.chan_ctrl[GX_COLOR1 as usize].attn_fn, 0);
            assert_eq!(st.chan_ctrl[GX_COLOR1 as usize].diff_fn, 0);
            assert_eq!(st.chan_ctrl[GX_ALPHA1 as usize].diff_fn, 0);
            assert_eq!(st.chan_ctrl[GX_COLOR0 as usize].attn_fn, 1);
            assert_eq!(st.chan_ctrl[GX_COLOR0 as usize].diff_fn, 2);
        });
    }

    #[test]
    fn unaligned_tex_tlut_light_objs_safe() {
        // C's GXTexObj/GXTlutObj/GXLightObj only guarantee 4-byte alignment
        // (u32 dummy[]), whereas TexObjRepr/TlutObjRepr hold 8-byte pointers.
        // Force a 4-byte-aligned (not 8-byte-aligned) address by offsetting by 1 u32.
        #[repr(align(8))]
        struct Buf([u32; 20]);
        let mut tex_buf = Buf([0xDEAD_BEEFu32; 20]);
        let tex_ptr = unsafe { tex_buf.0.as_mut_ptr().add(1).cast::<GXTexObj>() };
        assert_eq!((tex_ptr as usize) % 8, 4);

        let dummy_pixels = [0u8; 64];
        unsafe {
            GXInitTexObj(
                tex_ptr,
                dummy_pixels.as_ptr().cast(),
                16,
                32,
                GX_TF_RGBA8,
                0,
                0,
                GX_FALSE,
            );
            GXInitTexObjLOD(tex_ptr, 0, 0, 0.0, 4.0, 0.0, GX_FALSE, GX_FALSE, 0);
            assert_eq!(GXGetTexObjWidth(tex_ptr), 16);
            assert_eq!(GXGetTexObjHeight(tex_ptr), 32);
            assert_eq!(GXGetTexObjFmt(tex_ptr), GX_TF_RGBA8);
            GXLoadTexObj(tex_ptr, 0);
        }

        let mut tlut_buf = Buf([0xDEAD_BEEFu32; 20]);
        let tlut_ptr = unsafe { tlut_buf.0.as_mut_ptr().add(1).cast::<GXTlutObj>() };
        assert_eq!((tlut_ptr as usize) % 8, 4);
        unsafe {
            GXInitTlutObj(tlut_ptr, dummy_pixels.as_ptr().cast(), 1, 16);
            GXLoadTlut(tlut_ptr, 0);
        }

        let mut lt_buf = Buf([0u32; 20]);
        let lt_ptr = unsafe { lt_buf.0.as_mut_ptr().add(1).cast::<GXLightObj>() };
        assert_eq!((lt_ptr as usize) % 8, 4);
        unsafe {
            GXInitLightPos(lt_ptr, 1.0, 2.0, 3.0);
            GXInitLightColor(lt_ptr, GXColor { r: 10, g: 20, b: 30, a: 255 });
            GXLoadLightObjImm(lt_ptr, 1);
        }
        with_state(|st| {
            let t = st.tex_maps[0].expect("tex loaded");
            assert_eq!(t.width, 16);
            assert_eq!(t.height, 32);
            assert_eq!(t.data, dummy_pixels.as_ptr().cast());
            let tl = st.tluts[0].expect("tlut loaded");
            assert_eq!(tl.num_entries, 16);
            assert_eq!(st.lights[0].px, 1.0);
            assert_eq!(st.lights[0].color.g, 20);
        });
    }

    #[test]
    fn init_tex_obj_mipmap_sets_default_max_lod() {
        let mut obj = GXTexObj { dummy: [0; 16] };
        let dummy = [0u8; 64];
        unsafe {
            GXInitTexObj(&mut obj, dummy.as_ptr().cast(), 64, 32, GX_TF_RGBA8, 0, 0, GX_TRUE);
            let repr = read_tex(&obj);
            assert_eq!(repr.mipmap, 1);
            assert_eq!(repr.max_lod, 6.0);
        }
    }
}
