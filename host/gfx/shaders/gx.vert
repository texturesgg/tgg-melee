#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Canonical GameCube GX vertex ubershader for host/gfx.

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec3 in_nrm;
layout(location = 2) in vec4 in_clr0;
layout(location = 3) in vec4 in_clr1;
layout(location = 4) in vec4 in_uv01;
layout(location = 5) in vec4 in_uv23;
layout(location = 6) in vec4 in_uv45;
layout(location = 7) in vec4 in_uv67;
layout(location = 8) in uvec4 in_mtx;
layout(location = 9) in vec3 in_binrm;
layout(location = 10) in vec3 in_tangent;
layout(location = 11) in vec2 in_screen_off;
// in_mtx.x = pn_mtx_idx (raw GX id: 0,3..27)
// in_mtx.y = tex_mtx_idx[0..3] packed (8 bits each)
// in_mtx.z = tex_mtx_idx[4..7] packed (8 bits each)
// in_mtx.w = flags:
//   bit 0     = has per-vertex pn_mtx
//   bits 1..8 = has per-vertex tex_mtx[0..7]
//   bit 9     = point/line corner U offset
//   bit 10    = point/line corner V offset

layout(set = 1, binding = 0, std140) uniform VsGlobals {
    mat4 proj;
    vec4 pos_mtx[30];      // 10 * 3 rows
    vec4 nrm_mtx[30];      // 10 * 3 rows (.xyz used)
    vec4 tex_mtx[30];      // 10 * 3 rows (GX_TEXMTX0..9)
    vec4 pt_tex_mtx[60];   // 20 * 3 rows (GX_PTTEXMTX0..19)
    uvec4 meta;            // x=cur_pn_slot, y=num_chans, z=num_tex_gens, w=has_nrms|(has_binrms<<1)|(line_pt_tc_mask<<8)
    vec4 chan_amb[2];
    vec4 chan_mat[2];
    uvec4 chan_ctrl[4];    // 0=CLR0, 1=CLR1, 2=ALP0, 3=ALP1
                           // x: bit0=enable, bit1=amb_src, bit2=mat_src, bits3..4=diff_fn, bits5..6=attn_fn
                           // y: light_mask
    uvec4 tex_gen[8];      // x=func, y=src_param, z=mtx, w=(post_mtx & 0xFF) | (norm ? 0x100 : 0)
    vec4 tex_scale[8];     // xy = manual scale (1.0 when automatic)
    vec4 line_point;       // x=tex_off_u, y=tex_off_v, zw=unused
} g;

struct GxLight {
    vec4 color;
    vec4 pos;
    vec4 dir;
    vec4 cos_attn;
    vec4 dist_attn;
};

layout(set = 1, binding = 1, std140) uniform VsLights {
    GxLight lights[8];
} lbuf;

layout(location = 0) out vec4 out_clr0;
layout(location = 1) out vec4 out_clr1;
layout(location = 2) out vec3 out_tc0;
layout(location = 3) out vec3 out_tc1;
layout(location = 4) out vec3 out_tc2;
layout(location = 5) out vec3 out_tc3;
layout(location = 6) out vec3 out_tc4;
layout(location = 7) out vec3 out_tc5;
layout(location = 8) out vec3 out_tc6;
layout(location = 9) out vec3 out_tc7;

vec3 mul_pos_mtx(uint slot, vec4 v) {
    uint b = slot * 3u;
    return vec3(
        dot(g.pos_mtx[b + 0u], v),
        dot(g.pos_mtx[b + 1u], v),
        dot(g.pos_mtx[b + 2u], v)
    );
}

vec3 mul_nrm_mtx(uint slot, vec3 n) {
    uint b = slot * 3u;
    return vec3(
        dot(g.nrm_mtx[b + 0u].xyz, n),
        dot(g.nrm_mtx[b + 1u].xyz, n),
        dot(g.nrm_mtx[b + 2u].xyz, n)
    );
}

vec3 mul_tex_mtx_id(uint mtx_id, vec4 v) {
    if (mtx_id == 60u) {
        return v.xyz;
    }
    if (mtx_id < 30u) {
        uint slot = min(mtx_id / 3u, 9u);
        return mul_pos_mtx(slot, v);
    }
    uint slot = min((mtx_id - 30u) / 3u, 9u);
    uint b = slot * 3u;
    return vec3(
        dot(g.tex_mtx[b + 0u], v),
        dot(g.tex_mtx[b + 1u], v),
        dot(g.tex_mtx[b + 2u], v)
    );
}

vec3 mul_pt_mtx(uint post_mtx, vec3 v) {
    if (post_mtx == 125u || post_mtx < 64u) {
        return v;
    }
    uint slot = min((post_mtx - 64u) / 3u, 19u);
    uint b = slot * 3u;
    vec4 v4 = vec4(v, 1.0);
    return vec3(
        dot(g.pt_tex_mtx[b + 0u], v4),
        dot(g.pt_tex_mtx[b + 1u], v4),
        dot(g.pt_tex_mtx[b + 2u], v4)
    );
}

vec4 eval_channel(uint ctrl_idx, uint clr_idx, vec3 mv_pos, vec3 mv_nrm) {
    uvec4 ctrl = g.chan_ctrl[ctrl_idx];
    uint flags = ctrl.x;
    bool enable = (flags & 1u) != 0u;
    uint amb_src = (flags >> 1u) & 1u;
    uint mat_src = (flags >> 2u) & 1u;
    uint diff_fn = (flags >> 3u) & 3u;
    uint attn_fn = (flags >> 5u) & 3u;
    uint lmask = ctrl.y;

    vec4 vtx_clr = (clr_idx == 0u) ? in_clr0 : in_clr1;
    vec4 mat = (mat_src == 1u) ? vtx_clr : g.chan_mat[clr_idx];
    if (!enable) {
        return mat;
    }

    vec4 amb = (amb_src == 1u) ? vtx_clr : g.chan_amb[clr_idx];
    vec4 accum = amb;

    for (uint i = 0u; i < 8u; i++) {
        if ((lmask & (1u << i)) == 0u) {
            continue;
        }
        GxLight lt = lbuf.lights[i];
        vec3 to_light = lt.pos.xyz - mv_pos;
        float dist2 = dot(to_light, to_light);
        float dist = sqrt(dist2);
        vec3 ldir = (dist > 0.0) ? (to_light / dist) : vec3(0.0);

        float attn = 1.0;
        if (attn_fn == 1u) {
            // GX_AF_SPOT
            float cosine = max(0.0, dot(ldir, lt.dir.xyz));
            float ca = dot(lt.cos_attn.xyz, vec3(1.0, cosine, cosine * cosine));
            float da = dot(lt.dist_attn.xyz, vec3(1.0, dist, dist2));
            attn = (da != 0.0) ? max(0.0, ca / da) : 0.0;
        } else if (attn_fn == 0u) {
            // GX_AF_SPEC
            float ndotl = dot(mv_nrm, ldir);
            float hdot = (ndotl >= 0.0) ? max(0.0, dot(mv_nrm, lt.dir.xyz)) : 0.0;
            float ca = dot(lt.cos_attn.xyz, vec3(1.0, hdot, hdot * hdot));
            vec3 datt_v = (diff_fn != 0u && length(lt.dist_attn.xyz) > 0.0)
                ? normalize(lt.dist_attn.xyz)
                : lt.dist_attn.xyz;
            float da = max(0.0, dot(datt_v, vec3(1.0, hdot, hdot * hdot)));
            attn = (da != 0.0) ? max(0.0, ca / da) : 0.0;
        }

        float diff = 1.0;
        if (diff_fn == 1u) {
            // GX_DF_SIGN
            diff = dot(ldir, mv_nrm);
        } else if (diff_fn == 2u) {
            // GX_DF_CLAMP
            diff = max(0.0, dot(ldir, mv_nrm));
        }

        accum += (attn * diff) * lt.color;
    }

    return mat * clamp(accum, vec4(0.0), vec4(1.0));
}

vec2 get_vtx_uv(uint idx) {
    if (idx == 0u) return in_uv01.xy;
    if (idx == 1u) return in_uv01.zw;
    if (idx == 2u) return in_uv23.xy;
    if (idx == 3u) return in_uv23.zw;
    if (idx == 4u) return in_uv45.xy;
    if (idx == 5u) return in_uv45.zw;
    if (idx == 6u) return in_uv67.xy;
    return in_uv67.zw;
}

uint get_vtx_tex_mtx(uint i) {
    if (i < 4u) {
        return (in_mtx.y >> (i * 8u)) & 0xFFu;
    }
    return (in_mtx.z >> ((i - 4u) * 8u)) & 0xFFu;
}

void main() {
    uint pn_slot = ((in_mtx.w & 1u) != 0u) ? min(in_mtx.x / 3u, 9u) : g.meta.x;
    vec3 mv_pos = mul_pos_mtx(pn_slot, vec4(in_pos, 1.0));
    vec3 mv_nrm = vec3(0.0, 0.0, 1.0);
    if ((g.meta.w & 1u) != 0u) {
        vec3 tn = mul_nrm_mtx(pn_slot, in_nrm);
        float len = length(tn);
        mv_nrm = (len > 0.0) ? (tn / len) : vec3(0.0, 0.0, 1.0);
    }

    vec4 clip_pos = g.proj * vec4(mv_pos, 1.0);
    clip_pos.xy += in_screen_off * clip_pos.w;
    gl_Position = clip_pos;

    // Color channels 0 & 1
    vec4 c0 = vec4(0.0);
    vec4 c1 = vec4(0.0);
    if (g.meta.y >= 1u) {
        c0.rgb = eval_channel(0u, 0u, mv_pos, mv_nrm).rgb;
        c0.a = eval_channel(2u, 0u, mv_pos, mv_nrm).a;
    }
    if (g.meta.y >= 2u) {
        c1.rgb = eval_channel(1u, 1u, mv_pos, mv_nrm).rgb;
        c1.a = eval_channel(3u, 1u, mv_pos, mv_nrm).a;
    }
    out_clr0 = c0;
    out_clr1 = c1;

    // TexCoord generation (up to 8 coords; stored as (s, t, q) where q=1 for 2D)
    vec3 tc[8];
    for (uint i = 0u; i < 8u; i++) {
        tc[i] = vec3(0.0, 0.0, 1.0);
    }
    uint num_tg = min(g.meta.z, 8u);
    uint lp_tc_mask = (g.meta.w >> 8u) & 0xFFu;
    for (uint i = 0u; i < num_tg; i++) {
        uvec4 tg = g.tex_gen[i];
        uint func = tg.x;
        uint src_param = tg.y;
        uint mtx_id = tg.z;
        uint post_mtx = tg.w & 0xFFu;
        bool do_norm = (tg.w & 0x100u) != 0u;

        // Per-vertex tex matrix index overrides state mtx_id
        if (((in_mtx.w >> (1u + i)) & 1u) != 0u) {
            mtx_id = get_vtx_tex_mtx(i);
        }

        // Source vector
        vec4 src = vec4(0.0, 0.0, 1.0, 1.0);
        if (src_param == 0u) {
            src = vec4(in_pos, 1.0);
        } else if (src_param == 1u) {
            src = vec4(in_nrm, 1.0);
        } else if (src_param == 2u) {
            src = vec4(in_binrm, 1.0);
        } else if (src_param == 3u) {
            src = vec4(in_tangent, 1.0);
        } else if (src_param >= 4u && src_param <= 11u) {
            src = vec4(get_vtx_uv(src_param - 4u), 1.0, 1.0);
        } else if (src_param >= 12u && src_param <= 18u) {
            uint ref_i = src_param - 12u;
            src = vec4(tc[ref_i], 1.0);
        } else if (src_param == 19u) {
            src = c0;
        } else if (src_param == 20u) {
            src = c1;
        }

        vec3 proj_tc = vec3(0.0, 0.0, 1.0);
        if (func >= 2u && func <= 9u) {
            // GX_TG_BUMP0..7: emboss bump offset along tangent/binormal
            uint light_idx = func - 2u;
            vec3 to_l = lbuf.lights[light_idx].pos.xyz - mv_pos;
            float ldist = length(to_l);
            vec3 bump_ldir = (ldist > 0.0) ? (to_l / ldist) : vec3(0.0);
            vec3 bump_tan = mul_nrm_mtx(pn_slot, in_tangent);
            vec3 bump_bin = mul_nrm_mtx(pn_slot, in_binrm);
            vec2 base_uv = (src.z != 0.0) ? (src.xy / src.z) : src.xy;
            proj_tc = vec3(
                base_uv.x + dot(bump_ldir, bump_tan),
                base_uv.y + dot(bump_ldir, bump_bin),
                1.0
            );
        } else {
            vec3 tmp = vec3(0.0, 0.0, 1.0);
            if (func == 0u) {
                // GX_TG_MTX3x4
                tmp = mul_tex_mtx_id(mtx_id, src);
            } else if (func == 1u) {
                // GX_TG_MTX2x4
                tmp = mul_tex_mtx_id(mtx_id, src);
                tmp.z = 1.0;
            } else if (func == 10u) {
                // GX_TG_SRTG (uses R,G of color channel)
                tmp = vec3(src.xy, 1.0);
            }

            if (do_norm) {
                float l = length(tmp);
                if (l > 0.0) {
                    tmp /= l;
                }
            }

            proj_tc = mul_pt_mtx(post_mtx, tmp);
            if (func != 0u) {
                proj_tc.z = 1.0;
            }
            proj_tc.xy *= g.tex_scale[i].xy;
        }

        // Line / point texcoord offset (GXEnableTexOffsets)
        if ((lp_tc_mask & (1u << i)) != 0u) {
            if ((in_mtx.w & (1u << 9u)) != 0u) {
                proj_tc.x += g.line_point.x * proj_tc.z;
            }
            if ((in_mtx.w & (1u << 10u)) != 0u) {
                proj_tc.y += g.line_point.y * proj_tc.z;
            }
        }

        tc[i] = proj_tc;
    }

    out_tc0 = tc[0];
    out_tc1 = tc[1];
    out_tc2 = tc[2];
    out_tc3 = tc[3];
    out_tc4 = tc[4];
    out_tc5 = tc[5];
    out_tc6 = tc[6];
    out_tc7 = tc[7];
}
