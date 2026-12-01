#version 450

layout(location = 0) in vec4 in_color;

layout(set = 3, binding = 0, std140) uniform SmokeFragUniform {
    vec4 tint;
} u_frag;

layout(location = 0) out vec4 out_color;

void main() {
    out_color = in_color * u_frag.tint;
}
