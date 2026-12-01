#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// Constant color fragment shader for scissor-clipped EFB clears.

layout(set = 3, binding = 0, std140) uniform ClearFs {
    vec4 color;
} u;

layout(location = 0) out vec4 out_color;

void main() {
    out_color = u.color;
}
