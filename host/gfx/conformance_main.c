/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Synthetic GX conformance test (ctest -R gfx-conformance): exercises the full
 * Rust GX frontend + SDL3 GPU ubershader (lighting, TEV, textures, Z-tex,
 * indirect, display lists, GXCopyTex, D3D12 sampler-heap command-buffer split,
 * and native-res ui2d) with zero game assets.
 */
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>

/* Verify C ABI struct sizes against host/gfx/src/types.rs (P0 #6). */
_Static_assert(sizeof(GXTexObj) == 64, "GXTexObj size must match host/gfx/src/types.rs");
_Static_assert(sizeof(GXTlutObj) == 40, "GXTlutObj size must match host/gfx/src/types.rs");
_Static_assert(sizeof(GXLightObj) == 64, "GXLightObj size must match host/gfx/src/types.rs");
_Static_assert(sizeof(GXColor) == 4, "GXColor size must match host/gfx/src/types.rs");
_Static_assert(sizeof(GXColorS10) == 8, "GXColorS10 size must match host/gfx/src/types.rs");
_Static_assert(sizeof(GXFogAdjTable) == 20, "GXFogAdjTable size must match host/gfx/src/types.rs");
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Lifecycle + readback + ui2d symbols exported by host/gfx (Rust staticlib). */
extern bool tgg_gfx_init_offscreen(bool allow_cpu);
extern const char* tgg_gfx_driver_name(void);
extern void tgg_gfx_begin_frame(void);
extern void tgg_gfx_set_unshown(bool unshown);
extern void tgg_gfx_end_frame(bool shown);
extern bool tgg_gfx_end_frame_readback(uint8_t* out_rgba, uint32_t w, uint32_t h);
extern void tgg_gfx_shutdown(void);

extern void tgg_gfx_ui2d_begin(float* out_left, float* out_right);
extern void tgg_gfx_ui2d_end(void);
extern void tgg_gfx_ui2d_clip(bool enabled, float x, float y, float w, float h);
extern void tgg_gfx_ui2d_tri(float x0, float y0, float x1, float y1, float x2, float y2,
                             uint8_t r, uint8_t g, uint8_t b, uint8_t a);
extern void tgg_gfx_ui2d_tris(const float* xy, uint32_t tri_count,
                              uint8_t r, uint8_t g, uint8_t b, uint8_t a);
extern void tgg_gfx_ui2d_circle(float cx, float cy, float radius,
                                uint8_t r, uint8_t g, uint8_t b, uint8_t a);
extern void tgg_gfx_ui2d_rounded_rect(float x, float y, float w, float h, float radius,
                                      float border_w, uint8_t fill_r, uint8_t fill_g,
                                      uint8_t fill_b, uint8_t fill_a, uint8_t border_r,
                                      uint8_t border_g, uint8_t border_b, uint8_t border_a);
extern void tgg_gfx_ui2d_rgba8_tex(const uint8_t* rgba8, uint16_t tex_w, uint16_t tex_h,
                                   float x, float y, float w, float h,
                                   uint8_t r, uint8_t g, uint8_t b, uint8_t a);

#define W 640u
#define H 480u

static void encode_rgba8_4x4(uint8_t out[64], const uint8_t pixels[16][4])
{
    for (int i = 0; i < 16; i++) {
        out[i * 2 + 0] = pixels[i][3]; /* A */
        out[i * 2 + 1] = pixels[i][0]; /* R */
        out[32 + i * 2 + 0] = pixels[i][1]; /* G */
        out[32 + i * 2 + 1] = pixels[i][2]; /* B */
    }
}

static void make_ortho(Mtx44 m, float t, float b, float l, float r, float n, float f)
{
    memset(m, 0, sizeof(Mtx44));
    m[0][0] = 2.0f / (r - l);
    m[0][3] = -(r + l) / (r - l);
    m[1][1] = 2.0f / (t - b);
    m[1][3] = -(t + b) / (t - b);
    m[2][2] = -1.0f / (f - n);
    m[2][3] = -f / (f - n);
    m[3][3] = 1.0f;
}

static void set_identity_mtx(void)
{
    Mtx id = {
        { 1.0f, 0.0f, 0.0f, 0.0f },
        { 0.0f, 1.0f, 0.0f, 0.0f },
        { 0.0f, 0.0f, 1.0f, 0.0f },
    };
    GXLoadPosMtxImm(id, GX_PNMTX0);
    GXLoadNrmMtxImm(id, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
}

static void reset_common_state(void)
{
    Mtx44 ortho;
    make_ortho(ortho, 0.0f, (float) H, 0.0f, (float) W, 0.0f, 1.0f);
    GXSetProjection(ortho, GX_ORTHOGRAPHIC);
    set_identity_mtx();
    GXSetViewport(0.0f, 0.0f, (float) W, (float) H, 0.0f, 1.0f);
    GXSetScissor(0, 0, W, H);
    GXSetCullMode(GX_CULL_NONE);
    GXSetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);
    GXSetZTexture(GX_ZT_DISABLE, GX_TF_Z24X8, 0);
    GXSetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_TRUE);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetDstAlpha(GX_DISABLE, 0);
    GXSetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.0f, 1.0f, (GXColor) { 0, 0, 0, 255 });
    GXSetNumIndStages(0);
    GXSetTevDirect(GX_TEVSTAGE0);
    GXSetTevDirect(GX_TEVSTAGE1);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
}

static void draw_vtx_quad_clr(float x0, float y0, float x1, float y1, float z,
                              GXColor c0, GXColor c1, GXColor c2, GXColor c3)
{
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x0, y0, z); GXColor4u8(c0.r, c0.g, c0.b, c0.a);
    GXPosition3f32(x1, y0, z); GXColor4u8(c1.r, c1.g, c1.b, c1.a);
    GXPosition3f32(x1, y1, z); GXColor4u8(c2.r, c2.g, c2.b, c2.a);
    GXPosition3f32(x0, y1, z); GXColor4u8(c3.r, c3.g, c3.b, c3.a);
    GXEnd();
}

static void draw_tex_quad(float x0, float y0, float x1, float y1, float z,
                          float u0, float v0, float u1, float v1)
{
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x0, y0, z); GXTexCoord2f32(u0, v0);
    GXPosition3f32(x1, y0, z); GXTexCoord2f32(u1, v0);
    GXPosition3f32(x1, y1, z); GXTexCoord2f32(u1, v1);
    GXPosition3f32(x0, y1, z); GXTexCoord2f32(u0, v1);
    GXEnd();
}

static void write_be_f32(uint8_t* p, float v)
{
    uint32_t u = 0;
    memcpy(&u, &v, sizeof(u));
    p[0] = (uint8_t) (u >> 24);
    p[1] = (uint8_t) (u >> 16);
    p[2] = (uint8_t) (u >> 8);
    p[3] = (uint8_t) (u & 0xFF);
}

static void put_dl_quad(uint8_t* dl, size_t* off,
                        float x0, float y0, float x1, float y1, float z)
{
    const float coords[4][5] = {
        { x0, y0, z, 0.0f, 0.0f },
        { x1, y0, z, 1.0f, 0.0f },
        { x1, y1, z, 1.0f, 1.0f },
        { x0, y1, z, 0.0f, 1.0f },
    };
    dl[(*off)++] = (uint8_t) (GX_QUADS | GX_VTXFMT0);
    dl[(*off)++] = 0;
    dl[(*off)++] = 4;
    for (int i = 0; i < 4; i++) {
        for (int c = 0; c < 5; c++) {
            write_be_f32(&dl[*off], coords[i][c]);
            *off += 4;
        }
    }
}

static const uint8_t* sample_px(const uint8_t* rgba, uint32_t x, uint32_t y)
{
    return &rgba[((size_t) y * W + x) * 4u];
}

static bool check_rgb(const char* label, const uint8_t* rgba, uint32_t x, uint32_t y,
                      int er, int eg, int eb, int tol)
{
    const uint8_t* p = sample_px(rgba, x, y);
    int dr = abs((int) p[0] - er);
    int dg = abs((int) p[1] - eg);
    int db = abs((int) p[2] - eb);
    bool ok = dr <= tol && dg <= tol && db <= tol;
    printf("  [%s] %-26s @(%3u,%3u) got=(%3u,%3u,%3u,%3u) exp=(%3d,%3d,%3d) +/-%d\n",
           ok ? "PASS" : "FAIL", label, x, y, p[0], p[1], p[2], p[3], er, eg, eb, tol);
    return ok;
}

int main(int argc, char* argv[])
{
    const char* out_ppm = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--ppm") == 0 && i + 1 < argc) {
            out_ppm = argv[++i];
        }
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            fprintf(stderr, "tgg-gfx-conformance: SDL_Init(VIDEO) failed\n");
            return 1;
        }
    }

    const char* cpu_env = getenv("TGG_CPU_GPU");
    bool allow_cpu = cpu_env == NULL || cpu_env[0] != '0';
    if (!tgg_gfx_init_offscreen(allow_cpu)) {
        fprintf(stderr, "tgg-gfx-conformance: tgg_gfx_init_offscreen failed\n");
        SDL_Quit();
        return 1;
    }
    printf("tgg-gfx-conformance: driver=%s\n", tgg_gfx_driver_name());

    /* Static synthetic textures (4x4 RGBA8 tiles, 64 bytes each) */
    uint8_t split_tex_data[64];
    {
        uint8_t px[16][4];
        for (int y = 0; y < 4; y++) {
            for (int x = 0; x < 4; x++) {
                if (x < 2) {
                    px[y * 4 + x][0] = 240; px[y * 4 + x][1] = 20;
                    px[y * 4 + x][2] = 20;  px[y * 4 + x][3] = 255;
                } else {
                    px[y * 4 + x][0] = 20;  px[y * 4 + x][1] = 220;
                    px[y * 4 + x][2] = 30;  px[y * 4 + x][3] = 255;
                }
            }
        }
        encode_rgba8_4x4(split_tex_data, px);
    }

    /* Indirect offset texture: GX_ITF_8 reads (A, B, G) as (S, T, U).
     * Set A=128 (offset 0.5 along S when scale=1/256 * mtx=1.0), B=0, G=0. */
    uint8_t ind_tex_data[64];
    {
        uint8_t px[16][4];
        for (int i = 0; i < 16; i++) {
            px[i][0] = 0;   /* R */
            px[i][1] = 0;   /* G (U) */
            px[i][2] = 0;   /* B (T) */
            px[i][3] = 128; /* A (S) */
        }
        encode_rgba8_4x4(ind_tex_data, px);
    }

    /* Z24X8 texture: left half = 0x400000 (z=0.25), right half = 0xC00000 (z=0.75) */
    uint8_t z_tex_data[64];
    {
        uint8_t px[16][4];
        for (int y = 0; y < 4; y++) {
            for (int x = 0; x < 4; x++) {
                uint8_t hi = (x < 2) ? 0x40 : 0xC0;
                px[y * 4 + x][0] = 0;  /* R = Z15..8 */
                px[y * 4 + x][1] = 0;  /* G = Z7..0 */
                px[y * 4 + x][2] = 0;  /* B */
                px[y * 4 + x][3] = hi; /* A = Z23..16 */
            }
        }
        encode_rgba8_4x4(z_tex_data, px);
    }

    /* Second dummy texture for alternating sampler binds (D3D12 heap stress) */
    uint8_t alt_tex_data[64];
    {
        uint8_t px[16][4];
        for (int i = 0; i < 16; i++) {
            px[i][0] = 60; px[i][1] = 40; px[i][2] = 120; px[i][3] = 255;
        }
        encode_rgba8_4x4(alt_tex_data, px);
    }

    /* Destination buffer address for EFB -> Texture copy */
    static uint8_t copy_buf_a[64 * 64 * 4];
    static uint8_t copy_buf_b[16 * 16 * 4];
    memset(copy_buf_a, 0x11, sizeof(copy_buf_a));
    memset(copy_buf_b, 0x22, sizeof(copy_buf_b));

    GXInit(NULL, 0);
    tgg_gfx_begin_frame();

    /* Initial clear via GXCopyDisp (clears EFB to dark slate + z=1.0) */
    GXSetCopyClear((GXColor) { 16, 20, 28, 255 }, 0x00FFFFFF);
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_TRUE);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXSetDispCopySrc(0, 0, W, H);
    GXCopyDisp(NULL, GX_TRUE);

    /* ---------------------------------------------------------------------
     * Step 0: Draw bright cyan quad at (0..64, 0..64) and capture with GXCopyTex
     * into copy_buf_a (clearing that EFB region afterward).
     * --------------------------------------------------------------------- */
    reset_common_state();
    draw_vtx_quad_clr(0.0f, 0.0f, 64.0f, 64.0f, -0.5f,
                      (GXColor) { 0, 220, 255, 255 }, (GXColor) { 0, 220, 255, 255 },
                      (GXColor) { 0, 220, 255, 255 }, (GXColor) { 0, 220, 255, 255 });
    GXSetCopyClear((GXColor) { 16, 20, 28, 255 }, 0x00FFFFFF);
    GXSetTexCopySrc(0, 0, 64, 64);
    GXSetTexCopyDst(64, 64, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(copy_buf_a, GX_TRUE);

    /* ---------------------------------------------------------------------
     * Region 1 (0..160, 0..240): Vertex-color gradient quad
     * --------------------------------------------------------------------- */
    reset_common_state();
    draw_vtx_quad_clr(0.0f, 0.0f, 160.0f, 240.0f, -0.5f,
                      (GXColor) { 255, 0, 0, 255 }, (GXColor) { 0, 255, 0, 255 },
                      (GXColor) { 0, 255, 0, 255 }, (GXColor) { 255, 0, 0, 255 });

    /* ---------------------------------------------------------------------
     * Region 2 (160..320, 0..240): Hardware diffuse + specular lighting
     * Exercises GX_AF_SPEC with diff_fn=GX_DF_CLAMP (must force GX_DF_NONE!).
     * --------------------------------------------------------------------- */
    reset_common_state();
    GXSetNumChans(2);
    GXSetChanAmbColor(GX_COLOR0A0, (GXColor) { 20, 20, 30, 255 });
    GXSetChanMatColor(GX_COLOR0A0, (GXColor) { 200, 160, 100, 255 });
    GXSetChanAmbColor(GX_COLOR1A1, (GXColor) { 0, 0, 0, 255 });
    GXSetChanMatColor(GX_COLOR1A1, (GXColor) { 255, 255, 255, 255 });

    GXLightObj l_diff, l_spec;
    memset(&l_diff, 0, sizeof(l_diff));
    memset(&l_spec, 0, sizeof(l_spec));
    GXInitLightPos(&l_diff, 240.0f, 120.0f, 200.0f);
    GXInitLightDir(&l_diff, 0.0f, 0.0f, -1.0f);
    GXInitLightAttn(&l_diff, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    GXInitLightColor(&l_diff, (GXColor) { 255, 255, 255, 255 });
    GXLoadLightObjImm(&l_diff, GX_LIGHT0);

    /* Specular light angled off-axis with Melee-style shininess attn (25, 0, -24).
     * If diff_fn weren't forced to GX_DF_NONE, this would blow out to white! */
    GXInitLightPos(&l_spec, 0.0f, 0.0f, 0.0f);
    GXInitLightDir(&l_spec, 0.707f, 0.0f, -0.707f);
    GXInitLightAttn(&l_spec, 0.0f, 0.0f, 1.0f, 25.0f, 0.0f, -24.0f);
    GXInitLightColor(&l_spec, (GXColor) { 255, 255, 255, 255 });
    GXLoadLightObjImm(&l_spec, GX_LIGHT1);

    GXSetChanCtrl(GX_COLOR0A0, GX_TRUE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
    GXSetChanCtrl(GX_COLOR1A1, GX_TRUE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT1, GX_DF_CLAMP, GX_AF_SPEC);

    GXSetNumTevStages(2);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR1A1);
    GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_ONE, GX_CC_RASC, GX_CC_CPREV);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(160.0f, 0.0f, -0.5f);   GXNormal3f32(0.0f, 0.0f, 1.0f);
    GXPosition3f32(320.0f, 0.0f, -0.5f);   GXNormal3f32(0.0f, 0.0f, 1.0f);
    GXPosition3f32(320.0f, 240.0f, -0.5f); GXNormal3f32(0.0f, 0.0f, 1.0f);
    GXPosition3f32(160.0f, 240.0f, -0.5f); GXNormal3f32(0.0f, 0.0f, 1.0f);
    GXEnd();

    /* ---------------------------------------------------------------------
     * Region 3 (320..480, 0..240): RGBA8 split texture with CLAMP + GX_NEAR
     * (tests sampler key 0 bug fix!) + alpha-blended bottom strip.
     * --------------------------------------------------------------------- */
    reset_common_state();
    GXTexObj split_tex;
    GXInitTexObj(&split_tex, split_tex_data, 4, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&split_tex, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&split_tex, GX_TEXMAP0);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    draw_tex_quad(320.0f, 0.0f, 480.0f, 240.0f, -0.5f, 0.0f, 0.0f, 1.0f, 1.0f);

    /* Alpha blend 50% blue over lower half of region 3 */
    reset_common_state();
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
    draw_vtx_quad_clr(320.0f, 140.0f, 480.0f, 240.0f, -0.5f,
                      (GXColor) { 0, 0, 255, 128 }, (GXColor) { 0, 0, 255, 128 },
                      (GXColor) { 0, 0, 255, 128 }, (GXColor) { 0, 0, 255, 128 });

    /* ---------------------------------------------------------------------
     * Region 4 (480..640, 0..240): Z-texture (gx_ztex_frag) + depth test
     * Draw blue quad at z=-0.5 (depth=0.5), then yellow Z-tex quad writing
     * depth 0.25 on left half (passes LEQUAL -> yellow) and 0.75 on right half
     * (fails LEQUAL -> stays blue).
     * --------------------------------------------------------------------- */
    reset_common_state();
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    draw_vtx_quad_clr(480.0f, 0.0f, 640.0f, 240.0f, -0.5f,
                      (GXColor) { 20, 60, 230, 255 }, (GXColor) { 20, 60, 230, 255 },
                      (GXColor) { 20, 60, 230, 255 }, (GXColor) { 20, 60, 230, 255 });

    GXTexObj z_tex;
    GXInitTexObj(&z_tex, z_tex_data, 4, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&z_tex, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&z_tex, GX_TEXMAP0);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColor(GX_TEVREG0, (GXColor) { 240, 220, 20, 255 });
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
    GXSetZTexture(GX_ZT_REPLACE, GX_TF_Z24X8, 0);
    draw_tex_quad(480.0f, 0.0f, 640.0f, 240.0f, -0.9f, 0.0f, 0.0f, 1.0f, 1.0f);

    /* ---------------------------------------------------------------------
     * Region 5 (0..213, 240..480): Indirect texture lookup warping U by +0.5
     * Base UV is (0.1, 0.5) which points to red in split_tex; indirect stage 0
     * adds ~0.5 in U so the sampled texel shifts into the green half!
     * --------------------------------------------------------------------- */
    reset_common_state();
    GXTexObj ind_tex;
    GXInitTexObj(&ind_tex, ind_tex_data, 4, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&ind_tex, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&split_tex, GX_TEXMAP0);
    GXLoadTexObj(&ind_tex, GX_TEXMAP1);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    GXSetNumIndStages(1);
    GXSetIndTexOrder(GX_INDTEXSTAGE0, GX_TEXCOORD0, GX_TEXMAP1);
    GXSetIndTexCoordScale(GX_INDTEXSTAGE0, GX_ITS_1, GX_ITS_1);
    f32 ind_mtx[2][3] = {
        { 0.5f, 0.0f, 0.0f },
        { 0.0f, 0.0f, 0.0f },
    };
    /* Offset = (128/256) * (0.5 * 2^4) / 4 = 0.5 * 8 / 4 = +1.0? Wait:
     * gx.frag: off = ind_mtx * (ind_sample * scale) / tex_size.
     * With tex_size=4, ind_sample.x=128, mtx=0.5, scale_exp=2^-2 (0.25):
     * off_px = 0.5 * 0.25 * 128 = 16? Wait: ind_mtx_r0 stores mtx * 2^(scale_exp - 17)?
     * Let's check: scale_exp=1 -> 2^(1-17)*128 = 2^-9; wait: gx.frag uses scale = 2^(scale_exp)
     * in pack.rs! Let's use scale_exp=-4: 0.5 * 2^-4 * 128 = 4.0 px -> / 4 = +1.0?
     * Even simpler: scale_exp=-5 -> 0.5 * (1/32) * 128 = 2.0 px -> 2.0 / 4.0 = +0.5 UV! */
    GXSetIndTexMtx(GX_ITM_0, ind_mtx, -5);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXSetTevIndirect(GX_TEVSTAGE0, GX_INDTEXSTAGE0, GX_ITF_8, GX_ITB_NONE,
                     GX_ITM_0, GX_ITW_OFF, GX_ITW_OFF, GX_FALSE, GX_FALSE, GX_ITBA_OFF);
    draw_tex_quad(0.0f, 240.0f, 213.0f, 480.0f, -0.5f, 0.1f, 0.5f, 0.1f, 0.5f);

    /* ---------------------------------------------------------------------
     * Region 6 (213..426, 240..480): D3D12 sampler-heap split stress (>2048
     * sampler descriptors + mid-frame 1-sampler GXCopyTex misalignment) +
     * GXCallDisplayList sampling the GXCopyTex render target (copy_buf_a).
     * --------------------------------------------------------------------- */
    reset_common_state();
    GXTexObj alt_tex;
    GXInitTexObj(&alt_tex, alt_tex_data, 4, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&alt_tex, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);

    /* 280 alternating sampler/texture draws = 2,240 D3D12 sampler descriptors
     * (> 2048 heap limit), with a 1-sampler GXCopyTex right in the middle! */
    for (int i = 0; i < 280; i++) {
        GXLoadTexObj((i & 1) ? &alt_tex : &split_tex, GX_TEXMAP0);
        draw_tex_quad(213.0f, 240.0f, 225.0f, 252.0f, -0.5f, 0.0f, 0.0f, 1.0f, 1.0f);
        if (i == 140) {
            GXSetTexCopySrc(213, 240, 16, 16);
            GXSetTexCopyDst(16, 16, GX_TF_RGBA8, GX_FALSE);
            GXCopyTex(copy_buf_b, GX_FALSE);
        }
    }

    /* Now draw copy_buf_a via a compiled GX display list into region 6 */
    GXTexObj copy_tex;
    GXInitTexObj(&copy_tex, copy_buf_a, 64, 64, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&copy_tex, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&copy_tex, GX_TEXMAP0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    uint8_t dl[128];
    memset(dl, 0, sizeof(dl));
    size_t dl_len = 0;
    put_dl_quad(dl, &dl_len, 213.0f, 240.0f, 426.0f, 480.0f, -0.5f);
    GXCallDisplayList(dl, (u32) dl_len);

    /* Copy EFB -> XFB */
    GXSetDispCopySrc(0, 0, W, H);
    GXCopyDisp(NULL, GX_FALSE);

    /* ---------------------------------------------------------------------
     * Region 7 (426..640, 240..480): Native-res ui2d overlay (tri + circle + clip)
     * --------------------------------------------------------------------- */
    float ui_l = 0.0f, ui_r = 640.0f;
    tgg_gfx_ui2d_begin(&ui_l, &ui_r);
    /* Orange rectangle via two triangles */
    tgg_gfx_ui2d_tri(436.0f, 250.0f, 630.0f, 250.0f, 630.0f, 470.0f, 230, 110, 20, 255);
    tgg_gfx_ui2d_tri(436.0f, 250.0f, 630.0f, 470.0f, 436.0f, 470.0f, 230, 110, 20, 255);
    /* White SDF circle centered at (533, 360), radius 40 */
    tgg_gfx_ui2d_circle(533.0f, 360.0f, 40.0f, 255, 255, 255, 255);
    /* Clipped magenta rect: clip restricts it to x=440..500, y=410..460 */
    tgg_gfx_ui2d_clip(true, 440.0f, 410.0f, 60.0f, 50.0f);
    tgg_gfx_ui2d_tri(436.0f, 400.0f, 630.0f, 400.0f, 630.0f, 470.0f, 220, 30, 200, 255);
    tgg_gfx_ui2d_tri(436.0f, 400.0f, 630.0f, 470.0f, 436.0f, 470.0f, 220, 30, 200, 255);
    tgg_gfx_ui2d_clip(false, 0.0f, 0.0f, 0.0f, 0.0f);
    tgg_gfx_ui2d_end();

    uint8_t* rgba = calloc((size_t) W * H, 4);
    if (rgba == NULL || !tgg_gfx_end_frame_readback(rgba, W, H)) {
        fprintf(stderr, "tgg-gfx-conformance: frame submit/readback FAILED\n");
        free(rgba);
        tgg_gfx_shutdown();
        SDL_Quit();
        return 1;
    }

    if (out_ppm != NULL) {
        FILE* f = fopen(out_ppm, "wb");
        if (f != NULL) {
            fprintf(f, "P6\n%u %u\n255\n", W, H);
            for (uint32_t i = 0; i < W * H; i++) {
                fwrite(&rgba[i * 4], 1, 3, f);
            }
            fclose(f);
        }
    }

    bool ok = true;
    /* Region 1: vertex-color gradient (left=red, mid=yellowish, right=green) */
    ok &= check_rgb("r1_vtx_left_red", rgba, 8, 120, 242, 13, 0, 12);
    ok &= check_rgb("r1_vtx_mid_blend", rgba, 80, 120, 127, 127, 0, 10);
    ok &= check_rgb("r1_vtx_right_green", rgba, 152, 120, 13, 242, 0, 12);

    /* Region 2: diffuse + GX_AF_SPEC (off-axis spec must be ~0, NOT blown out to 255!) */
    ok &= check_rgb("r2_lit_diffuse_nospec_blow", rgba, 240, 120, 200, 160, 100, 15);

    /* Region 3: CLAMP+GX_NEAR split texture (sharp red/green seam!) + 50% blue blend */
    ok &= check_rgb("r3_near_left_red", rgba, 396, 60, 240, 20, 20, 6);
    ok &= check_rgb("r3_near_right_green", rgba, 404, 60, 20, 220, 30, 6);
    ok &= check_rgb("r3_blend_left_purple", rgba, 360, 190, 120, 10, 138, 10);

    /* Region 4: Z-texture (left passes depth -> yellow; right fails depth -> blue) */
    ok &= check_rgb("r4_ztex_near_yellow", rgba, 520, 120, 240, 220, 20, 8);
    ok &= check_rgb("r4_ztex_far_blue", rgba, 600, 120, 20, 60, 230, 8);

    /* Region 5: Indirect warp shifts red UV into green half */
    ok &= check_rgb("r5_indirect_warped_green", rgba, 106, 360, 20, 220, 30, 8);

    /* Region 6: GXCopyTex + display list + >2048 D3D12 sampler heap split survival */
    ok &= check_rgb("r6_copytex_dl_split_cyan", rgba, 320, 360, 0, 220, 255, 8);

    /* Region 7: ui2d tri + SDF circle + scissor clip */
    ok &= check_rgb("r7_ui2d_orange_bg", rgba, 460, 300, 230, 110, 20, 8);
    ok &= check_rgb("r7_ui2d_white_circle", rgba, 533, 360, 255, 255, 255, 4);
    ok &= check_rgb("r7_ui2d_clip_inside", rgba, 470, 435, 220, 30, 200, 8);
    ok &= check_rgb("r7_ui2d_clip_outside", rgba, 560, 435, 230, 110, 20, 8);

    /* ---------------------------------------------------------------------
     * Frame 2a (unshown rollback frame): draw a full-screen bright lime quad
     * and GXCopyTex into copy_buf_b, then flush as unshown (shown=false).
     * Unshown rollback frames must drop all GPU work cleanly without touching
     * EFB, XFB, or existing EFB copies.
     * --------------------------------------------------------------------- */
    tgg_gfx_begin_frame();
    tgg_gfx_set_unshown(true);
    reset_common_state();
    draw_vtx_quad_clr(0.0f, 0.0f, (float) W, (float) H, -0.5f,
                      (GXColor) { 40, 240, 60, 255 }, (GXColor) { 40, 240, 60, 255 },
                      (GXColor) { 40, 240, 60, 255 }, (GXColor) { 40, 240, 60, 255 });
    GXSetTexCopySrc(0, 0, 64, 64);
    GXSetTexCopyDst(16, 16, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(copy_buf_b, GX_FALSE);
    GXSetDispCopySrc(0, 0, W, H);
    GXCopyDisp(NULL, GX_TRUE);
    tgg_gfx_end_frame(false);

    /* ---------------------------------------------------------------------
     * Frame 2b (shown):
     * - Overwrite copy_buf_a CPU memory with solid magenta (same 64x64 dims)
     *   and call GXInvalidateTexAll(): verifies P0 #4 (stale EFB copy evicted
     *   by probe hash so CPU texture data wins instead of old cyan EFB copy).
     * - Sample (32, 32): verifies Frame 2a's unshown lime draw was dropped
     *   (EFB still has Frame 1's left-red gradient, NOT lime!).
     * - Sample copy_buf_b: verifies Frame 2a's unshown GXCopyTex did NOT
     *   overwrite Frame 1's capture with lime.
     * --------------------------------------------------------------------- */
    {
        uint8_t mag_tile[64];
        uint8_t px[16][4];
        for (int i = 0; i < 16; i++) {
            px[i][0] = 230; px[i][1] = 20; px[i][2] = 210; px[i][3] = 255;
        }
        encode_rgba8_4x4(mag_tile, px);
        for (size_t off = 0; off + 64 <= sizeof(copy_buf_a); off += 64) {
            memcpy(copy_buf_a + off, mag_tile, 64);
        }
    }
    GXInvalidateTexAll();

    tgg_gfx_begin_frame();
    reset_common_state();
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);

    /* Left half (100..300, 100..300): reused copy_buf_a -> must be magenta, NOT cyan! */
    GXTexObj reused_tex;
    GXInitTexObj(&reused_tex, copy_buf_a, 64, 64, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&reused_tex, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&reused_tex, GX_TEXMAP0);
    draw_tex_quad(100.0f, 100.0f, 300.0f, 300.0f, -0.5f, 0.0f, 0.0f, 1.0f, 1.0f);

    /* Right half (340..540, 100..300): copy_buf_b -> must retain Frame 1 capture, NOT lime! */
    GXTexObj kept_copy_tex;
    GXInitTexObj(&kept_copy_tex, copy_buf_b, 16, 16, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&kept_copy_tex, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&kept_copy_tex, GX_TEXMAP0);
    draw_tex_quad(340.0f, 100.0f, 540.0f, 300.0f, -0.5f, 0.0f, 0.0f, 1.0f, 1.0f);

    /* Pass 5 Dolphin fidelity probes along the bottom strip (y = 330..450):
     * 1) Last TEV stage writes GX_TEVREG1 (not GX_TEVPREV): must output GX_TEVREG1. */
    reset_common_state();
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColor(GX_TEVPREV, (GXColor){ 0, 0, 0, 255 });
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);
    GXColor c_yel = { 250, 230, 30, 255 };
    draw_vtx_quad_clr(20.0f, 330.0f, 140.0f, 450.0f, -0.5f, c_yel, c_yel, c_yel, c_yel);

    /* 2) GX_COLOR0 (not GX_COLOR0A0) still exposes full in_clr0.a via RASA (Dolphin c2r[]). */
    reset_common_state();
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASA);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXColor c_a200 = { 10, 20, 30, 200 };
    draw_vtx_quad_clr(160.0f, 330.0f, 280.0f, 450.0f, -0.5f, c_a200, c_a200, c_a200, c_a200);

    /* 3) GXSetTexCoordScaleManually(ss=1, ts=1) treats UV as texel coords on 4x4 split_tex:
     *    UV (1.0, 1.0) -> (1/4, 1/4) = (0.25, 0.25) -> left half = RED (240, 20, 20).
     *    (Without manual scaling or with wrong 1/ss direction, UV 1.0 samples right half GREEN.) */
    reset_common_state();
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    GXSetTexCoordScaleManually(GX_TEXCOORD0, GX_TRUE, 1, 1);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXLoadTexObj(&split_tex, GX_TEXMAP0);
    draw_tex_quad(300.0f, 330.0f, 420.0f, 450.0f, -0.5f, 1.0f, 1.0f, 1.0f, 1.0f);
    GXSetTexCoordScaleManually(GX_TEXCOORD0, GX_FALSE, 0, 0);

    /* 4) GXSetDstAlpha(GX_TRUE, 0) + SRC_ALPHA/INVSRCALPHA blend must blend RGB using
     *    fragment alpha (~128/255) while writing constant 0 to EFB alpha. */
    reset_common_state();
    GXSetAlphaUpdate(GX_TRUE);
    GXColor c_grn = { 0, 200, 0, 255 };
    draw_vtx_quad_clr(440.0f, 330.0f, 560.0f, 450.0f, -0.5f, c_grn, c_grn, c_grn, c_grn);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, 0);
    GXSetDstAlpha(GX_TRUE, 0);
    GXColor c_red_half = { 200, 0, 0, 128 };
    draw_vtx_quad_clr(440.0f, 330.0f, 560.0f, 450.0f, -0.5f, c_red_half, c_red_half, c_red_half, c_red_half);
    GXSetDstAlpha(GX_FALSE, 0);

    GXSetDispCopySrc(0, 0, W, H);
    GXCopyDisp(NULL, GX_FALSE);

    if (!tgg_gfx_end_frame_readback(rgba, W, H)) {
        fprintf(stderr, "tgg-gfx-conformance: frame 2 readback FAILED\n");
        ok = false;
    } else {
        /* (8, 120) must still be Frame 1's left-red gradient, untouched by unshown Frame 2a */
        ok &= check_rgb("f2_unshown_draw_dropped", rgba, 8, 120, 242, 13, 0, 12);
        ok &= check_rgb("f2_reused_ptr_evicted_mag", rgba, 200, 200, 230, 20, 210, 8);
        /* Left quarter of copy_buf_b holds split_tex's red half from Frame 1 (not Frame 2a lime) */
        ok &= check_rgb("f2_unshown_copy_dropped", rgba, 360, 150, 240, 20, 20, 12);
        ok &= check_rgb("f2_tev_last_reg_out", rgba, 80, 390, 250, 230, 30, 6);
        ok &= check_rgb("f2_ras_color0_has_alpha", rgba, 220, 390, 200, 200, 200, 6);
        ok &= check_rgb("f2_manual_tc_scale", rgba, 360, 390, 240, 20, 20, 6);
        ok &= check_rgb("f2_dst_alpha_blend_rgb", rgba, 500, 390, 100, 100, 0, 8);
        uint8_t dst_a = rgba[(390u * W + 500u) * 4u + 3u];
        printf("  probe %-26s @(%3u,%3u): A=%3u (exp 0)\n", "f2_dst_alpha_wrote_zero", 500u, 390u, dst_a);
        if (dst_a != 0) {
            fprintf(stderr, "  FAIL f2_dst_alpha_wrote_zero: expected A=0, got %u\n", dst_a);
            ok = false;
        }
    }

    /* ---------------------------------------------------------------------
     * Frame 3 (unshown pass preserves pre-queued GXCopyDisp(clear=true)):
     * Simulate Melee's frame boundary where r.ops[0] is the previous frame's
     * GXCopyDisp(clear=true), followed by an unshown rollback/catch-up pass
     * (set_unshown(true) .. set_unshown(false)), followed by the next frame's
     * draws at the SAME resolution (no resize). The blue quad at z=-0.9 is
     * behind Frame 2's yellow quad (z=-0.5), so it only passes depth if the
     * pre-queued GXCopyDisp(clear=true) survived the unshown pass.
     * --------------------------------------------------------------------- */
    tgg_gfx_begin_frame();
    reset_common_state();
    GXSetCopyClear((GXColor) { 0, 0, 0, 255 }, 0x00FFFFFF);
    GXSetDispCopySrc(0, 0, W, H);
    GXCopyDisp(NULL, GX_TRUE);
    tgg_gfx_set_unshown(true);
    draw_vtx_quad_clr(0.0f, 0.0f, (float) W, (float) H, -0.1f,
                      (GXColor) { 255, 0, 255, 255 }, (GXColor) { 255, 0, 255, 255 },
                      (GXColor) { 255, 0, 255, 255 }, (GXColor) { 255, 0, 255, 255 });
    tgg_gfx_set_unshown(false);
    GXColor c_blu = { 20, 90, 240, 255 };
    draw_vtx_quad_clr(20.0f, 330.0f, 140.0f, 450.0f, -0.9f, c_blu, c_blu, c_blu, c_blu);
    GXCopyDisp(NULL, GX_FALSE);

    /* ui2d SDF rounded rect + direct RGBA8 texture + batched tris probes on Frame 3 */
    static const uint8_t rgba_2x2[16] = {
          0, 220, 240, 255,   240,  40,  40, 255,
         40, 220,  40, 255,   240, 220,  30, 255,
    };
    static const float batch_quad_xy[12] = {
        200.0f, 200.0f, 300.0f, 200.0f, 300.0f, 260.0f,
        200.0f, 200.0f, 300.0f, 260.0f, 200.0f, 260.0f,
    };
    tgg_gfx_ui2d_begin(&ui_l, &ui_r);
    tgg_gfx_ui2d_rounded_rect(200.0f, 60.0f, 160.0f, 100.0f, 24.0f, 4.0f,
                              30, 80, 200, 255, 240, 200, 40, 255);
    tgg_gfx_ui2d_rgba8_tex(rgba_2x2, 2, 2, 400.0f, 60.0f, 120.0f, 120.0f, 255, 255, 255, 255);
    tgg_gfx_ui2d_tris(batch_quad_xy, 2, 180, 50, 220, 255);
    tgg_gfx_ui2d_end();

    if (!tgg_gfx_end_frame_readback(rgba, W, H)) {
        fprintf(stderr, "tgg-gfx-conformance: frame 3 unshown-preserve readback FAILED\n");
        ok = false;
    } else {
        ok &= check_rgb("f3_unshown_kept_cdisp_z", rgba, 80, 390, 20, 90, 240, 8);
        ok &= check_rgb("f3_ui2d_rrect_fill", rgba, 280, 110, 30, 80, 200, 6);
        ok &= check_rgb("f3_ui2d_rrect_border", rgba, 280, 62, 240, 200, 40, 8);
        ok &= check_rgb("f3_ui2d_rrect_corner_out", rgba, 202, 62, 0, 0, 0, 6);
        ok &= check_rgb("f3_ui2d_rgba8_tl_cyan", rgba, 415, 75, 0, 220, 240, 8);
        ok &= check_rgb("f3_ui2d_rgba8_br_yellow", rgba, 505, 165, 240, 220, 30, 8);
        ok &= check_rgb("f3_ui2d_batched_tris", rgba, 250, 230, 180, 50, 220, 6);
    }

    /* ---------------------------------------------------------------------
     * Frame 4 (resize preserves prior XFB instead of flashing black):
     * Start with r.ops[0] = GXCopyDisp(clear=true) and resize EFB/XFB from
     * 640x480 -> 1280x960. XFB must retain Frame 3's blue strip (scaled)
     * rather than flashing black from the newly allocated empty EFB.
     * --------------------------------------------------------------------- */
    tgg_gfx_begin_frame();
    reset_common_state();
    GXSetCopyClear((GXColor) { 0, 0, 0, 255 }, 0x00FFFFFF);
    GXSetDispCopySrc(0, 0, W, H);
    GXCopyDisp(NULL, GX_TRUE);
    GXColor c_org = { 240, 140, 20, 255 };
    draw_vtx_quad_clr(20.0f, 330.0f, 140.0f, 450.0f, -0.5f, c_org, c_org, c_org, c_org);

    const uint32_t W2 = W * 2u;
    const uint32_t H2 = H * 2u;
    uint8_t* rgba2 = calloc((size_t) W2 * H2 * 4u, 1);
    if (rgba2 == NULL || !tgg_gfx_end_frame_readback(rgba2, W2, H2)) {
        fprintf(stderr, "tgg-gfx-conformance: frame 4 resize readback FAILED\n");
        ok = false;
    } else {
        /* XFB must preserve Frame 3's blue strip @ (80*2, 390*2) = (160, 780), NOT black! */
        uint32_t px = 160u;
        uint32_t py = 780u;
        const uint8_t* p = rgba2 + ((size_t) py * W2 + px) * 4u;
        printf("  probe %-26s @(%3u,%3u): RGB=(%3u,%3u,%3u) exp=( 20, 90,240)\n",
               "f4_resize_keeps_prev_xfb", px, py, p[0], p[1], p[2]);
        if (abs((int) p[0] - 20) > 10 || abs((int) p[1] - 90) > 10 || abs((int) p[2] - 240) > 10) {
            fprintf(stderr, "  FAIL f4_resize_keeps_prev_xfb\n");
            ok = false;
        }
    }
    free(rgba2);

    free(rgba);
    tgg_gfx_shutdown();
    SDL_Quit();

    if (!ok) {
        fprintf(stderr, "tgg-gfx-conformance: FAILED\n");
        return 2;
    }
    printf("tgg-gfx-conformance: OK\n");
    return 0;
}
