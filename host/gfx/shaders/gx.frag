#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Canonical GameCube GX integer-TEV fragment ubershader for host/gfx.
// Compiled twice:
//   - gx_frag      (default: no gl_FragDepth -> preserves hardware early-Z)
//   - gx_ztex_frag (-DGX_ZTEX=1: writes gl_FragDepth for GXSetZTexture draws)

layout(location = 0) in vec4 in_clr0;
layout(location = 1) in vec4 in_clr1;
layout(location = 2) in vec3 in_tc0;
layout(location = 3) in vec3 in_tc1;
layout(location = 4) in vec3 in_tc2;
layout(location = 5) in vec3 in_tc3;
layout(location = 6) in vec3 in_tc4;
layout(location = 7) in vec3 in_tc5;
layout(location = 8) in vec3 in_tc6;
layout(location = 9) in vec3 in_tc7;

layout(set = 2, binding = 0) uniform sampler2D u_tex0;
layout(set = 2, binding = 1) uniform sampler2D u_tex1;
layout(set = 2, binding = 2) uniform sampler2D u_tex2;
layout(set = 2, binding = 3) uniform sampler2D u_tex3;
layout(set = 2, binding = 4) uniform sampler2D u_tex4;
layout(set = 2, binding = 5) uniform sampler2D u_tex5;
layout(set = 2, binding = 6) uniform sampler2D u_tex6;
layout(set = 2, binding = 7) uniform sampler2D u_tex7;

layout(set = 3, binding = 0, std140) uniform FsTev {
    uvec4 meta;             // x=num_stages, y=alpha_cmp_packed, z=fog_type|(adj<<8), w=dst_alpha_en|(dst_alpha_val<<8)
    ivec4 tev_reg[4];       // initial PREV, REG0, REG1, REG2 (S10: -1024..1023)
    ivec4 tev_kcolor[4];    // K0..K3 (0..255)
    uvec4 swap_table[4];    // each uvec4: (r_ch, g_ch, b_ch, a_ch) in 0..3
    vec4 fog_params;        // x=A, y=B, z=C, w=adj_center_px
    vec4 fog_color;         // rgb in 0..255
    vec4 fog_range_k[3];    // 11 entries packed (k[0]=1.0, k[1..10]=table.r[0..9]/256.0, [11]=k[10])
    uvec4 ind_meta;         // x=num_ind_stages, y=ztex_op|(ztex_fmt<<4), z=ztex_bias, w=manual_tc_mask
    uvec4 ind_order[4];     // x=tex_coord, y=tex_map, z=scale_s, w=scale_t
    vec4 ind_mtx_r0[3];     // xyz=row0, w=exp2(scale_exp)
    vec4 ind_mtx_r1[3];     // xyz=row1, w=0
    uvec4 stage_a[16];      // x=color_in(4x8), y=alpha_in(4x8), z=ops_packed, w=order_swap_packed
    uvec4 stage_b[16];      // x=kcolor_sel|(kalpha_sel<<8), y=ind_packed
    vec4 tex_size[8];       // xy = (1/w, 1/h), zw = (w, h)
} f;

layout(location = 0) out vec4 out_color;

vec2 get_tc(uint idx) {
    vec3 t = vec3(0.0, 0.0, 1.0);
    if (idx == 0u) t = in_tc0;
    else if (idx == 1u) t = in_tc1;
    else if (idx == 2u) t = in_tc2;
    else if (idx == 3u) t = in_tc3;
    else if (idx == 4u) t = in_tc4;
    else if (idx == 5u) t = in_tc5;
    else if (idx == 6u) t = in_tc6;
    else if (idx == 7u) t = in_tc7;
    return (t.z != 0.0) ? (t.xy / t.z) : t.xy;
}

vec2 get_tc_norm(uint tc_id, uint map_id) {
    vec2 tc = get_tc(tc_id);
    if (((f.ind_meta.w >> tc_id) & 1u) != 0u) {
        tc *= f.tex_size[map_id].xy;
    }
    return tc;
}

vec2 get_tc_texel(uint tc_id, uint map_id) {
    vec2 tc = get_tc(tc_id);
    if (((f.ind_meta.w >> tc_id) & 1u) == 0u) {
        tc *= f.tex_size[map_id].zw;
    }
    return tc;
}

vec4 sample_tex(uint map_id, vec2 uv) {
    if (map_id == 0u) return texture(u_tex0, uv);
    if (map_id == 1u) return texture(u_tex1, uv);
    if (map_id == 2u) return texture(u_tex2, uv);
    if (map_id == 3u) return texture(u_tex3, uv);
    if (map_id == 4u) return texture(u_tex4, uv);
    if (map_id == 5u) return texture(u_tex5, uv);
    if (map_id == 6u) return texture(u_tex6, uv);
    if (map_id == 7u) return texture(u_tex7, uv);
    return vec4(0.0);
}

int pick_ch(ivec4 v, uint ch) {
    if (ch == 0u) return v.r;
    if (ch == 1u) return v.g;
    if (ch == 2u) return v.b;
    return v.a;
}

ivec4 apply_swap(ivec4 v, uint swap_id) {
    uvec4 sw = f.swap_table[swap_id & 3u];
    return ivec4(
        pick_ch(v, sw.x),
        pick_ch(v, sw.y),
        pick_ch(v, sw.z),
        pick_ch(v, sw.w)
    );
}

ivec4 get_ras_color(uint chan, int bump_alpha) {
    if (chan == 7u) {
        // GX_ALPHA_BUMP
        return ivec4(0, 0, 0, bump_alpha);
    }
    if (chan == 8u) {
        // GX_ALPHA_BUMPN (normalized: top 5 bits replicated to 8 bits)
        int bn = (bump_alpha & 0xF8) | ((bump_alpha >> 5) & 0x07);
        return ivec4(0, 0, 0, bn);
    }
    // Matches Dolphin GXTev.c c2r[] = { 0, 1, 0, 1, 0, 1, 7, 5, 6 }:
    // GX_COLOR0(0), GX_ALPHA0(2), GX_COLOR0A0(4) all select full in_clr0;
    // GX_COLOR1(1), GX_ALPHA1(3), GX_COLOR1A1(5) all select full in_clr1.
    vec4 c = vec4(0.0);
    if (chan == 0u || chan == 2u || chan == 4u) {
        c = in_clr0;
    } else if (chan == 1u || chan == 3u || chan == 5u) {
        c = in_clr1;
    }
    return ivec4(round(clamp(c, vec4(0.0), vec4(1.0)) * 255.0));
}

int konst_frac(uint sel) {
    if (sel == 0u) return 255;
    if (sel == 1u) return 223;
    if (sel == 2u) return 191;
    if (sel == 3u) return 159;
    if (sel == 4u) return 128;
    if (sel == 5u) return 96;
    if (sel == 6u) return 64;
    return 32;
}

ivec3 get_kcolor(uint sel) {
    if (sel <= 7u) return ivec3(konst_frac(sel));
    if (sel >= 12u && sel <= 15u) return f.tev_kcolor[sel - 12u].rgb;
    if (sel >= 16u && sel <= 19u) return ivec3(f.tev_kcolor[sel - 16u].r);
    if (sel >= 20u && sel <= 23u) return ivec3(f.tev_kcolor[sel - 20u].g);
    if (sel >= 24u && sel <= 27u) return ivec3(f.tev_kcolor[sel - 24u].b);
    if (sel >= 28u && sel <= 31u) return ivec3(f.tev_kcolor[sel - 28u].a);
    return ivec3(255);
}

int get_kalpha(uint sel) {
    if (sel <= 7u) return konst_frac(sel);
    if (sel >= 16u && sel <= 19u) return f.tev_kcolor[sel - 16u].r;
    if (sel >= 20u && sel <= 23u) return f.tev_kcolor[sel - 20u].g;
    if (sel >= 24u && sel <= 27u) return f.tev_kcolor[sel - 24u].b;
    if (sel >= 28u && sel <= 31u) return f.tev_kcolor[sel - 28u].a;
    return 255;
}

ivec3 get_color_arg(uint arg, ivec4 regs[4], ivec4 tex, ivec4 ras, ivec3 kc) {
    if (arg == 0u) return regs[0].rgb;
    if (arg == 1u) return regs[0].aaa;
    if (arg == 2u) return regs[1].rgb;
    if (arg == 3u) return regs[1].aaa;
    if (arg == 4u) return regs[2].rgb;
    if (arg == 5u) return regs[2].aaa;
    if (arg == 6u) return regs[3].rgb;
    if (arg == 7u) return regs[3].aaa;
    if (arg == 8u) return tex.rgb;
    if (arg == 9u) return tex.aaa;
    if (arg == 10u) return ras.rgb;
    if (arg == 11u) return ras.aaa;
    if (arg == 12u) return ivec3(255);
    if (arg == 13u) return ivec3(128);
    if (arg == 14u) return kc;
    return ivec3(0);
}

int get_alpha_arg(uint arg, ivec4 regs[4], ivec4 tex, ivec4 ras, int ka) {
    if (arg == 0u) return regs[0].a;
    if (arg == 1u) return regs[1].a;
    if (arg == 2u) return regs[2].a;
    if (arg == 3u) return regs[3].a;
    if (arg == 4u) return tex.a;
    if (arg == 5u) return ras.a;
    if (arg == 6u) return ka;
    return 0;
}

ivec3 eval_tev_vec3(ivec3 a, ivec3 b, ivec3 c, ivec3 d, uint op, uint bias, uint scale, bool do_clamp) {
    ivec3 res;
    if (op >= 8u) {
        // GX_TEV_COMP_* compare ops
        ivec3 a8 = a & 255;
        ivec3 b8 = b & 255;
        bool is_eq = (op & 1u) != 0u;
        uint mode = (op >> 1u) & 3u;
        if (mode == 3u) {
            // RGB8 component-wise compare
            bvec3 cmp = is_eq ? equal(a8, b8) : greaterThan(a8, b8);
            res = d + ivec3(cmp.x ? c.x : 0, cmp.y ? c.y : 0, cmp.z ? c.z : 0);
        } else {
            int va = a8.r;
            int vb = b8.r;
            if (mode >= 1u) {
                va |= (a8.g << 8);
                vb |= (b8.g << 8);
            }
            if (mode >= 2u) {
                va |= (a8.b << 16);
                vb |= (b8.b << 16);
            }
            bool pass = is_eq ? (va == vb) : (va > vb);
            res = d + (pass ? c : ivec3(0));
        }
    } else {
        // Flipper TEV masks A, B, C to 8-bit unsigned before the blend; D is signed 11-bit.
        // Rounding (+128) applies for scale 1x/2x/4x and is omitted for divide-by-2 (scale == 3).
        ivec3 a8 = a & 255;
        ivec3 b8 = b & 255;
        ivec3 c8 = c & 255;
        ivec3 ce = c8 + (c8 >> 7);
        ivec3 prod = a8 * (256 - ce) + b8 * ce;
        int bias_v = (bias == 1u) ? 128 : ((bias == 2u) ? -128 : 0);
        int round_v = (scale == 3u) ? 0 : 128;
        ivec3 acc = ((d + bias_v) << 8) + ((op == 1u) ? -prod : prod) + round_v;
        if (scale == 3u) {
            res = acc >> 9;
        } else {
            res = acc >> 8;
            if (scale == 1u) res = res * 2;
            else if (scale == 2u) res = res * 4;
        }
    }
    if (do_clamp) {
        return clamp(res, ivec3(0), ivec3(255));
    }
    return clamp(res, ivec3(-1024), ivec3(1023));
}

int eval_tev_i32(int a, int b, int c, int d, uint op, uint bias, uint scale, bool do_clamp) {
    int res;
    if (op >= 8u) {
        int a8 = a & 255;
        int b8 = b & 255;
        bool is_eq = (op & 1u) != 0u;
        bool pass = is_eq ? (a8 == b8) : (a8 > b8);
        res = d + (pass ? c : 0);
    } else {
        int a8 = a & 255;
        int b8 = b & 255;
        int c8 = c & 255;
        int ce = c8 + (c8 >> 7);
        int prod = a8 * (256 - ce) + b8 * ce;
        int bias_v = (bias == 1u) ? 128 : ((bias == 2u) ? -128 : 0);
        int round_v = (scale == 3u) ? 0 : 128;
        int acc = ((d + bias_v) << 8) + ((op == 1u) ? -prod : prod) + round_v;
        if (scale == 3u) {
            res = acc >> 9;
        } else {
            res = acc >> 8;
            if (scale == 1u) res = res * 2;
            else if (scale == 2u) res = res * 4;
        }
    }
    if (do_clamp) {
        return clamp(res, 0, 255);
    }
    return clamp(res, -1024, 1023);
}

bool eval_alpha_cmp(uint comp, int a, int refv) {
    if (comp == 0u) return false;       // GX_NEVER
    if (comp == 1u) return a < refv;    // GX_LESS
    if (comp == 2u) return a == refv;   // GX_EQUAL
    if (comp == 3u) return a <= refv;   // GX_LEQUAL
    if (comp == 4u) return a > refv;    // GX_GREATER
    if (comp == 5u) return a != refv;   // GX_NEQUAL
    if (comp == 6u) return a >= refv;   // GX_GEQUAL
    return true;                        // GX_ALWAYS
}

float wrap_ind_coord(float v, uint wrap_mode) {
    if (wrap_mode == 1u) return mod(v, 256.0);
    if (wrap_mode == 2u) return mod(v, 128.0);
    if (wrap_mode == 3u) return mod(v, 64.0);
    if (wrap_mode == 4u) return mod(v, 32.0);
    if (wrap_mode == 5u) return mod(v, 16.0);
    if (wrap_mode == 6u) return 0.0;
    return v;
}

float get_fog_range_k(uint idx) {
    uint i = min(idx, 10u);
    vec4 v = f.fog_range_k[i >> 2u];
    uint c = i & 3u;
    if (c == 0u) return v.x;
    if (c == 1u) return v.y;
    if (c == 2u) return v.z;
    return v.w;
}

void main() {
    // Sample active indirect stages once before TEV loop
    vec3 ind_sample[4];
    ind_sample[0] = vec3(0.0);
    ind_sample[1] = vec3(0.0);
    ind_sample[2] = vec3(0.0);
    ind_sample[3] = vec3(0.0);
    uint num_ind = min(f.ind_meta.x, 4u);
    for (uint i = 0u; i < num_ind; i++) {
        uvec4 io = f.ind_order[i];
        if (io.x < 8u && io.y < 8u) {
            vec2 scale = vec2(exp2(-float(io.z)), exp2(-float(io.w)));
            vec2 iuv = get_tc_norm(io.x, io.y) * scale;
            vec4 s = sample_tex(io.y, iuv);
            // Flipper indirect lookup reads (A, B, G) as (S, T, U) in 0..255
            ind_sample[i] = round(clamp(s.abg, vec3(0.0), vec3(1.0)) * 255.0);
        }
    }

    ivec4 regs[4];
    regs[0] = f.tev_reg[0];
    regs[1] = f.tev_reg[1];
    regs[2] = f.tev_reg[2];
    regs[3] = f.tev_reg[3];

    vec2 ind_prev_texel = vec2(0.0);
    ivec4 last_raw_tex = ivec4(0);

    uint nstages = clamp(f.meta.x, 1u, 16u);
    uint last_c_out = 0u;
    uint last_a_out = 0u;
    for (uint s = 0u; s < nstages; s++) {
        uvec4 sa = f.stage_a[s];
        uvec4 sb = f.stage_b[s];

        uint tc_id = sa.w & 0xFFu;
        uint map_id = (sa.w >> 8u) & 0xFFu;
        uint chan_id = (sa.w >> 16u) & 0xFFu;
        uint ras_sw = (sa.w >> 24u) & 3u;
        uint tex_sw = (sa.w >> 26u) & 3u;

        // Decode indirect texture parameters for this stage
        uint ind_p = sb.y;
        uint ind_stage = ind_p & 3u;
        uint ind_fmt = (ind_p >> 2u) & 3u;
        uint ind_bias = (ind_p >> 4u) & 7u;
        uint ind_alpha_sel = (ind_p >> 7u) & 3u;
        uint ind_mtx_id = (ind_p >> 9u) & 15u;
        uint ind_wrap_s = (ind_p >> 13u) & 7u;
        uint ind_wrap_t = (ind_p >> 16u) & 7u;
        bool ind_add_prev = ((ind_p >> 19u) & 1u) != 0u;

        int bump_alpha = 0;
        if (ind_alpha_sel != 0u && ind_stage < num_ind) {
            vec3 isamp = ind_sample[ind_stage];
            float comp = (ind_alpha_sel == 1u) ? isamp.x : ((ind_alpha_sel == 2u) ? isamp.y : isamp.z);
            int mask = (ind_fmt == 0u) ? 0xF8 : ((ind_fmt == 1u) ? 0xE0 : ((ind_fmt == 2u) ? 0xF0 : 0xF8));
            bump_alpha = int(comp) & mask;
        }

        ivec4 tex = ivec4(0);
        bool has_ind = (ind_mtx_id != 0u) || (ind_wrap_s != 0u) || (ind_wrap_t != 0u) || ind_add_prev;
        if (map_id < 8u && (tc_id < 8u || has_ind)) {
            vec2 uv;
            if (!has_ind) {
                uv = get_tc_norm(tc_id, map_id);
            } else {
                vec2 inv_dims = f.tex_size[map_id].xy;
                vec2 base_texel = (tc_id < 8u) ? get_tc_texel(tc_id, map_id) : vec2(0.0);
                vec2 wrapped = vec2(
                    wrap_ind_coord(base_texel.x, ind_wrap_s),
                    wrap_ind_coord(base_texel.y, ind_wrap_t)
                );

                vec2 ind_off = vec2(0.0);
                if (ind_mtx_id != 0u && ind_stage < num_ind) {
                    vec3 ic = ind_sample[ind_stage];
                    if (ind_fmt == 1u) ic = floor(ic / 8.0);
                    else if (ind_fmt == 2u) ic = floor(ic / 16.0);
                    else if (ind_fmt == 3u) ic = floor(ic / 32.0);

                    if (ind_bias != 0u) {
                        float bv = (ind_fmt == 0u) ? -128.0 : 1.0;
                        if (ind_bias == 1u || ind_bias == 3u || ind_bias == 5u || ind_bias == 7u) ic.x += bv;
                        if (ind_bias == 2u || ind_bias == 3u || ind_bias == 6u || ind_bias == 7u) ic.y += bv;
                        if (ind_bias == 4u || ind_bias == 5u || ind_bias == 6u || ind_bias == 7u) ic.z += bv;
                    }

                    if (ind_mtx_id >= 1u && ind_mtx_id <= 3u) {
                        uint mi = ind_mtx_id - 1u;
                        vec4 r0 = f.ind_mtx_r0[mi];
                        vec4 r1 = f.ind_mtx_r1[mi];
                        ind_off = vec2(dot(r0.xyz, ic), dot(r1.xyz, ic)) * r0.w;
                    } else if (ind_mtx_id >= 5u && ind_mtx_id <= 7u) {
                        uint mi = ind_mtx_id - 5u;
                        ind_off = base_texel * ic.x * f.ind_mtx_r0[mi].w / 256.0;
                    } else if (ind_mtx_id >= 9u && ind_mtx_id <= 11u) {
                        uint mi = ind_mtx_id - 9u;
                        ind_off = base_texel * ic.y * f.ind_mtx_r0[mi].w / 256.0;
                    }
                }

                vec2 cur_texel = wrapped + ind_off;
                if (ind_add_prev) {
                    ind_prev_texel += cur_texel;
                } else {
                    ind_prev_texel = cur_texel;
                }
                uv = ind_prev_texel * inv_dims;
            }
            vec4 ts = sample_tex(map_id, uv);
            ivec4 raw_tex = ivec4(round(clamp(ts, vec4(0.0), vec4(1.0)) * 255.0));
            last_raw_tex = raw_tex;
            tex = apply_swap(raw_tex, tex_sw);
        }

        ivec4 ras = apply_swap(get_ras_color(chan_id, bump_alpha), ras_sw);
        ivec3 kc = get_kcolor(sb.x & 0xFFu);
        int ka = get_kalpha((sb.x >> 8u) & 0xFFu);

        uint ci = sa.x;
        ivec3 ca = get_color_arg(ci & 0xFFu, regs, tex, ras, kc);
        ivec3 cb = get_color_arg((ci >> 8u) & 0xFFu, regs, tex, ras, kc);
        ivec3 cc = get_color_arg((ci >> 16u) & 0xFFu, regs, tex, ras, kc);
        ivec3 cd = get_color_arg((ci >> 24u) & 0xFFu, regs, tex, ras, kc);

        uint ai = sa.y;
        int aa = get_alpha_arg(ai & 0xFFu, regs, tex, ras, ka);
        int ab = get_alpha_arg((ai >> 8u) & 0xFFu, regs, tex, ras, ka);
        int ac = get_alpha_arg((ai >> 16u) & 0xFFu, regs, tex, ras, ka);
        int ad = get_alpha_arg((ai >> 24u) & 0xFFu, regs, tex, ras, ka);

        uint ops = sa.z;
        uint c_op = ops & 0xFu;
        uint c_bias = (ops >> 4u) & 3u;
        uint c_scale = (ops >> 6u) & 3u;
        bool c_clamp = ((ops >> 8u) & 1u) != 0u;
        uint c_out = (ops >> 9u) & 3u;

        uint a_op = (ops >> 12u) & 0xFu;
        uint a_bias = (ops >> 16u) & 3u;
        uint a_scale = (ops >> 18u) & 3u;
        bool a_clamp = ((ops >> 20u) & 1u) != 0u;
        uint a_out = (ops >> 21u) & 3u;

        ivec3 cout = eval_tev_vec3(ca, cb, cc, cd, c_op, c_bias, c_scale, c_clamp);
        int aout = eval_tev_i32(aa, ab, ac, ad, a_op, a_bias, a_scale, a_clamp);

        regs[c_out].rgb = cout;
        regs[a_out].a = aout;
        last_c_out = c_out;
        last_a_out = a_out;
    }

    // Final TEV output comes from the last active stage's destination registers,
    // wrapped to 8-bit unsigned on GX hardware.
    ivec4 prev = ivec4(regs[last_c_out].rgb, regs[last_a_out].a) & 255;

    // Alpha compare
    uint acmp = f.meta.y;
    uint comp0 = acmp & 7u;
    int ref0 = int((acmp >> 4u) & 0xFFu);
    uint aop = (acmp >> 12u) & 3u;
    uint comp1 = (acmp >> 16u) & 7u;
    int ref1 = int((acmp >> 20u) & 0xFFu);

    bool p0 = eval_alpha_cmp(comp0, prev.a, ref0);
    bool p1 = eval_alpha_cmp(comp1, prev.a, ref1);
    bool alpha_ok = true;
    if (aop == 0u) alpha_ok = p0 && p1;
    else if (aop == 1u) alpha_ok = p0 || p1;
    else if (aop == 2u) alpha_ok = (p0 != p1);
    else alpha_ok = (p0 == p1);

    if (!alpha_ok) {
        discard;
    }

    float frag_z = gl_FragCoord.z;
#ifdef GX_ZTEX
    uint zt_op = f.ind_meta.y & 0xFu;
    uint zt_fmt = (f.ind_meta.y >> 4u) & 0xFFu;
    int zt_bias = int(f.ind_meta.z);
    if (zt_op != 0u) {
        int z_tex = 0;
        if (zt_fmt == 0x11u) {
            // GX_TF_Z8: replicate 8-bit depth across 24 bits (255 -> 0xFFFFFF = 1.0)
            z_tex = (last_raw_tex.a << 16) | (last_raw_tex.a << 8) | last_raw_tex.a;
        } else if (zt_fmt == 0x13u) {
            // GX_TF_Z16: high byte in A, low byte in R
            z_tex = (last_raw_tex.a << 16) | (last_raw_tex.r << 8) | last_raw_tex.a;
        } else {
            // GX_TF_Z24X8: A=Z23..16, R=Z15..8, G=Z7..0
            z_tex = (last_raw_tex.a << 16) | (last_raw_tex.r << 8) | last_raw_tex.g;
        }
        int z_out = z_tex + zt_bias;
        if (zt_op == 1u) {
            // GX_ZT_ADD
            int z_orig = int(round(clamp(gl_FragCoord.z, 0.0, 1.0) * 16777215.0));
            z_out += z_orig;
        }
        z_out = z_out & 0xFFFFFF;
        frag_z = float(z_out) / 16777215.0;
        gl_FragDepth = frag_z;
    } else {
        gl_FragDepth = gl_FragCoord.z;
    }
#endif

    vec3 rgb = vec3(prev.rgb);
    uint fog_type = f.meta.z & 0xFFu;
    if (fog_type != 0u) {
        float fog_base = ((fog_type & 0x08u) != 0u)
            ? (f.fog_params.x * frag_z)
            : (f.fog_params.x / max(f.fog_params.y - frag_z, 1e-6));
        if (((f.meta.z >> 8u) & 1u) != 0u) {
            float dx = abs(gl_FragCoord.x * f.fog_color.w - f.fog_params.w);
            float bin = clamp(dx / 32.0, 0.0, 10.0);
            uint lo = uint(floor(bin));
            uint hi = min(lo + 1u, 10u);
            float frac = bin - float(lo);
            float adj = mix(get_fog_range_k(lo), get_fog_range_k(hi), frac);
            fog_base *= adj;
        }
        float fog_f = clamp(fog_base - f.fog_params.z, 0.0, 1.0);
        uint func = fog_type & 0x07u;
        float fog_z = fog_f;
        if (func == 4u) {
            fog_z = 1.0 - exp2(-8.0 * fog_f);
        } else if (func == 5u) {
            fog_z = 1.0 - exp2(-8.0 * fog_f * fog_f);
        } else if (func == 6u) {
            fog_z = exp2(-8.0 * (1.0 - fog_f));
        } else if (func == 7u) {
            float rf = 1.0 - fog_f;
            fog_z = exp2(-8.0 * rf * rf);
        }
        rgb = mix(rgb, f.fog_color.rgb, clamp(fog_z, 0.0, 1.0));
    }

    float out_a = ((f.meta.w & 1u) != 0u)
        ? (float((f.meta.w >> 8u) & 0xFFu) / 255.0)
        : (float(prev.a) / 255.0);
    out_color = vec4(rgb / 255.0, out_a);
}
