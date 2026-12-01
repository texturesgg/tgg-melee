#version 450

layout(location = 0) in vec2 in_pos;
layout(location = 1) in vec4 in_color;

layout(set = 1, binding = 0, std140) uniform SmokeVertUniform {
    vec4 scale_offset;
} u_vert;

layout(location = 0) out vec4 out_color;

void main() {
    vec2 p = in_pos * u_vert.scale_offset.xy + u_vert.scale_offset.zw;
    gl_Position = vec4(p, 0.0, 1.0);
    out_color = in_color;
}
