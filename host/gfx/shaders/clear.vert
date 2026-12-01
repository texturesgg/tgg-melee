#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Fullscreen triangle vertex shader for scissor-clipped EFB color/depth clears.

layout(set = 1, binding = 0, std140) uniform ClearVs {
    vec4 params; // x = clear_z
} u;

void main() {
    vec2 pos = vec2(
        (gl_VertexIndex == 1) ? 3.0 : -1.0,
        (gl_VertexIndex == 2) ? 3.0 : -1.0
    );
    gl_Position = vec4(pos, u.params.x, 1.0);
}
