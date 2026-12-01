#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Canonical GameCube GX integer-TEV fragment ubershader for host/gfx.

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
    uvec4 meta;             // x=num_stages, y=alpha_cmp_packed, z=fog_type|(adj<<8), w=flags
    ivec4 tev_reg[4];       // initial PREV, REG0, REG1, REG2 (S10: -1024..1023)
    ivec4 tev_kcolor[4];    // K0..K3 (0..255)
    uvec4 swap_table[4];    // each uvec4: (r_ch, g_ch, b_ch, a_ch) in 0..3
    vec4 fog_params;        // x=A, y=B, z=C, w=unused
    vec4 fog_color;         // rgb in 0..255
    uvec4 stage_a[16];      // x=color_in(4x8), y=alpha_in(4x8), z=ops_packed, w=order_swap_packed
    uvec4 stage_b[16];      // x=kcolor_sel | (kalpha_sel<<8)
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

ivec4 get_ras_color(uint chan) {
    vec4 c = vec4(0.0);
    if (chan == 4u) {
        c = in_clr0;
    } else if (chan == 5u) {
        c = in_clr1;
    } else if (chan == 0u) {
        c = vec4(in_clr0.rgb, 0.0);
    } else if (chan == 1u) {
        c = vec4(in_clr1.rgb, 0.0);
    } else if (chan == 2u) {
        c = vec4(0.0, 0.0, 0.0, in_clr0.a);
    } else if (chan == 3u) {
        c = vec4(0.0, 0.0, 0.0, in_clr1.a);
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
    ivec3 c8 = c & 255;
    ivec3 ce = c8 + (c8 >> 7);
    ivec3 blend = (a * (256 - ce) + b * ce + ((op == 1u) ? 127 : 128)) >> 8;
    int bias_v = (bias == 1u) ? 128 : ((bias == 2u) ? -128 : 0);
    ivec3 res = (op == 1u) ? (d - blend + bias_v) : (d + blend + bias_v);
    if (scale == 1u) res = res * 2;
    else if (scale == 2u) res = res * 4;
    else if (scale == 3u) res = res >> 1;
    if (do_clamp) {
        return clamp(res, ivec3(0), ivec3(255));
    }
    return clamp(res, ivec3(-1024), ivec3(1023));
}

int eval_tev_i32(int a, int b, int c, int d, uint op, uint bias, uint scale, bool do_clamp) {
    int c8 = c & 255;
    int ce = c8 + (c8 >> 7);
    int blend = (a * (256 - ce) + b * ce + ((op == 1u) ? 127 : 128)) >> 8;
    int bias_v = (bias == 1u) ? 128 : ((bias == 2u) ? -128 : 0);
    int res = (op == 1u) ? (d - blend + bias_v) : (d + blend + bias_v);
    if (scale == 1u) res = res * 2;
    else if (scale == 2u) res = res * 4;
    else if (scale == 3u) res = res >> 1;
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

void main() {
    ivec4 regs[4];
    regs[0] = f.tev_reg[0];
    regs[1] = f.tev_reg[1];
    regs[2] = f.tev_reg[2];
    regs[3] = f.tev_reg[3];

    uint nstages = clamp(f.meta.x, 1u, 16u);
    for (uint s = 0u; s < nstages; s++) {
        uvec4 sa = f.stage_a[s];
        uvec4 sb = f.stage_b[s];

        uint tc_id = sa.w & 0xFFu;
        uint map_id = (sa.w >> 8u) & 0xFFu;
        uint chan_id = (sa.w >> 16u) & 0xFFu;
        uint ras_sw = (sa.w >> 24u) & 3u;
        uint tex_sw = (sa.w >> 26u) & 3u;

        ivec4 tex = ivec4(0);
        if (map_id < 8u && tc_id < 8u) {
            vec2 uv = get_tc(tc_id);
            vec4 ts = sample_tex(map_id, uv);
            tex = apply_swap(ivec4(round(clamp(ts, vec4(0.0), vec4(1.0)) * 255.0)), tex_sw);
        }

        ivec4 ras = apply_swap(get_ras_color(chan_id), ras_sw);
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
    }

    // Final TEVPREV output wraps to 8-bit unsigned on GX hardware
    ivec4 prev = regs[0] & 255;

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

    vec3 rgb = vec3(prev.rgb);
    uint fog_type = f.meta.z & 0xFFu;
    if (fog_type != 0u) {
        float z = gl_FragCoord.z;
        float fog_base = ((fog_type & 0x08u) != 0u)
            ? (f.fog_params.x * z)
            : (f.fog_params.x / max(f.fog_params.y - z, 1e-6));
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

    out_color = vec4(rgb / 255.0, float(prev.a) / 255.0);
}
