#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Native-resolution 2D UI vertex shader backing tgg/draw.h.

layout(location = 0) in vec2 in_pos;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_color;
layout(location = 3) in vec4 in_border_color;
layout(location = 4) in vec4 in_params;
layout(location = 5) in vec2 in_extra;

layout(std140, set = 1, binding = 0) uniform Ui2dGlobals {
    vec4 bounds; // (left, right, top=0, bottom=480)
} u;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_color;
layout(location = 2) out vec4 out_border_color;
layout(location = 3) out vec4 out_params;
layout(location = 4) out vec2 out_extra;

void main() {
    float inv_w = 1.0 / max(u.bounds.y - u.bounds.x, 1e-4);
    float inv_h = 1.0 / max(u.bounds.w - u.bounds.z, 1e-4);
    float ndc_x = 2.0 * (in_pos.x - u.bounds.x) * inv_w - 1.0;
    float ndc_y = 1.0 - 2.0 * (in_pos.y - u.bounds.z) * inv_h;
    gl_Position = vec4(ndc_x, ndc_y, 0.0, 1.0);
    out_uv = in_uv;
    out_color = in_color;
    out_border_color = in_border_color;
    out_params = in_params;
    out_extra = in_extra;
}
