/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Internal definitions shared across host/gfx/gpu_*.c translation units.
 * Only host/gfx/gpu_*.c include this header (and <SDL3/SDL_gpu.h>).
 */
#ifndef TGG_GFX_GPU_INTERNAL_H
#define TGG_GFX_GPU_INTERNAL_H

#include "gpu.h"
#include "tgg_shaders.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_messagebox.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_video.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EFB_LOGICAL_W 640u
#define EFB_LOGICAL_H 480u
#define PIPE_HASH_INIT 256u
#define SAMP_HASH_INIT 256u
#define TEX_TABLE_INIT 512u
/* SDL 3.4.20 D3D12 uses a 2048-entry sampler heap and only checks for overflow
 * before writing a whole binding batch (up to 8 samplers), so mid-frame 1-sampler
 * binds (copy_tex, blit, ui2d) can misalign the cursor and overrun the heap.
 * Split into a fresh command buffer comfortably below 2048. */
#define D3D12_SAFE_SAMPLER_DESC_BUDGET 1536u

typedef struct {
    SDL_GPUTexture* tex;
    uint32_t w;
    uint32_t h;
    uint32_t mips;
    bool render_target;
} TexSlot;

typedef struct {
    bool used;
    uint32_t key;
    SDL_GPUGraphicsPipeline* pipe;
} PipeEntry;

typedef struct {
    bool used;
    uint32_t key;
    SDL_GPUSampler* sampler;
} SampEntry;

typedef struct {
    uint32_t tex_id;
    uint32_t mip;
    uint32_t w;
    uint32_t h;
    uint32_t offset;
} PendingTexUpload;

struct TggGpu {
    SDL_GPUDevice* device;
    SDL_GPUShaderFormat shader_formats;
    SDL_Window* window;

    /* Core GX & helper shaders (compiled once on first use) */
    bool shaders_ready;
    bool resources_failed;
    SDL_GPUShader* gx_vs;
    SDL_GPUShader* gx_fs;
    SDL_GPUShader* gx_ztex_fs;
    SDL_GPUShader* present_vs;
    SDL_GPUShader* present_fs;
    SDL_GPUShader* clear_vs;
    SDL_GPUShader* clear_fs;
    SDL_GPUShader* copy_tex_fs;
    SDL_GPUShader* ui2d_vs;
    SDL_GPUShader* ui2d_fs;

    /* EFB & XFB textures (dynamic N*x internal resolution + widescreen) */
    uint32_t efb_w;
    uint32_t efb_h;
    SDL_GPUTexture* efb_color;
    SDL_GPUTexture* efb_depth;
    SDL_GPUTexture* xfb_color;
    SDL_GPUTexture* prev_xfb_color;
    uint32_t prev_xfb_w;
    uint32_t prev_xfb_h;
    SDL_GPUTexture* white_tex;
    SDL_GPUSampler* linear_sampler;
    bool efb_initialized;
    bool skip_first_copy_disp_blit;

    /* Pipelines (growable open-addressing table) */
    PipeEntry* pipes;
    uint32_t pipe_cap;
    uint32_t pipe_count;
    SDL_GPUGraphicsPipeline* clear_pipes[8];
    uint8_t clear_pipe_failed_mask;
    SDL_GPUGraphicsPipeline* copy_tex_pipe;
    SDL_GPUGraphicsPipeline* present_pipe;
    SDL_GPUTextureFormat present_pipe_fmt;
    SDL_GPUGraphicsPipeline* ui2d_pipe_xfb;
    SDL_GPUGraphicsPipeline* ui2d_pipe_swap;
    SDL_GPUTextureFormat ui2d_pipe_swap_fmt;

    /* Samplers (growable open-addressing table) */
    SampEntry* samplers;
    uint32_t samp_cap;
    uint32_t samp_count;

    /* Texture table (1-based; slot 0 unused/invalid; grows dynamically) */
    TexSlot* textures;
    uint32_t tex_cap;
    uint32_t tex_next_hint;

    /* Growable frame geometry & transfer buffers */
    SDL_GPUBuffer* vbuf;
    uint32_t vbuf_cap;
    SDL_GPUBuffer* ibuf;
    uint32_t ibuf_cap;
    SDL_GPUBuffer* ui2d_vbuf;
    uint32_t ui2d_vbuf_cap;
    SDL_GPUTransferBuffer* xfer_up;
    uint32_t xfer_up_cap;
    SDL_GPUTransferBuffer* xfer_down;
    uint32_t xfer_down_cap;

    /* Batched texture upload staging arena (flushed once per frame submit) */
    uint8_t* tex_stage_bytes;
    size_t tex_stage_len;
    size_t tex_stage_cap;
    PendingTexUpload* tex_uploads;
    uint32_t tex_upload_count;
    uint32_t tex_upload_cap;
    SDL_GPUTransferBuffer* tex_xfer_up;
    uint32_t tex_xfer_up_cap;
};

static inline TexSlot* tgg_gpu_get_tex_slot(TggGpu* gpu, uint32_t tex_id)
{
    if (tex_id == 0 || tex_id >= gpu->tex_cap || gpu->textures == NULL) {
        return NULL;
    }
    TexSlot* s = &gpu->textures[tex_id];
    return s->tex != NULL ? s : NULL;
}

SDL_GPUShader* tgg_gpu_create_shader(TggGpu* gpu, const TggShaderBlob* blob);
bool tgg_gpu_ensure_xfer_up(TggGpu* gpu, uint32_t size);
bool tgg_gpu_ensure_xfer_down(TggGpu* gpu, uint32_t size);
bool tgg_gpu_flush_tex_uploads(TggGpu* gpu, SDL_GPUCommandBuffer* cmd);
bool tgg_gpu_ensure_geom_buffers(TggGpu* gpu, uint32_t vbytes, uint32_t ibytes);
bool tgg_gpu_ensure_ui2d_vbuf(TggGpu* gpu, uint32_t bytes);
bool tgg_gpu_ensure_efb_targets(TggGpu* gpu, uint32_t w, uint32_t h);
bool tgg_gpu_ensure_resources(TggGpu* gpu);

SDL_GPUGraphicsPipeline* tgg_gpu_get_gx_pipeline(TggGpu* gpu, uint32_t key);
SDL_GPUGraphicsPipeline* tgg_gpu_get_clear_pipeline(TggGpu* gpu, uint32_t mask3);
SDL_GPUGraphicsPipeline* tgg_gpu_get_present_pipeline(TggGpu* gpu, SDL_GPUTextureFormat fmt);
SDL_GPUGraphicsPipeline* tgg_gpu_get_ui2d_pipeline(TggGpu* gpu, SDL_GPUTextureFormat fmt,
                                                   bool is_swapchain);
SDL_GPUSampler* tgg_gpu_get_sampler(TggGpu* gpu, uint32_t key);

#endif /* TGG_GFX_GPU_INTERNAL_H */
