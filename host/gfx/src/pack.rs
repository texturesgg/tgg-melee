// SPDX-License-Identifier: GPL-3.0-or-later
//! Pure GX state-to-GPU uniform, pipeline key, sampler key, and vertex packing.

use crate::gpu_ffi::{FsTev, GpuLight, GpuVertex, VsGlobals, VsLights};
use crate::state::{DecodedVertex, GxState};
use crate::types::*;

pub fn build_projection_col_major(st: &GxState, widescreen_scale_x: f32) -> [[f32; 4]; 4] {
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

pub fn pack_vs_globals(st: &GxState, prim: u8, widescreen_scale_x: f32) -> VsGlobals {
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
            // GXSetTexCoordScaleManually multiplies incoming UVs by (ss, ts) in texel units;
            // gx.frag divides by the bound texture's (width, height) when ind_meta.w bit i is set.
            tex_scale[i] = [ts.ss as f32, ts.ts as f32, 0.0, 0.0];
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

pub fn pack_vs_lights(st: &GxState) -> VsLights {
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

pub fn pack_fs_tev(st: &GxState, efb_w: u32) -> FsTev {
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
    let mut manual_tc_mask = 0u32;
    for i in 0..8 {
        if st.tex_scale[i].manual {
            manual_tc_mask |= 1u32 << i;
        }
    }
    let ind_meta = [st.num_ind_stages as u32, ztex_packed, st.z_tex_bias, manual_tc_mask];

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

    // Only override fragment out_color.a for GXSetDstAlpha when EFB alpha is actually
    // written AND RGB blending doesn't read SRC_ALPHA/INVSRCALPHA (otherwise overriding
    // out_color.a before the blend unit would corrupt RGB blend weights).
    let blend_uses_src_alpha = st.blend.ty == GX_BM_BLEND
        && (matches!(st.blend.src_factor, 4 | 5) || matches!(st.blend.dst_factor, 4 | 5));
    let shader_dst_alpha = st.dst_alpha_enable && st.alpha_update && !blend_uses_src_alpha;
    let dst_alpha_meta = (shader_dst_alpha as u32) | ((st.dst_alpha_val as u32) << 8);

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

pub fn pack_sampler_key(t: &TexObjRepr) -> u32 {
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
    let lod_bias_i8 = if t.mipmap != 0 {
        (t.lod_bias * 32.0).round().clamp(-128.0, 127.0) as i8
    } else {
        0
    };
    // Bit 31 marks a valid explicit sampler key so key 0 stays reserved for the
    // unbound linear fallback (otherwise CLAMP + CLAMP + GX_NEAR + GX_NEAR = 0).
    0x8000_0000u32
        | ((t.wrap_s as u32) & 3)
        | (((t.wrap_t as u32) & 3) << 2)
        | (((t.min_filt as u32) & 7) << 4)
        | (((t.mag_filt as u32) & 1) << 7)
        | (((t.max_aniso as u32) & 3) << 8)
        | (min_lod << 10)
        | (max_lod << 14)
        | ((lod_bias_i8 as u8 as u32) << 18)
}

pub fn pack_pipeline_key(st: &GxState, force_no_cull: bool) -> u32 {
    let cull = if force_no_cull { 0 } else { st.cull_mode & 3 };
    let use_ztex = (st.z_tex_op != 0) as u32;
    let blend_uses_src_alpha = st.blend.ty == GX_BM_BLEND
        && (matches!(st.blend.src_factor, 4 | 5) || matches!(st.blend.dst_factor, 4 | 5));
    let dst_alpha_zero =
        (st.dst_alpha_enable && st.alpha_update && blend_uses_src_alpha && st.dst_alpha_val == 0)
            as u32;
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
        | (dst_alpha_zero << 20)
}

pub fn make_gpu_vertex(v: &DecodedVertex, mtx_flags: u32, screen_off: [f32; 2]) -> GpuVertex {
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

pub fn transform_to_ndc(
    st: &GxState,
    proj: &[[f32; 4]; 4],
    v: &DecodedVertex,
    has_pn: bool,
) -> [f32; 2] {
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sampler_key_clamp_nearest_is_nonzero() {
        // P0 #5: CLAMP + CLAMP + GX_NEAR + GX_NEAR must not collide with
        // key 0 (reserved for the unbound linear fallback).
        let mut t: TexObjRepr = unsafe { std::mem::zeroed() };
        t.wrap_s = 0; // GX_CLAMP
        t.wrap_t = 0; // GX_CLAMP
        t.min_filt = 0; // GX_NEAR
        t.mag_filt = 0; // GX_NEAR
        let k_near = pack_sampler_key(&t);
        assert_ne!(k_near, 0);
        assert_ne!(k_near & 0x8000_0000, 0);

        t.min_filt = 1; // GX_LINEAR
        t.mag_filt = 1; // GX_LINEAR
        let k_lin = pack_sampler_key(&t);
        assert_ne!(k_lin, k_near);
    }

    #[test]
    fn sampler_key_encodes_signed_lod_bias() {
        let mut t_neg: TexObjRepr = unsafe { std::mem::zeroed() };
        t_neg.mipmap = 1;
        t_neg.max_lod = 4.0;
        t_neg.lod_bias = -1.5;
        let k_neg = pack_sampler_key(&t_neg);
        let bias_neg = ((k_neg >> 18) & 0xFF) as u8 as i8;
        assert_eq!(bias_neg, -48); // -1.5 * 32

        let mut t_pos = t_neg;
        t_pos.lod_bias = 2.25;
        let k_pos = pack_sampler_key(&t_pos);
        let bias_pos = ((k_pos >> 18) & 0xFF) as u8 as i8;
        assert_eq!(bias_pos, 72); // 2.25 * 32
        assert_ne!(k_neg, k_pos);
    }
}
