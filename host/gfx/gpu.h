/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Low-level GPU backend interface for host/gfx.
 * Only host/gfx/gpu_*.c include <SDL3/SDL_gpu.h> so the graphics API stays isolated.
 */
#ifndef TGG_GFX_GPU_H
#define TGG_GFX_GPU_H

#include <stdbool.h>
#include <stdint.h>

typedef struct TggGpu TggGpu;

typedef struct {
    bool debug;
    bool allow_cpu_adapter;
    const char* preferred_driver; /* NULL = auto, or "vulkan" / "direct3d12" / "metal" */
} TggGpuConfig;

typedef enum {
    TGG_OP_DRAW = 0,
    TGG_OP_COPY_DISP = 1,
    TGG_OP_COPY_TEX = 2,
} TggOpKind;

typedef struct {
    uint32_t kind;          /* TggOpKind */
    uint32_t pipeline_key;  /* DRAW: 19-bit raster/depth/blend key */
    uint32_t first_index;   /* DRAW: start index in frame index buffer */
    uint32_t index_count;   /* DRAW: number of indices */

    float vp_x, vp_y, vp_w, vp_h, vp_min_z, vp_max_z;
    int32_t sc_x, sc_y, sc_w, sc_h;

    uint32_t tex_ids[8];
    uint32_t sampler_keys[8];

    uint32_t vs_globals_idx;
    uint32_t vs_lights_idx;
    uint32_t fs_tev_idx;

    /* COPY_DISP / COPY_TEX fields */
    uint32_t dst_tex_id;
    uint32_t dst_fmt;
    uint32_t src_x, src_y, src_w, src_h;
    uint32_t dst_w, dst_h;
    uint32_t clear_flags;   /* bit0=clear, bit1=color_upd, bit2=alpha_upd, bit3=z_upd */
    float clear_rgba[4];
    float clear_z;
} TggFrameOp;

typedef struct {
    uint32_t first_vert;
    uint32_t vert_count;
    uint32_t tex_id;
    uint32_t clip_enabled;
    float clip_x, clip_y, clip_w, clip_h;
} TggUi2dOp;

typedef struct {
    const void* verts;
    uint32_t vert_count;
    uint32_t vert_stride;

    const uint32_t* indices;
    uint32_t index_count;

    const TggFrameOp* ops;
    uint32_t op_count;

    const uint8_t* vs_globals;
    uint32_t vs_globals_count;
    uint32_t vs_globals_stride;
    const uint8_t* vs_lights;
    uint32_t vs_lights_count;
    uint32_t vs_lights_stride;
    const uint8_t* fs_tev;
    uint32_t fs_tev_count;
    uint32_t fs_tev_stride;

    const void* ui2d_verts;
    uint32_t ui2d_vert_count;
    uint32_t ui2d_vert_stride;
    const TggUi2dOp* ui2d_ops;
    uint32_t ui2d_op_count;
    float ui2d_left;
    float ui2d_right;

    uint32_t efb_w;
    uint32_t efb_h;
    bool present;
    uint8_t* readback_rgba; /* optional: efb_w * efb_h * 4 bytes for XFB readback */
} TggFrameSubmit;

TggGpu* tgg_gpu_create(const TggGpuConfig* cfg);
bool tgg_gpu_init_resources(TggGpu* gpu);
void tgg_gpu_destroy(TggGpu* gpu);
const char* tgg_gpu_driver_name(const TggGpu* gpu);
void tgg_gpu_show_fatal_error(const char* title, const char* message);

bool tgg_gpu_claim_window(TggGpu* gpu, void* sdl_window);
void tgg_gpu_release_window(TggGpu* gpu);
bool tgg_gpu_get_window_pixel_size(const TggGpu* gpu, uint32_t* out_w, uint32_t* out_h);

/* Texture management (1-based IDs; 0 = invalid / white fallback). */
uint32_t tgg_gpu_tex_create(TggGpu* gpu, uint32_t w, uint32_t h, uint32_t mips, bool render_target);
void tgg_gpu_tex_upload(TggGpu* gpu, uint32_t tex_id, uint32_t mip, uint32_t w, uint32_t h,
                        const uint8_t* rgba8);
void tgg_gpu_tex_destroy(TggGpu* gpu, uint32_t tex_id);

/* Submit an entire recorded frame (uploads, EFB draws, copies, optional present/readback). */
bool tgg_gpu_submit_frame(TggGpu* gpu, const TggFrameSubmit* frame);

/* M0 smoke test: draw a colored triangle into a w*h RGBA8 offscreen target
 * using the offline-compiled smoke shaders and read back RGBA8 pixels into
 * out_rgba (must be w * h * 4 bytes). Returns true on success. */
bool tgg_gpu_smoke_triangle(TggGpu* gpu, uint32_t w, uint32_t h, uint8_t* out_rgba);

#endif /* TGG_GFX_GPU_H */
