#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Native-resolution 2D UI fragment shader (solid, image, glyph mask, SDF circles & rounded rects).

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec4 in_border_color;
layout(location = 3) in vec4 in_params;
layout(location = 4) in vec2 in_extra;

layout(set = 2, binding = 0) uniform sampler2D u_tex;

layout(location = 0) out vec4 out_color;

void main() {
    // Evaluate derivatives and texture fetch in uniform control flow.
    vec4 texel = texture(u_tex, in_uv);
    float dist = length(in_uv);
    float aa = max(fwidth(dist) * 0.75, 1e-4);
    float rr_aa = max(0.25 * (fwidth(in_uv.x) + fwidth(in_uv.y)), 1e-4);

    float mode = in_params.x;
    vec4 col = in_color;
    if (mode < 0.5) {
        // 0: Solid colored polygon/rect/line/triangle
        col = in_color;
    } else if (mode < 1.5) {
        // 1: Textured image tinted by in_color
        col = texel * in_color;
    } else if (mode < 2.5) {
        // 2: Font glyph alpha mask
        col = vec4(in_color.rgb, in_color.a * texel.a);
    } else if (mode < 3.5) {
        // 3: Analytical SDF filled circle (radius in in_params.y)
        float r = in_params.y;
        float cov = 1.0 - smoothstep(r - aa, r + aa, dist);
        col = vec4(in_color.rgb, in_color.a * cov);
    } else if (mode < 4.5) {
        // 4: Analytical SDF circle ring (inner in in_params.y, outer in in_params.z)
        float r_in = in_params.y;
        float r_out = in_params.z;
        float outer_cov = 1.0 - smoothstep(r_out - aa, r_out + aa, dist);
        float inner_cov = (r_in > 0.0) ? smoothstep(r_in - aa, r_in + aa, dist) : 1.0;
        col = vec4(in_color.rgb, in_color.a * outer_cov * inner_cov);
    } else {
        // 5: Analytical SDF rounded rectangle (in_uv = local coords centered at rect center;
        //    in_params.y = half_w, in_params.z = half_h, in_params.w = corner radius;
        //    in_extra.x = border_w; in_color = fill; in_border_color = border)
        vec2 half_ext = vec2(in_params.y, in_params.z);
        float r = in_params.w;
        float bw = in_extra.x;
        vec2 q = abs(in_uv) - (half_ext - vec2(r));
        float sd = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
        float outer_cov = 1.0 - smoothstep(-rr_aa, rr_aa, sd);
        if (bw > 0.0 && in_border_color.a > 0.0) {
            float bmask = smoothstep(-bw - rr_aa, -bw + rr_aa, sd);
            float ba = in_border_color.a * bmask;
            vec4 fb = vec4(in_color.rgb * in_color.a, in_color.a);
            vec4 bb = vec4(in_border_color.rgb * ba, ba);
            vec4 over = bb + fb * (1.0 - ba);
            float out_a = over.a * outer_cov;
            vec3 out_rgb = (over.a > 1e-5) ? (over.rgb / over.a) : vec3(0.0);
            col = vec4(out_rgb, out_a);
        } else {
            col = vec4(in_color.rgb, in_color.a * outer_cov);
        }
    }

    if (col.a <= 0.0) {
        discard;
    }
    out_color = col;
}
