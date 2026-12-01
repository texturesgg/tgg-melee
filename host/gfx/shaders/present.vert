#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Fullscreen triangle vertex shader for presenting XFB onto the swapchain.

layout(location = 0) out vec2 out_uv;

void main() {
    vec2 pos = vec2(
        (gl_VertexIndex == 1) ? 3.0 : -1.0,
        (gl_VertexIndex == 2) ? 3.0 : -1.0
    );
    gl_Position = vec4(pos, 0.0, 1.0);
    // SDL3 GPU NDC y=+1 is top -> uv.y=0 at top, uv.y=1 at bottom
    out_uv = vec2(pos.x * 0.5 + 0.5, 0.5 - pos.y * 0.5);
}
