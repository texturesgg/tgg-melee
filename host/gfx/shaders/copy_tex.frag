#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// EFB -> texture copy format conversion shader (GXCopyTex).

layout(location = 0) in vec2 in_uv;
layout(set = 2, binding = 0) uniform sampler2D u_efb;

layout(set = 3, binding = 0, std140) uniform CopyTexParams {
    vec4 uv_rect; // xy = offset, zw = size in normalized EFB UVs
    uvec4 meta;   // x = GXTexFmt (dst format)
} u;

layout(location = 0) out vec4 out_color;

float quant4(float v) {
    return floor(clamp(v, 0.0, 1.0) * 15.0 + 0.5) / 15.0;
}

float intensity_y(vec3 rgb) {
    return clamp(dot(rgb, vec3(0.257, 0.504, 0.098)) + (16.0 / 255.0), 0.0, 1.0);
}

void main() {
    vec2 uv = u.uv_rect.xy + in_uv * u.uv_rect.zw;
    vec4 c = texture(u_efb, uv);
    uint fmt = u.meta.x;

    if (fmt == 0x00u) { // GX_TF_I4
        float i = quant4(intensity_y(c.rgb));
        out_color = vec4(i, i, i, i);
    } else if (fmt == 0x01u) { // GX_TF_I8
        float i = intensity_y(c.rgb);
        out_color = vec4(i, i, i, i);
    } else if (fmt == 0x02u) { // GX_TF_IA4
        float i = quant4(intensity_y(c.rgb));
        out_color = vec4(i, i, i, quant4(c.a));
    } else if (fmt == 0x03u) { // GX_TF_IA8
        float i = intensity_y(c.rgb);
        out_color = vec4(i, i, i, c.a);
    } else if (fmt == 0x04u) { // GX_TF_RGB565
        out_color = vec4(c.rgb, 1.0);
    } else if (fmt == 0x20u) { // GX_CTF_R4
        float r = quant4(c.r);
        out_color = vec4(r, r, r, r);
    } else if (fmt == 0x22u) { // GX_CTF_RA4
        float r = quant4(c.r);
        out_color = vec4(r, r, r, quant4(c.a));
    } else if (fmt == 0x23u) { // GX_CTF_RA8
        out_color = vec4(c.r, c.r, c.r, c.a);
    } else if (fmt == 0x27u) { // GX_CTF_A8
        out_color = vec4(c.a, c.a, c.a, c.a);
    } else if (fmt == 0x28u) { // GX_CTF_R8
        out_color = vec4(c.r, c.r, c.r, c.r);
    } else if (fmt == 0x29u) { // GX_CTF_G8
        out_color = vec4(c.g, c.g, c.g, c.g);
    } else if (fmt == 0x2Au) { // GX_CTF_B8
        out_color = vec4(c.b, c.b, c.b, c.b);
    } else if (fmt == 0x2Bu) { // GX_CTF_RG8
        out_color = vec4(c.g, c.g, c.g, c.r);
    } else if (fmt == 0x2Cu) { // GX_CTF_GB8
        out_color = vec4(c.b, c.b, c.b, c.g);
    } else {
        // GX_TF_RGBA8, GX_TF_RGB5A3, etc.
        out_color = c;
    }
}
