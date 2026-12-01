#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Present XFB texture to swapchain (opaque RGB, alpha forced to 1.0).

layout(location = 0) in vec2 in_uv;
layout(set = 2, binding = 0) uniform sampler2D u_xfb;
layout(location = 0) out vec4 out_color;

void main() {
    vec3 rgb = texture(u_xfb, in_uv).rgb;
    out_color = vec4(rgb, 1.0);
}
