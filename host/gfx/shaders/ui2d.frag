#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Native-resolution 2D UI fragment shader (solid, image, glyph mask, SDF circles).

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec4 in_params;

layout(set = 2, binding = 0) uniform sampler2D u_tex;

layout(location = 0) out vec4 out_color;

void main() {
    // Evaluate derivatives and texture fetch in uniform control flow.
    vec4 texel = texture(u_tex, in_uv);
    float dist = length(in_uv);
    float aa = max(fwidth(dist) * 0.75, 1e-4);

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
    } else {
        // 4: Analytical SDF circle ring (inner in in_params.y, outer in in_params.z)
        float r_in = in_params.y;
        float r_out = in_params.z;
        float outer_cov = 1.0 - smoothstep(r_out - aa, r_out + aa, dist);
        float inner_cov = (r_in > 0.0) ? smoothstep(r_in - aa, r_in + aa, dist) : 1.0;
        col = vec4(in_color.rgb, in_color.a * outer_cov * inner_cov);
    }

    if (col.a <= 0.0) {
        discard;
    }
    out_color = col;
}
