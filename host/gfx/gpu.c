/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * SDL3 GPU backend for host/gfx.
 * This is the only translation unit that includes <SDL3/SDL_gpu.h>.
 */
#include "gpu.h"
#include "tgg_shaders.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_video.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EFB_LOGICAL_W 640u
#define EFB_LOGICAL_H 480u
#define MAX_TEXTURES 4096u
#define PIPE_HASH_INIT 256u
#define SAMP_HASH_SIZE 256u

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

struct TggGpu {
    SDL_GPUDevice* device;
    SDL_GPUShaderFormat shader_formats;
    SDL_Window* window;

    /* Core GX & helper shaders (compiled once on first use) */
    bool shaders_ready;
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
    SDL_GPUTexture* white_tex;
    SDL_GPUSampler* linear_sampler;
    bool efb_initialized;

    /* Pipelines (growable open-addressing table) */
    PipeEntry* pipes;
    uint32_t pipe_cap;
    uint32_t pipe_count;
    SDL_GPUGraphicsPipeline* clear_pipes[8];
    SDL_GPUGraphicsPipeline* copy_tex_pipe;
    SDL_GPUGraphicsPipeline* present_pipe;
    SDL_GPUTextureFormat present_pipe_fmt;
    SDL_GPUGraphicsPipeline* ui2d_pipe_xfb;
    SDL_GPUGraphicsPipeline* ui2d_pipe_swap;
    SDL_GPUTextureFormat ui2d_pipe_swap_fmt;

    /* Samplers */
    SampEntry samplers[SAMP_HASH_SIZE];

    /* Texture table (1-based) */
    TexSlot textures[MAX_TEXTURES];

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
};

static SDL_GPUShader* create_shader_from_blob(TggGpu* gpu, const TggShaderBlob* blob)
{
    SDL_GPUShaderCreateInfo info = { 0 };
    info.stage = blob->stage == TGG_SHADER_STAGE_VERTEX
                     ? SDL_GPU_SHADERSTAGE_VERTEX
                     : SDL_GPU_SHADERSTAGE_FRAGMENT;
    info.num_samplers = blob->num_samplers;
    info.num_storage_textures = blob->num_storage_textures;
    info.num_storage_buffers = blob->num_storage_buffers;
    info.num_uniform_buffers = blob->num_uniform_buffers;

    if ((gpu->shader_formats & SDL_GPU_SHADERFORMAT_SPIRV) != 0) {
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.code = blob->spv;
        info.code_size = blob->spv_size;
        info.entrypoint = blob->entry;
    } else if ((gpu->shader_formats & SDL_GPU_SHADERFORMAT_DXIL) != 0) {
        info.format = SDL_GPU_SHADERFORMAT_DXIL;
        info.code = blob->dxil;
        info.code_size = blob->dxil_size;
        info.entrypoint = blob->entry;
    } else if ((gpu->shader_formats & SDL_GPU_SHADERFORMAT_MSL) != 0) {
        info.format = SDL_GPU_SHADERFORMAT_MSL;
        info.code = blob->msl;
        info.code_size = blob->msl_size;
        info.entrypoint = blob->msl_entry;
    } else {
        fprintf(stderr, "tgg-gfx: no supported shader format (mask=0x%x)\n",
                gpu->shader_formats);
        return NULL;
    }

    SDL_GPUShader* shader = SDL_CreateGPUShader(gpu->device, &info);
    if (shader == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_CreateGPUShader(%s) failed: %s\n",
                blob->name, SDL_GetError());
    }
    return shader;
}

static bool ensure_xfer_up(TggGpu* gpu, uint32_t size)
{
    if (size <= gpu->xfer_up_cap && gpu->xfer_up != NULL) {
        return true;
    }
    uint32_t new_cap = gpu->xfer_up_cap ? gpu->xfer_up_cap : (4u * 1024u * 1024u);
    while (new_cap < size) {
        new_cap *= 2u;
    }
    if (gpu->xfer_up != NULL) {
        SDL_ReleaseGPUTransferBuffer(gpu->device, gpu->xfer_up);
    }
    SDL_GPUTransferBufferCreateInfo info = { 0 };
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = new_cap;
    gpu->xfer_up = SDL_CreateGPUTransferBuffer(gpu->device, &info);
    if (gpu->xfer_up == NULL) {
        gpu->xfer_up_cap = 0;
        return false;
    }
    gpu->xfer_up_cap = new_cap;
    return true;
}

static bool ensure_xfer_down(TggGpu* gpu, uint32_t size)
{
    if (size <= gpu->xfer_down_cap && gpu->xfer_down != NULL) {
        return true;
    }
    if (gpu->xfer_down != NULL) {
        SDL_ReleaseGPUTransferBuffer(gpu->device, gpu->xfer_down);
    }
    SDL_GPUTransferBufferCreateInfo info = { 0 };
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = size;
    gpu->xfer_down = SDL_CreateGPUTransferBuffer(gpu->device, &info);
    if (gpu->xfer_down == NULL) {
        gpu->xfer_down_cap = 0;
        return false;
    }
    gpu->xfer_down_cap = size;
    return true;
}

static bool ensure_geom_buffers(TggGpu* gpu, uint32_t vbytes, uint32_t ibytes)
{
    if (vbytes > gpu->vbuf_cap || gpu->vbuf == NULL) {
        uint32_t new_cap = gpu->vbuf_cap ? gpu->vbuf_cap : (2u * 1024u * 1024u);
        while (new_cap < vbytes) {
            new_cap *= 2u;
        }
        if (gpu->vbuf != NULL) {
            SDL_ReleaseGPUBuffer(gpu->device, gpu->vbuf);
        }
        SDL_GPUBufferCreateInfo bi = { 0 };
        bi.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
        bi.size = new_cap;
        gpu->vbuf = SDL_CreateGPUBuffer(gpu->device, &bi);
        if (gpu->vbuf == NULL) {
            gpu->vbuf_cap = 0;
            return false;
        }
        gpu->vbuf_cap = new_cap;
    }
    if (ibytes > gpu->ibuf_cap || gpu->ibuf == NULL) {
        uint32_t new_cap = gpu->ibuf_cap ? gpu->ibuf_cap : (512u * 1024u);
        while (new_cap < ibytes) {
            new_cap *= 2u;
        }
        if (gpu->ibuf != NULL) {
            SDL_ReleaseGPUBuffer(gpu->device, gpu->ibuf);
        }
        SDL_GPUBufferCreateInfo bi = { 0 };
        bi.usage = SDL_GPU_BUFFERUSAGE_INDEX;
        bi.size = new_cap;
        gpu->ibuf = SDL_CreateGPUBuffer(gpu->device, &bi);
        if (gpu->ibuf == NULL) {
            gpu->ibuf_cap = 0;
            return false;
        }
        gpu->ibuf_cap = new_cap;
    }
    return true;
}

static bool ensure_efb_targets(TggGpu* gpu, uint32_t w, uint32_t h)
{
    if (w < EFB_LOGICAL_W) w = EFB_LOGICAL_W;
    if (h < EFB_LOGICAL_H) h = EFB_LOGICAL_H;
    if (w > 4096u) w = 4096u;
    if (h > 3072u) h = 3072u;
    if (gpu->efb_color != NULL && gpu->efb_w == w && gpu->efb_h == h) {
        return true;
    }
    if (gpu->efb_color != NULL) {
        SDL_WaitForGPUIdle(gpu->device);
        SDL_ReleaseGPUTexture(gpu->device, gpu->efb_color);
        gpu->efb_color = NULL;
    }
    if (gpu->efb_depth != NULL) {
        SDL_ReleaseGPUTexture(gpu->device, gpu->efb_depth);
        gpu->efb_depth = NULL;
    }
    if (gpu->xfb_color != NULL) {
        SDL_ReleaseGPUTexture(gpu->device, gpu->xfb_color);
        gpu->xfb_color = NULL;
    }

    SDL_GPUTextureCreateInfo ti = { 0 };
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    gpu->efb_color = SDL_CreateGPUTexture(gpu->device, &ti);
    gpu->xfb_color = SDL_CreateGPUTexture(gpu->device, &ti);

    SDL_GPUTextureCreateInfo di = { 0 };
    di.type = SDL_GPU_TEXTURETYPE_2D;
    di.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    di.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    di.width = w;
    di.height = h;
    di.layer_count_or_depth = 1;
    di.num_levels = 1;
    di.sample_count = SDL_GPU_SAMPLECOUNT_1;
    gpu->efb_depth = SDL_CreateGPUTexture(gpu->device, &di);

    if (!gpu->efb_color || !gpu->efb_depth || !gpu->xfb_color) {
        fprintf(stderr, "tgg-gfx: failed creating EFB/XFB targets (%ux%u): %s\n",
                w, h, SDL_GetError());
        return false;
    }
    gpu->efb_w = w;
    gpu->efb_h = h;
    gpu->efb_initialized = false;
    return true;
}

static bool ensure_renderer_resources(TggGpu* gpu)
{
    if (gpu->shaders_ready) {
        return true;
    }
    gpu->gx_vs = create_shader_from_blob(gpu, &tgg_shader_gx_vert);
    gpu->gx_fs = create_shader_from_blob(gpu, &tgg_shader_gx_frag);
    gpu->gx_ztex_fs = create_shader_from_blob(gpu, &tgg_shader_gx_ztex_frag);
    gpu->present_vs = create_shader_from_blob(gpu, &tgg_shader_present_vert);
    gpu->present_fs = create_shader_from_blob(gpu, &tgg_shader_present_frag);
    gpu->clear_vs = create_shader_from_blob(gpu, &tgg_shader_clear_vert);
    gpu->clear_fs = create_shader_from_blob(gpu, &tgg_shader_clear_frag);
    gpu->copy_tex_fs = create_shader_from_blob(gpu, &tgg_shader_copy_tex_frag);
    gpu->ui2d_vs = create_shader_from_blob(gpu, &tgg_shader_ui2d_vert);
    gpu->ui2d_fs = create_shader_from_blob(gpu, &tgg_shader_ui2d_frag);
    if (!gpu->gx_vs || !gpu->gx_fs || !gpu->gx_ztex_fs || !gpu->present_vs || !gpu->present_fs ||
        !gpu->clear_vs || !gpu->clear_fs || !gpu->copy_tex_fs || !gpu->ui2d_vs || !gpu->ui2d_fs)
    {
        return false;
    }

    SDL_GPUColorTargetDescription copy_ct = { 0 };
    copy_ct.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUGraphicsPipelineCreateInfo copy_pi = { 0 };
    copy_pi.vertex_shader = gpu->present_vs;
    copy_pi.fragment_shader = gpu->copy_tex_fs;
    copy_pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    copy_pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    copy_pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    copy_pi.target_info.color_target_descriptions = &copy_ct;
    copy_pi.target_info.num_color_targets = 1;
    gpu->copy_tex_pipe = SDL_CreateGPUGraphicsPipeline(gpu->device, &copy_pi);
    if (!gpu->copy_tex_pipe) {
        fprintf(stderr, "tgg-gfx: failed creating copy_tex_pipe: %s\n", SDL_GetError());
        return false;
    }

    if (!ensure_efb_targets(gpu, EFB_LOGICAL_W, EFB_LOGICAL_H)) {
        return false;
    }

    SDL_GPUTextureCreateInfo wi = { 0 };
    wi.type = SDL_GPU_TEXTURETYPE_2D;
    wi.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    wi.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    wi.width = 1;
    wi.height = 1;
    wi.layer_count_or_depth = 1;
    wi.num_levels = 1;
    wi.sample_count = SDL_GPU_SAMPLECOUNT_1;
    gpu->white_tex = SDL_CreateGPUTexture(gpu->device, &wi);

    SDL_GPUSamplerCreateInfo si = { 0 };
    si.min_filter = SDL_GPU_FILTER_LINEAR;
    si.mag_filter = SDL_GPU_FILTER_LINEAR;
    si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    si.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    si.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    gpu->linear_sampler = SDL_CreateGPUSampler(gpu->device, &si);

    if (!gpu->white_tex || !gpu->linear_sampler) {
        fprintf(stderr, "tgg-gfx: failed creating fallback texture/sampler: %s\n", SDL_GetError());
        return false;
    }

    /* Upload 1x1 white fallback texel */
    if (!ensure_xfer_up(gpu, 4)) {
        return false;
    }
    uint8_t* ptr = (uint8_t*) SDL_MapGPUTransferBuffer(gpu->device, gpu->xfer_up, true);
    if (ptr != NULL) {
        ptr[0] = 255;
        ptr[1] = 255;
        ptr[2] = 255;
        ptr[3] = 255;
        SDL_UnmapGPUTransferBuffer(gpu->device, gpu->xfer_up);
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device);
        if (cmd != NULL) {
            SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
            SDL_GPUTextureTransferInfo src = { 0 };
            src.transfer_buffer = gpu->xfer_up;
            src.pixels_per_row = 1;
            src.rows_per_layer = 1;
            SDL_GPUTextureRegion dst = { 0 };
            dst.texture = gpu->white_tex;
            dst.w = 1;
            dst.h = 1;
            dst.d = 1;
            SDL_UploadToGPUTexture(cp, &src, &dst, false);
            SDL_EndGPUCopyPass(cp);
            SDL_SubmitGPUCommandBuffer(cmd);
        }
    }

    gpu->shaders_ready = true;
    return true;
}

static SDL_GPUCompareOp map_compare(uint32_t gx_cmp)
{
    switch (gx_cmp & 7u) {
    case 0: return SDL_GPU_COMPAREOP_NEVER;
    case 1: return SDL_GPU_COMPAREOP_LESS;
    case 2: return SDL_GPU_COMPAREOP_EQUAL;
    case 3: return SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    case 4: return SDL_GPU_COMPAREOP_GREATER;
    case 5: return SDL_GPU_COMPAREOP_NOT_EQUAL;
    case 6: return SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
    default: return SDL_GPU_COMPAREOP_ALWAYS;
    }
}

static SDL_GPUBlendFactor map_blend_factor(uint32_t f, bool is_src)
{
    switch (f & 7u) {
    case 0: return SDL_GPU_BLENDFACTOR_ZERO;
    case 1: return SDL_GPU_BLENDFACTOR_ONE;
    case 2: return is_src ? SDL_GPU_BLENDFACTOR_DST_COLOR : SDL_GPU_BLENDFACTOR_SRC_COLOR;
    case 3: return is_src ? SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR
                          : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
    case 4: return SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    case 5: return SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    case 6: return SDL_GPU_BLENDFACTOR_DST_ALPHA;
    case 7: return SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA;
    default: return SDL_GPU_BLENDFACTOR_ONE;
    }
}

static bool grow_pipe_table(TggGpu* gpu)
{
    uint32_t new_cap = gpu->pipe_cap ? (gpu->pipe_cap * 2u) : PIPE_HASH_INIT;
    PipeEntry* next = calloc(new_cap, sizeof(*next));
    if (next == NULL) {
        return false;
    }
    uint32_t mask = new_cap - 1u;
    for (uint32_t i = 0; i < gpu->pipe_cap; i++) {
        if (!gpu->pipes[i].used) {
            continue;
        }
        uint32_t slot = (gpu->pipes[i].key * 2654435761u) & mask;
        while (next[slot].used) {
            slot = (slot + 1u) & mask;
        }
        next[slot] = gpu->pipes[i];
    }
    free(gpu->pipes);
    gpu->pipes = next;
    gpu->pipe_cap = new_cap;
    return true;
}

static SDL_GPUGraphicsPipeline* get_gx_pipeline(TggGpu* gpu, uint32_t key)
{
    if (gpu->pipe_cap == 0 || (gpu->pipe_count + 1u) * 10u >= gpu->pipe_cap * 7u) {
        if (!grow_pipe_table(gpu) && gpu->pipe_cap == 0) {
            return NULL;
        }
    }
    uint32_t mask = gpu->pipe_cap - 1u;
    uint32_t idx = (key * 2654435761u) & mask;
    for (uint32_t step = 0; step < gpu->pipe_cap; step++) {
        uint32_t slot = (idx + step) & mask;
        if (!gpu->pipes[slot].used) {
            uint32_t cull = key & 3u;
            bool z_cmp_en = ((key >> 2u) & 1u) != 0;
            uint32_t z_func = (key >> 3u) & 7u;
            bool z_upd = ((key >> 6u) & 1u) != 0;
            uint32_t blend_ty = (key >> 7u) & 3u;
            uint32_t blend_src = (key >> 9u) & 7u;
            uint32_t blend_dst = (key >> 12u) & 7u;
            bool clr_upd = ((key >> 15u) & 1u) != 0;
            bool alp_upd = ((key >> 16u) & 1u) != 0;
            uint32_t prim = (key >> 17u) & 3u;

            SDL_GPUVertexBufferDescription vb = { 0 };
            vb.slot = 0;
            vb.pitch = 168; /* sizeof(GpuVertex) */
            vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

            SDL_GPUVertexAttribute attrs[12] = {
                { .location = 0,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = 0 },
                { .location = 1,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = 12 },
                { .location = 2,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, .offset = 24 },
                { .location = 3,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, .offset = 40 },
                { .location = 4,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, .offset = 56 },
                { .location = 5,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, .offset = 72 },
                { .location = 6,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, .offset = 88 },
                { .location = 7,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, .offset = 104 },
                { .location = 8,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_UINT4,  .offset = 120 },
                { .location = 9,  .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = 136 },
                { .location = 10, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = 148 },
                { .location = 11, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = 160 },
            };

            bool use_ztex = ((key >> 19u) & 1u) != 0;

            SDL_GPUColorTargetDescription ct = { 0 };
            ct.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            uint8_t mask = 0;
            if (clr_upd) {
                mask |= SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
            }
            if (alp_upd) {
                mask |= SDL_GPU_COLORCOMPONENT_A;
            }
            ct.blend_state.enable_color_write_mask = true;
            ct.blend_state.color_write_mask = mask;
            if (blend_ty == 1u) {
                ct.blend_state.enable_blend = true;
                ct.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
                ct.blend_state.src_color_blendfactor = map_blend_factor(blend_src, true);
                ct.blend_state.dst_color_blendfactor = map_blend_factor(blend_dst, false);
                ct.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
                ct.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                ct.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            } else if (blend_ty == 3u) {
                ct.blend_state.enable_blend = true;
                ct.blend_state.color_blend_op = SDL_GPU_BLENDOP_REVERSE_SUBTRACT;
                ct.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                ct.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                ct.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
                ct.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                ct.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            }

            SDL_GPUGraphicsPipelineCreateInfo pi = { 0 };
            pi.vertex_shader = gpu->gx_vs;
            pi.fragment_shader = use_ztex ? gpu->gx_ztex_fs : gpu->gx_fs;
            pi.vertex_input_state.vertex_buffer_descriptions = &vb;
            pi.vertex_input_state.num_vertex_buffers = 1;
            pi.vertex_input_state.vertex_attributes = attrs;
            pi.vertex_input_state.num_vertex_attributes = 12;
            pi.primitive_type = prim == 1u   ? SDL_GPU_PRIMITIVETYPE_LINELIST
                                : prim == 2u ? SDL_GPU_PRIMITIVETYPE_POINTLIST
                                             : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
            pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_CLOCKWISE;
            pi.rasterizer_state.cull_mode = cull == 1u   ? SDL_GPU_CULLMODE_FRONT
                                            : cull == 2u ? SDL_GPU_CULLMODE_BACK
                                                         : SDL_GPU_CULLMODE_NONE;
            pi.depth_stencil_state.enable_depth_test = z_cmp_en;
            pi.depth_stencil_state.enable_depth_write = z_cmp_en && z_upd;
            pi.depth_stencil_state.compare_op = z_cmp_en ? map_compare(z_func) : SDL_GPU_COMPAREOP_ALWAYS;
            pi.target_info.color_target_descriptions = &ct;
            pi.target_info.num_color_targets = 1;
            pi.target_info.has_depth_stencil_target = true;
            pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;

            SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(gpu->device, &pi);
            if (p == NULL) {
                fprintf(stderr, "tgg-gfx: CreateGPUGraphicsPipeline(key=0x%x) failed: %s\n",
                        key, SDL_GetError());
                return NULL;
            }
            gpu->pipes[slot].used = true;
            gpu->pipes[slot].key = key;
            gpu->pipes[slot].pipe = p;
            gpu->pipe_count++;
            return p;
        }
        if (gpu->pipes[slot].key == key) {
            return gpu->pipes[slot].pipe;
        }
    }
    fprintf(stderr, "tgg-gfx: pipeline cache full!\n");
    return NULL;
}

static SDL_GPUGraphicsPipeline* get_clear_pipeline(TggGpu* gpu, uint32_t mask3)
{
    mask3 &= 7u;
    if (gpu->clear_pipes[mask3] != NULL) {
        return gpu->clear_pipes[mask3];
    }
    bool clr_upd = (mask3 & 1u) != 0;
    bool alp_upd = (mask3 & 2u) != 0;
    bool z_upd = (mask3 & 4u) != 0;

    SDL_GPUColorTargetDescription ct = { 0 };
    ct.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    uint8_t cm = 0;
    if (clr_upd) {
        cm |= SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
    }
    if (alp_upd) {
        cm |= SDL_GPU_COLORCOMPONENT_A;
    }
    ct.blend_state.enable_color_write_mask = true;
    ct.blend_state.color_write_mask = cm;

    SDL_GPUGraphicsPipelineCreateInfo pi = { 0 };
    pi.vertex_shader = gpu->clear_vs;
    pi.fragment_shader = gpu->clear_fs;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.depth_stencil_state.enable_depth_test = z_upd;
    pi.depth_stencil_state.enable_depth_write = z_upd;
    pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
    pi.target_info.color_target_descriptions = &ct;
    pi.target_info.num_color_targets = 1;
    pi.target_info.has_depth_stencil_target = true;
    pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;

    gpu->clear_pipes[mask3] = SDL_CreateGPUGraphicsPipeline(gpu->device, &pi);
    return gpu->clear_pipes[mask3];
}

static SDL_GPUGraphicsPipeline* get_present_pipeline(TggGpu* gpu, SDL_GPUTextureFormat fmt)
{
    if (gpu->present_pipe != NULL && gpu->present_pipe_fmt == fmt) {
        return gpu->present_pipe;
    }
    if (gpu->present_pipe != NULL) {
        SDL_ReleaseGPUGraphicsPipeline(gpu->device, gpu->present_pipe);
        gpu->present_pipe = NULL;
    }
    SDL_GPUColorTargetDescription ct = { 0 };
    ct.format = fmt;

    SDL_GPUGraphicsPipelineCreateInfo pi = { 0 };
    pi.vertex_shader = gpu->present_vs;
    pi.fragment_shader = gpu->present_fs;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.target_info.color_target_descriptions = &ct;
    pi.target_info.num_color_targets = 1;

    gpu->present_pipe = SDL_CreateGPUGraphicsPipeline(gpu->device, &pi);
    gpu->present_pipe_fmt = fmt;
    return gpu->present_pipe;
}

static bool ensure_ui2d_vbuf(TggGpu* gpu, uint32_t bytes)
{
    if (bytes <= gpu->ui2d_vbuf_cap && gpu->ui2d_vbuf != NULL) {
        return true;
    }
    uint32_t new_cap = gpu->ui2d_vbuf_cap ? gpu->ui2d_vbuf_cap : (256u * 1024u);
    while (new_cap < bytes) {
        new_cap *= 2u;
    }
    if (gpu->ui2d_vbuf != NULL) {
        SDL_ReleaseGPUBuffer(gpu->device, gpu->ui2d_vbuf);
    }
    SDL_GPUBufferCreateInfo bi = { 0 };
    bi.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    bi.size = new_cap;
    gpu->ui2d_vbuf = SDL_CreateGPUBuffer(gpu->device, &bi);
    if (gpu->ui2d_vbuf == NULL) {
        gpu->ui2d_vbuf_cap = 0;
        return false;
    }
    gpu->ui2d_vbuf_cap = new_cap;
    return true;
}

static SDL_GPUGraphicsPipeline* create_ui2d_pipeline(TggGpu* gpu, SDL_GPUTextureFormat fmt)
{
    SDL_GPUVertexBufferDescription vb = { 0 };
    vb.slot = 0;
    vb.pitch = 48; /* pos(8) + uv(8) + color(16) + params(16) */
    vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    SDL_GPUVertexAttribute attrs[4] = { 0 };
    attrs[0].location = 0; attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2; attrs[0].offset = 0;
    attrs[1].location = 1; attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2; attrs[1].offset = 8;
    attrs[2].location = 2; attrs[2].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4; attrs[2].offset = 16;
    attrs[3].location = 3; attrs[3].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4; attrs[3].offset = 32;

    SDL_GPUColorTargetDescription ct = { 0 };
    ct.format = fmt;
    ct.blend_state.enable_blend = true;
    ct.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    ct.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    ct.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    ct.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    ct.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    ct.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    ct.blend_state.color_write_mask =
        SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G |
        SDL_GPU_COLORCOMPONENT_B | SDL_GPU_COLORCOMPONENT_A;

    SDL_GPUGraphicsPipelineCreateInfo pi = { 0 };
    pi.vertex_shader = gpu->ui2d_vs;
    pi.fragment_shader = gpu->ui2d_fs;
    pi.vertex_input_state.vertex_buffer_descriptions = &vb;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = attrs;
    pi.vertex_input_state.num_vertex_attributes = 4;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.target_info.color_target_descriptions = &ct;
    pi.target_info.num_color_targets = 1;
    return SDL_CreateGPUGraphicsPipeline(gpu->device, &pi);
}

static SDL_GPUGraphicsPipeline* get_ui2d_pipeline(TggGpu* gpu, SDL_GPUTextureFormat fmt,
                                                  bool is_swapchain)
{
    if (!is_swapchain) {
        if (gpu->ui2d_pipe_xfb == NULL) {
            gpu->ui2d_pipe_xfb = create_ui2d_pipeline(gpu, fmt);
        }
        return gpu->ui2d_pipe_xfb;
    }
    if (gpu->ui2d_pipe_swap != NULL && gpu->ui2d_pipe_swap_fmt == fmt) {
        return gpu->ui2d_pipe_swap;
    }
    if (gpu->ui2d_pipe_swap != NULL) {
        SDL_ReleaseGPUGraphicsPipeline(gpu->device, gpu->ui2d_pipe_swap);
    }
    gpu->ui2d_pipe_swap = create_ui2d_pipeline(gpu, fmt);
    gpu->ui2d_pipe_swap_fmt = fmt;
    return gpu->ui2d_pipe_swap;
}

static SDL_GPUSamplerAddressMode map_wrap(uint32_t w)
{
    switch (w & 3u) {
    case 1: return SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    case 2: return SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT;
    default: return SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    }
}

static SDL_GPUSampler* get_sampler(TggGpu* gpu, uint32_t key)
{
    if (key == 0) {
        return gpu->linear_sampler;
    }
    uint32_t idx = (key * 2654435761u) & (SAMP_HASH_SIZE - 1u);
    for (uint32_t step = 0; step < SAMP_HASH_SIZE; step++) {
        uint32_t slot = (idx + step) & (SAMP_HASH_SIZE - 1u);
        if (!gpu->samplers[slot].used) {
            uint32_t wrap_s = key & 3u;
            uint32_t wrap_t = (key >> 2u) & 3u;
            uint32_t min_f = (key >> 4u) & 7u;
            uint32_t mag_f = (key >> 7u) & 1u;
            uint32_t aniso = (key >> 8u) & 3u;
            uint32_t min_lod = (key >> 10u) & 0xFu;
            uint32_t max_lod = (key >> 14u) & 0xFu;

            SDL_GPUSamplerCreateInfo si = { 0 };
            si.address_mode_u = map_wrap(wrap_s);
            si.address_mode_v = map_wrap(wrap_t);
            si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            si.mag_filter = mag_f ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
            switch (min_f) {
            case 0:
                si.min_filter = SDL_GPU_FILTER_NEAREST;
                si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
                break;
            case 2:
                si.min_filter = SDL_GPU_FILTER_NEAREST;
                si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
                break;
            case 3:
                si.min_filter = SDL_GPU_FILTER_LINEAR;
                si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
                break;
            case 4:
                si.min_filter = SDL_GPU_FILTER_NEAREST;
                si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
                break;
            case 5:
                si.min_filter = SDL_GPU_FILTER_LINEAR;
                si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
                break;
            default:
                si.min_filter = SDL_GPU_FILTER_LINEAR;
                si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
                break;
            }
            si.min_lod = (float) min_lod;
            si.max_lod = (float) max_lod;
            if (aniso == 1u) {
                si.enable_anisotropy = true;
                si.max_anisotropy = 2.0f;
            } else if (aniso >= 2u) {
                si.enable_anisotropy = true;
                si.max_anisotropy = 4.0f;
            }

            SDL_GPUSampler* s = SDL_CreateGPUSampler(gpu->device, &si);
            if (s == NULL) {
                return gpu->linear_sampler;
            }
            gpu->samplers[slot].used = true;
            gpu->samplers[slot].key = key;
            gpu->samplers[slot].sampler = s;
            return s;
        }
        if (gpu->samplers[slot].key == key) {
            return gpu->samplers[slot].sampler;
        }
    }
    return gpu->linear_sampler;
}

TggGpu* tgg_gpu_create(const TggGpuConfig* cfg)
{
    if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
            fprintf(stderr, "tgg-gfx: SDL_InitSubSystem(VIDEO/offscreen) failed: %s\n",
                    SDL_GetError());
            return NULL;
        }
    }

    SDL_PropertiesID props = SDL_CreateProperties();
    if (props == 0) {
        fprintf(stderr, "tgg-gfx: SDL_CreateProperties failed: %s\n", SDL_GetError());
        return NULL;
    }

    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_D3D12_ALLOW_FEWER_RESOURCE_SLOTS_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, cfg != NULL && cfg->debug);
    if (cfg != NULL && !cfg->allow_cpu_adapter) {
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_VULKAN_REQUIRE_HARDWARE_ACCELERATION_BOOLEAN, true);
    }
    if (cfg != NULL && cfg->preferred_driver != NULL && cfg->preferred_driver[0] != '\0') {
        SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, cfg->preferred_driver);
    }

    SDL_GPUDevice* dev = SDL_CreateGPUDeviceWithProperties(props);
    SDL_DestroyProperties(props);
    if (dev == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_CreateGPUDeviceWithProperties failed: %s\n", SDL_GetError());
        return NULL;
    }

    TggGpu* gpu = calloc(1, sizeof(*gpu));
    if (gpu == NULL) {
        SDL_DestroyGPUDevice(dev);
        return NULL;
    }
    gpu->device = dev;
    gpu->shader_formats = SDL_GetGPUShaderFormats(dev);
    return gpu;
}

bool tgg_gpu_claim_window(TggGpu* gpu, void* sdl_window)
{
    if (gpu == NULL || gpu->device == NULL || sdl_window == NULL) {
        return false;
    }
    SDL_Window* win = (SDL_Window*) sdl_window;
    if (!SDL_ClaimWindowForGPUDevice(gpu->device, win)) {
        fprintf(stderr, "tgg-gfx: SDL_ClaimWindowForGPUDevice failed: %s\n", SDL_GetError());
        return false;
    }
    gpu->window = win;

    /* Low-latency frame pacing: default to 1 frame in flight for Melee input latency */
    uint32_t fif = 1u;
    const char* fif_env = getenv("TGG_FRAMES_IN_FLIGHT");
    if (fif_env != NULL && fif_env[0] != '\0') {
        int v = atoi(fif_env);
        if (v >= 1 && v <= 3) {
            fif = (uint32_t) v;
        }
    }
    SDL_SetGPUAllowedFramesInFlight(gpu->device, fif);

    /* Configure swapchain present mode: prefer MAILBOX (low-latency tear-free) unless overridden */
    SDL_GPUPresentMode pmode = SDL_GPU_PRESENTMODE_VSYNC;
    const char* vsync_env = getenv("TGG_VSYNC");
    const char* unpaced_env = getenv("TGG_UNPACED");
    bool want_immediate = (vsync_env != NULL && vsync_env[0] == '0') ||
                          (unpaced_env != NULL && unpaced_env[0] == '1');
    bool force_vsync = (vsync_env != NULL && vsync_env[0] == '1');
    if (want_immediate &&
        SDL_WindowSupportsGPUPresentMode(gpu->device, win, SDL_GPU_PRESENTMODE_IMMEDIATE))
    {
        pmode = SDL_GPU_PRESENTMODE_IMMEDIATE;
    } else if (!force_vsync &&
               SDL_WindowSupportsGPUPresentMode(gpu->device, win, SDL_GPU_PRESENTMODE_MAILBOX))
    {
        pmode = SDL_GPU_PRESENTMODE_MAILBOX;
    }
    SDL_SetGPUSwapchainParameters(gpu->device, win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, pmode);
    return true;
}

void tgg_gpu_release_window(TggGpu* gpu)
{
    if (gpu == NULL || gpu->device == NULL || gpu->window == NULL) {
        return;
    }
    SDL_ReleaseWindowFromGPUDevice(gpu->device, gpu->window);
    gpu->window = NULL;
}

bool tgg_gpu_get_window_pixel_size(const TggGpu* gpu, uint32_t* out_w, uint32_t* out_h)
{
    if (gpu == NULL || gpu->window == NULL) {
        return false;
    }
    int w = 0, h = 0;
    if (!SDL_GetWindowSizeInPixels(gpu->window, &w, &h) || w <= 0 || h <= 0) {
        return false;
    }
    if (out_w != NULL) *out_w = (uint32_t) w;
    if (out_h != NULL) *out_h = (uint32_t) h;
    return true;
}

void tgg_gpu_destroy(TggGpu* gpu)
{
    if (gpu == NULL) {
        return;
    }
    if (gpu->device != NULL) {
        SDL_WaitForGPUIdle(gpu->device);
        tgg_gpu_release_window(gpu);
        for (uint32_t i = 0; i < gpu->pipe_cap; i++) {
            if (gpu->pipes[i].used && gpu->pipes[i].pipe != NULL) {
                SDL_ReleaseGPUGraphicsPipeline(gpu->device, gpu->pipes[i].pipe);
            }
        }
        free(gpu->pipes);
        gpu->pipes = NULL;
        gpu->pipe_cap = 0;
        gpu->pipe_count = 0;
        for (uint32_t i = 0; i < 8; i++) {
            if (gpu->clear_pipes[i] != NULL) {
                SDL_ReleaseGPUGraphicsPipeline(gpu->device, gpu->clear_pipes[i]);
            }
        }
        if (gpu->copy_tex_pipe != NULL) {
            SDL_ReleaseGPUGraphicsPipeline(gpu->device, gpu->copy_tex_pipe);
        }
        if (gpu->present_pipe != NULL) {
            SDL_ReleaseGPUGraphicsPipeline(gpu->device, gpu->present_pipe);
        }
        if (gpu->ui2d_pipe_xfb != NULL) {
            SDL_ReleaseGPUGraphicsPipeline(gpu->device, gpu->ui2d_pipe_xfb);
        }
        if (gpu->ui2d_pipe_swap != NULL) {
            SDL_ReleaseGPUGraphicsPipeline(gpu->device, gpu->ui2d_pipe_swap);
        }
        for (uint32_t i = 0; i < SAMP_HASH_SIZE; i++) {
            if (gpu->samplers[i].used && gpu->samplers[i].sampler != NULL) {
                SDL_ReleaseGPUSampler(gpu->device, gpu->samplers[i].sampler);
            }
        }
        for (uint32_t i = 1; i < MAX_TEXTURES; i++) {
            if (gpu->textures[i].tex != NULL) {
                SDL_ReleaseGPUTexture(gpu->device, gpu->textures[i].tex);
            }
        }
        if (gpu->linear_sampler) SDL_ReleaseGPUSampler(gpu->device, gpu->linear_sampler);
        if (gpu->white_tex) SDL_ReleaseGPUTexture(gpu->device, gpu->white_tex);
        if (gpu->xfb_color) SDL_ReleaseGPUTexture(gpu->device, gpu->xfb_color);
        if (gpu->efb_depth) SDL_ReleaseGPUTexture(gpu->device, gpu->efb_depth);
        if (gpu->efb_color) SDL_ReleaseGPUTexture(gpu->device, gpu->efb_color);
        if (gpu->vbuf) SDL_ReleaseGPUBuffer(gpu->device, gpu->vbuf);
        if (gpu->ibuf) SDL_ReleaseGPUBuffer(gpu->device, gpu->ibuf);
        if (gpu->ui2d_vbuf) SDL_ReleaseGPUBuffer(gpu->device, gpu->ui2d_vbuf);
        if (gpu->xfer_up) SDL_ReleaseGPUTransferBuffer(gpu->device, gpu->xfer_up);
        if (gpu->xfer_down) SDL_ReleaseGPUTransferBuffer(gpu->device, gpu->xfer_down);
        if (gpu->gx_vs) SDL_ReleaseGPUShader(gpu->device, gpu->gx_vs);
        if (gpu->gx_fs) SDL_ReleaseGPUShader(gpu->device, gpu->gx_fs);
        if (gpu->gx_ztex_fs) SDL_ReleaseGPUShader(gpu->device, gpu->gx_ztex_fs);
        if (gpu->present_vs) SDL_ReleaseGPUShader(gpu->device, gpu->present_vs);
        if (gpu->present_fs) SDL_ReleaseGPUShader(gpu->device, gpu->present_fs);
        if (gpu->clear_vs) SDL_ReleaseGPUShader(gpu->device, gpu->clear_vs);
        if (gpu->clear_fs) SDL_ReleaseGPUShader(gpu->device, gpu->clear_fs);
        if (gpu->copy_tex_fs) SDL_ReleaseGPUShader(gpu->device, gpu->copy_tex_fs);
        if (gpu->ui2d_vs) SDL_ReleaseGPUShader(gpu->device, gpu->ui2d_vs);
        if (gpu->ui2d_fs) SDL_ReleaseGPUShader(gpu->device, gpu->ui2d_fs);
        SDL_DestroyGPUDevice(gpu->device);
    }
    free(gpu);
}

const char* tgg_gpu_driver_name(const TggGpu* gpu)
{
    if (gpu == NULL || gpu->device == NULL) {
        return "none";
    }
    const char* name = SDL_GetGPUDeviceDriver(gpu->device);
    return name != NULL ? name : "unknown";
}

uint32_t tgg_gpu_tex_create(TggGpu* gpu, uint32_t w, uint32_t h, uint32_t mips, bool render_target)
{
    if (gpu == NULL || gpu->device == NULL || w == 0 || h == 0) {
        return 0;
    }
    if (mips == 0) {
        mips = 1;
    }
    uint32_t slot = 0;
    for (uint32_t i = 1; i < MAX_TEXTURES; i++) {
        if (gpu->textures[i].tex == NULL) {
            slot = i;
            break;
        }
    }
    if (slot == 0) {
        fprintf(stderr, "tgg-gfx: texture table full (%u)\n", MAX_TEXTURES);
        return 0;
    }

    SDL_GPUTextureCreateInfo ti = { 0 };
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | (render_target ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0);
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = mips;
    ti.sample_count = SDL_GPU_SAMPLECOUNT_1;

    SDL_GPUTexture* tex = SDL_CreateGPUTexture(gpu->device, &ti);
    if (tex == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_CreateGPUTexture(%ux%u, mips=%u) failed: %s\n",
                w, h, mips, SDL_GetError());
        return 0;
    }
    gpu->textures[slot].tex = tex;
    gpu->textures[slot].w = w;
    gpu->textures[slot].h = h;
    gpu->textures[slot].mips = mips;
    gpu->textures[slot].render_target = render_target;
    return slot;
}

void tgg_gpu_tex_upload(TggGpu* gpu, uint32_t tex_id, uint32_t mip, uint32_t w, uint32_t h,
                        const uint8_t* rgba8)
{
    if (gpu == NULL || gpu->device == NULL || rgba8 == NULL || tex_id == 0 || tex_id >= MAX_TEXTURES) {
        return;
    }
    TexSlot* ts = &gpu->textures[tex_id];
    if (ts->tex == NULL || mip >= ts->mips || w == 0 || h == 0) {
        return;
    }
    uint32_t bytes = w * h * 4u;
    if (!ensure_xfer_up(gpu, bytes)) {
        return;
    }
    void* mapped = SDL_MapGPUTransferBuffer(gpu->device, gpu->xfer_up, true);
    if (mapped == NULL) {
        return;
    }
    memcpy(mapped, rgba8, bytes);
    SDL_UnmapGPUTransferBuffer(gpu->device, gpu->xfer_up);

    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device);
    if (cmd == NULL) {
        return;
    }
    SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureTransferInfo src = { 0 };
    src.transfer_buffer = gpu->xfer_up;
    src.offset = 0;
    src.pixels_per_row = w;
    src.rows_per_layer = h;

    SDL_GPUTextureRegion dst = { 0 };
    dst.texture = ts->tex;
    dst.mip_level = mip;
    dst.w = w;
    dst.h = h;
    dst.d = 1;
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_SubmitGPUCommandBuffer(cmd);
}

void tgg_gpu_tex_destroy(TggGpu* gpu, uint32_t tex_id)
{
    if (gpu == NULL || gpu->device == NULL || tex_id == 0 || tex_id >= MAX_TEXTURES) {
        return;
    }
    if (gpu->textures[tex_id].tex != NULL) {
        SDL_ReleaseGPUTexture(gpu->device, gpu->textures[tex_id].tex);
        memset(&gpu->textures[tex_id], 0, sizeof(gpu->textures[tex_id]));
    }
}

static SDL_GPURenderPass* begin_efb_pass(TggGpu* gpu, SDL_GPUCommandBuffer* cmd, bool clear_all)
{
    SDL_GPUColorTargetInfo ct = { 0 };
    ct.texture = gpu->efb_color;
    ct.load_op = clear_all ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    ct.clear_color.a = 1.0f;

    SDL_GPUDepthStencilTargetInfo dt = { 0 };
    dt.texture = gpu->efb_depth;
    dt.load_op = clear_all ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    dt.store_op = SDL_GPU_STOREOP_STORE;
    dt.clear_depth = 1.0f;

    return SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
}

static void clear_efb_region(TggGpu* gpu, SDL_GPUCommandBuffer* cmd,
                             uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                             uint32_t clear_flags, const float rgba[4], float clear_z)
{
    bool clr_upd = (clear_flags & 2u) != 0;
    bool alp_upd = (clear_flags & 4u) != 0;
    bool z_upd = (clear_flags & 8u) != 0;
    if (!clr_upd && !alp_upd && !z_upd) {
        return;
    }
    uint32_t ew = gpu->efb_w;
    uint32_t eh = gpu->efb_h;
    if (x == 0 && y == 0 && w >= ew && h >= eh && clr_upd && alp_upd && z_upd) {
        SDL_GPUColorTargetInfo ct = { 0 };
        ct.texture = gpu->efb_color;
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        ct.clear_color.r = rgba[0];
        ct.clear_color.g = rgba[1];
        ct.clear_color.b = rgba[2];
        ct.clear_color.a = rgba[3];

        SDL_GPUDepthStencilTargetInfo dt = { 0 };
        dt.texture = gpu->efb_depth;
        dt.load_op = SDL_GPU_LOADOP_CLEAR;
        dt.store_op = SDL_GPU_STOREOP_STORE;
        dt.clear_depth = clear_z;

        SDL_GPURenderPass* rp = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
        if (rp != NULL) {
            SDL_EndGPURenderPass(rp);
        }
        return;
    }

    uint32_t mask3 = (clr_upd ? 1u : 0u) | (alp_upd ? 2u : 0u) | (z_upd ? 4u : 0u);
    SDL_GPUGraphicsPipeline* cp = get_clear_pipeline(gpu, mask3);
    if (cp == NULL) {
        return;
    }
    SDL_GPURenderPass* rp = begin_efb_pass(gpu, cmd, false);
    if (rp == NULL) {
        return;
    }
    SDL_BindGPUGraphicsPipeline(rp, cp);
    SDL_GPUViewport vp = { 0.0f, 0.0f, (float) ew, (float) eh, 0.0f, 1.0f };
    SDL_SetGPUViewport(rp, &vp);
    SDL_Rect sc = {
        (int) (x < ew ? x : ew),
        (int) (y < eh ? y : eh),
        (int) (x + w <= ew ? w : (x < ew ? ew - x : 0)),
        (int) (y + h <= eh ? h : (y < eh ? eh - y : 0)),
    };
    if (sc.w > 0 && sc.h > 0) {
        SDL_SetGPUScissor(rp, &sc);
        float vs_u[4] = { clear_z, 0.0f, 0.0f, 0.0f };
        SDL_PushGPUVertexUniformData(cmd, 0, vs_u, sizeof(vs_u));
        SDL_PushGPUFragmentUniformData(cmd, 0, rgba, 16);
        SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
    }
    SDL_EndGPURenderPass(rp);
}

static void draw_ui2d_into_pass(TggGpu* gpu, SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* rp,
                                const TggFrameSubmit* frame, SDL_GPUGraphicsPipeline* pipe,
                                uint32_t target_w, uint32_t target_h)
{
    if (pipe == NULL || frame->ui2d_op_count == 0 || frame->ui2d_vert_count == 0 ||
        gpu->ui2d_vbuf == NULL || target_w == 0 || target_h == 0)
    {
        return;
    }

    float left = frame->ui2d_left;
    float right = frame->ui2d_right;
    if (!(right > left)) {
        left = 0.0f;
        right = 640.0f;
    }
    float hud_w = right - left;
    float hud_aspect = hud_w / 480.0f;
    float target_aspect = (float) target_w / (float) target_h;

    float vx = 0.0f, vy = 0.0f, vw = (float) target_w, vh = (float) target_h;
    if (target_aspect > hud_aspect + 1e-4f) {
        vw = vh * hud_aspect;
        vx = ((float) target_w - vw) * 0.5f;
    } else if (target_aspect < hud_aspect - 1e-4f) {
        vh = vw / hud_aspect;
        vy = ((float) target_h - vh) * 0.5f;
    }

    SDL_GPUViewport vp = { vx, vy, vw, vh, 0.0f, 1.0f };
    SDL_BindGPUGraphicsPipeline(rp, pipe);
    SDL_SetGPUViewport(rp, &vp);

    SDL_GPUBufferBinding vbind = { .buffer = gpu->ui2d_vbuf, .offset = 0 };
    SDL_BindGPUVertexBuffers(rp, 0, &vbind, 1);

    float bounds[4] = { left, right, 0.0f, 480.0f };
    SDL_PushGPUVertexUniformData(cmd, 0, bounds, sizeof(bounds));

    uint32_t last_tex = UINT32_MAX;
    for (uint32_t i = 0; i < frame->ui2d_op_count; i++) {
        const TggUi2dOp* op = &frame->ui2d_ops[i];
        if (op->vert_count == 0) {
            continue;
        }
        SDL_Rect sc;
        if (op->clip_enabled) {
            float fx0 = vx + ((op->clip_x - left) / hud_w) * vw;
            float fx1 = vx + ((op->clip_x + op->clip_w - left) / hud_w) * vw;
            float fy0 = vy + (op->clip_y / 480.0f) * vh;
            float fy1 = vy + ((op->clip_y + op->clip_h) / 480.0f) * vh;
            int ix0 = (int) (fx0 + 0.5f);
            int iy0 = (int) (fy0 + 0.5f);
            int ix1 = (int) (fx1 + 0.5f);
            int iy1 = (int) (fy1 + 0.5f);
            if (ix0 < 0) ix0 = 0;
            if (iy0 < 0) iy0 = 0;
            if (ix1 > (int) target_w) ix1 = (int) target_w;
            if (iy1 > (int) target_h) iy1 = (int) target_h;
            if (ix1 <= ix0 || iy1 <= iy0) {
                continue;
            }
            sc.x = ix0;
            sc.y = iy0;
            sc.w = ix1 - ix0;
            sc.h = iy1 - iy0;
        } else {
            sc.x = (int) vx;
            sc.y = (int) vy;
            sc.w = (int) (vw + 0.5f);
            sc.h = (int) (vh + 0.5f);
            if (sc.x < 0) { sc.w += sc.x; sc.x = 0; }
            if (sc.y < 0) { sc.h += sc.y; sc.y = 0; }
            if (sc.x + sc.w > (int) target_w) sc.w = (int) target_w - sc.x;
            if (sc.y + sc.h > (int) target_h) sc.h = (int) target_h - sc.y;
            if (sc.w <= 0 || sc.h <= 0) {
                continue;
            }
        }
        SDL_SetGPUScissor(rp, &sc);

        if (op->tex_id != last_tex) {
            SDL_GPUTexture* tex = gpu->white_tex;
            if (op->tex_id > 0 && op->tex_id < MAX_TEXTURES && gpu->textures[op->tex_id].tex != NULL) {
                tex = gpu->textures[op->tex_id].tex;
            }
            SDL_GPUTextureSamplerBinding tb = {
                .texture = tex,
                .sampler = gpu->linear_sampler,
            };
            SDL_BindGPUFragmentSamplers(rp, 0, &tb, 1);
            last_tex = op->tex_id;
        }

        SDL_DrawGPUPrimitives(rp, op->vert_count, 1, op->first_vert, 0);
    }
}

bool tgg_gpu_submit_frame(TggGpu* gpu, const TggFrameSubmit* frame)
{
    if (gpu == NULL || gpu->device == NULL || frame == NULL) {
        return false;
    }
    if (!ensure_renderer_resources(gpu)) {
        return false;
    }
    uint32_t req_w = frame->efb_w ? frame->efb_w : EFB_LOGICAL_W;
    uint32_t req_h = frame->efb_h ? frame->efb_h : EFB_LOGICAL_H;
    if (!ensure_efb_targets(gpu, req_w, req_h)) {
        return false;
    }
    const uint32_t ew = gpu->efb_w;
    const uint32_t eh = gpu->efb_h;
    const float sx_scale = (float) ew / (float) EFB_LOGICAL_W;
    const float sy_scale = (float) eh / (float) EFB_LOGICAL_H;

    uint32_t vbytes = frame->vert_count * frame->vert_stride;
    uint32_t ibytes = frame->index_count * (uint32_t) sizeof(uint32_t);
    uint32_t uibytes = frame->ui2d_vert_count * frame->ui2d_vert_stride;
    uint32_t total_up = vbytes + ibytes + uibytes;
    if (total_up > 0) {
        if (vbytes > 0 || ibytes > 0) {
            if (!ensure_geom_buffers(gpu, vbytes ? vbytes : 256, ibytes ? ibytes : 256)) {
                return false;
            }
        }
        if (uibytes > 0) {
            if (!ensure_ui2d_vbuf(gpu, uibytes)) {
                return false;
            }
        }
        if (!ensure_xfer_up(gpu, total_up)) {
            return false;
        }
        uint8_t* mapped = (uint8_t*) SDL_MapGPUTransferBuffer(gpu->device, gpu->xfer_up, true);
        if (mapped == NULL) {
            return false;
        }
        if (vbytes > 0) {
            memcpy(mapped, frame->verts, vbytes);
        }
        if (ibytes > 0) {
            memcpy(mapped + vbytes, frame->indices, ibytes);
        }
        if (uibytes > 0) {
            memcpy(mapped + vbytes + ibytes, frame->ui2d_verts, uibytes);
        }
        SDL_UnmapGPUTransferBuffer(gpu->device, gpu->xfer_up);
    }

    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device);
    if (cmd == NULL) {
        return false;
    }

    /* 1. Upload frame vertex, index, and ui2d buffers */
    if (total_up > 0) {
        SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
        if (vbytes > 0) {
            SDL_GPUTransferBufferLocation src = { .transfer_buffer = gpu->xfer_up, .offset = 0 };
            SDL_GPUBufferRegion dst = { .buffer = gpu->vbuf, .offset = 0, .size = vbytes };
            SDL_UploadToGPUBuffer(cp, &src, &dst, true);
        }
        if (ibytes > 0) {
            SDL_GPUTransferBufferLocation src = { .transfer_buffer = gpu->xfer_up, .offset = vbytes };
            SDL_GPUBufferRegion dst = { .buffer = gpu->ibuf, .offset = 0, .size = ibytes };
            SDL_UploadToGPUBuffer(cp, &src, &dst, true);
        }
        if (uibytes > 0) {
            SDL_GPUTransferBufferLocation src = { .transfer_buffer = gpu->xfer_up, .offset = vbytes + ibytes };
            SDL_GPUBufferRegion dst = { .buffer = gpu->ui2d_vbuf, .offset = 0, .size = uibytes };
            SDL_UploadToGPUBuffer(cp, &src, &dst, true);
        }
        SDL_EndGPUCopyPass(cp);
    }

    /* Ensure EFB has defined contents on first frame */
    if (!gpu->efb_initialized) {
        SDL_GPURenderPass* init_rp = begin_efb_pass(gpu, cmd, true);
        if (init_rp != NULL) {
            SDL_EndGPURenderPass(init_rp);
        }
        gpu->efb_initialized = true;
    }

    /* 2. Execute recorded ops */
    SDL_GPURenderPass* rp = NULL;
    uint32_t last_pipe_key = UINT32_MAX;
    uint32_t last_vsg = UINT32_MAX;
    uint32_t last_vsl = UINT32_MAX;
    uint32_t last_fst = UINT32_MAX;
    bool geom_bound = false;
    bool have_vp = false;
    bool have_sc = false;
    bool have_samplers = false;
    SDL_GPUViewport last_vp = { 0 };
    SDL_Rect last_sc = { 0 };
    uint32_t last_tex_ids[8] = { 0 };
    uint32_t last_sampler_keys[8] = { 0 };

    for (uint32_t i = 0; i < frame->op_count; i++) {
        const TggFrameOp* op = &frame->ops[i];
        if (op->kind == TGG_OP_DRAW) {
            if (op->index_count == 0) {
                continue;
            }
            SDL_GPUGraphicsPipeline* pipe = get_gx_pipeline(gpu, op->pipeline_key);
            if (pipe == NULL) {
                continue;
            }
            if (rp == NULL) {
                rp = begin_efb_pass(gpu, cmd, false);
                if (rp == NULL) {
                    break;
                }
                last_pipe_key = UINT32_MAX;
                last_vsg = UINT32_MAX;
                last_vsl = UINT32_MAX;
                last_fst = UINT32_MAX;
                geom_bound = false;
                have_vp = false;
                have_sc = false;
                have_samplers = false;
            }
            if (op->pipeline_key != last_pipe_key) {
                SDL_BindGPUGraphicsPipeline(rp, pipe);
                last_pipe_key = op->pipeline_key;
            }
            if (!geom_bound) {
                SDL_GPUBufferBinding vbind = { .buffer = gpu->vbuf, .offset = 0 };
                SDL_GPUBufferBinding ibind = { .buffer = gpu->ibuf, .offset = 0 };
                SDL_BindGPUVertexBuffers(rp, 0, &vbind, 1);
                SDL_BindGPUIndexBuffer(rp, &ibind, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                geom_bound = true;
            }

            SDL_GPUViewport vp = {
                op->vp_x * sx_scale, op->vp_y * sy_scale,
                op->vp_w * sx_scale, op->vp_h * sy_scale,
                op->vp_min_z < 0.0f ? 0.0f : (op->vp_min_z > 1.0f ? 1.0f : op->vp_min_z),
                op->vp_max_z < 0.0f ? 0.0f : (op->vp_max_z > 1.0f ? 1.0f : op->vp_max_z),
            };
            if (vp.w <= 0.0f) vp.w = (float) ew;
            if (vp.h <= 0.0f) vp.h = (float) eh;
            if (!have_vp || memcmp(&vp, &last_vp, sizeof(vp)) != 0) {
                SDL_SetGPUViewport(rp, &vp);
                last_vp = vp;
                have_vp = true;
            }

            int sx = (int) (op->sc_x * sx_scale + 0.5f);
            int sy = (int) (op->sc_y * sy_scale + 0.5f);
            int sw = (int) (op->sc_w * sx_scale + 0.5f);
            int sh = (int) (op->sc_h * sy_scale + 0.5f);
            if (sx < 0) sx = 0;
            if (sx > (int) ew) sx = (int) ew;
            if (sy < 0) sy = 0;
            if (sy > (int) eh) sy = (int) eh;
            if (sw < 0) sw = 0;
            if (sh < 0) sh = 0;
            if (sx + sw > (int) ew) sw = (int) ew - sx;
            if (sy + sh > (int) eh) sh = (int) eh - sy;
            if (sw <= 0 || sh <= 0) {
                continue;
            }
            SDL_Rect sc = { sx, sy, sw, sh };
            if (!have_sc || memcmp(&sc, &last_sc, sizeof(sc)) != 0) {
                SDL_SetGPUScissor(rp, &sc);
                last_sc = sc;
                have_sc = true;
            }

            if (op->vs_globals_idx != last_vsg) {
                SDL_PushGPUVertexUniformData(
                    cmd, 0,
                    frame->vs_globals + (size_t) op->vs_globals_idx * frame->vs_globals_stride,
                    frame->vs_globals_stride);
                last_vsg = op->vs_globals_idx;
            }
            if (op->vs_lights_idx != last_vsl) {
                SDL_PushGPUVertexUniformData(
                    cmd, 1,
                    frame->vs_lights + (size_t) op->vs_lights_idx * frame->vs_lights_stride,
                    frame->vs_lights_stride);
                last_vsl = op->vs_lights_idx;
            }
            if (op->fs_tev_idx != last_fst) {
                SDL_PushGPUFragmentUniformData(
                    cmd, 0,
                    frame->fs_tev + (size_t) op->fs_tev_idx * frame->fs_tev_stride,
                    frame->fs_tev_stride);
                last_fst = op->fs_tev_idx;
            }

            if (!have_samplers
                || memcmp(op->tex_ids, last_tex_ids, sizeof(last_tex_ids)) != 0
                || memcmp(op->sampler_keys, last_sampler_keys, sizeof(last_sampler_keys)) != 0)
            {
                SDL_GPUTextureSamplerBinding tbinds[8];
                for (int t = 0; t < 8; t++) {
                    uint32_t tid = op->tex_ids[t];
                    SDL_GPUTexture* tx = (tid > 0 && tid < MAX_TEXTURES && gpu->textures[tid].tex != NULL)
                                             ? gpu->textures[tid].tex
                                             : gpu->white_tex;
                    tbinds[t].texture = tx;
                    tbinds[t].sampler = get_sampler(gpu, op->sampler_keys[t]);
                }
                SDL_BindGPUFragmentSamplers(rp, 0, tbinds, 8);
                memcpy(last_tex_ids, op->tex_ids, sizeof(last_tex_ids));
                memcpy(last_sampler_keys, op->sampler_keys, sizeof(last_sampler_keys));
                have_samplers = true;
            }
            SDL_DrawGPUIndexedPrimitives(rp, op->index_count, 1, op->first_index, 0, 0);
        } else if (op->kind == TGG_OP_COPY_DISP) {
            if (rp != NULL) {
                SDL_EndGPURenderPass(rp);
                rp = NULL;
            }
            uint32_t lx = op->src_x;
            uint32_t ly = op->src_y;
            uint32_t lw = op->src_w ? op->src_w : EFB_LOGICAL_W;
            uint32_t lh = op->src_h ? op->src_h : EFB_LOGICAL_H;
            if (lx + lw > EFB_LOGICAL_W) lw = lx < EFB_LOGICAL_W ? EFB_LOGICAL_W - lx : 0;
            if (ly + lh > EFB_LOGICAL_H) lh = ly < EFB_LOGICAL_H ? EFB_LOGICAL_H - ly : 0;
            uint32_t px = (uint32_t) ((float) lx * sx_scale + 0.5f);
            uint32_t py = (uint32_t) ((float) ly * sy_scale + 0.5f);
            uint32_t pw = (uint32_t) ((float) lw * sx_scale + 0.5f);
            uint32_t ph = (uint32_t) ((float) lh * sy_scale + 0.5f);
            if (px + pw > ew) pw = px < ew ? ew - px : 0;
            if (py + ph > eh) ph = py < eh ? eh - py : 0;
            if (pw > 0 && ph > 0) {
                SDL_GPUBlitInfo blit = { 0 };
                blit.source.texture = gpu->efb_color;
                blit.source.x = px;
                blit.source.y = py;
                blit.source.w = pw;
                blit.source.h = ph;
                blit.destination.texture = gpu->xfb_color;
                blit.destination.x = 0;
                blit.destination.y = 0;
                blit.destination.w = ew;
                blit.destination.h = eh;
                blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
                blit.filter = SDL_GPU_FILTER_LINEAR;
                SDL_BlitGPUTexture(cmd, &blit);
            }
            if ((op->clear_flags & 1u) != 0 && pw > 0 && ph > 0) {
                clear_efb_region(gpu, cmd, px, py, pw, ph,
                                 op->clear_flags, op->clear_rgba, op->clear_z);
            }
        } else if (op->kind == TGG_OP_COPY_TEX) {
            if (rp != NULL) {
                SDL_EndGPURenderPass(rp);
                rp = NULL;
            }
            uint32_t lw = op->src_w;
            uint32_t lh = op->src_h;
            if (op->src_x < EFB_LOGICAL_W && op->src_y < EFB_LOGICAL_H) {
                if (op->src_x + lw > EFB_LOGICAL_W) lw = EFB_LOGICAL_W - op->src_x;
                if (op->src_y + lh > EFB_LOGICAL_H) lh = EFB_LOGICAL_H - op->src_y;
                if (lw > 0 && lh > 0 && op->dst_tex_id > 0 && op->dst_tex_id < MAX_TEXTURES &&
                    gpu->textures[op->dst_tex_id].tex != NULL)
                {
                    TexSlot* dst = &gpu->textures[op->dst_tex_id];
                    uint32_t dw = op->dst_w ? op->dst_w : dst->w;
                    uint32_t dh = op->dst_h ? op->dst_h : dst->h;
                    SDL_GPUColorTargetInfo cct = { 0 };
                    cct.texture = dst->tex;
                    cct.load_op = SDL_GPU_LOADOP_DONT_CARE;
                    cct.store_op = SDL_GPU_STOREOP_STORE;
                    SDL_GPURenderPass* crp = SDL_BeginGPURenderPass(cmd, &cct, 1, NULL);
                    if (crp != NULL) {
                        SDL_GPUViewport vp = { 0.0f, 0.0f, (float) dw, (float) dh, 0.0f, 1.0f };
                        SDL_Rect sc = { 0, 0, (int) dw, (int) dh };
                        SDL_BindGPUGraphicsPipeline(crp, gpu->copy_tex_pipe);
                        SDL_SetGPUViewport(crp, &vp);
                        SDL_SetGPUScissor(crp, &sc);
                        SDL_GPUTextureSamplerBinding tb = {
                            .texture = gpu->efb_color,
                            .sampler = gpu->linear_sampler,
                        };
                        SDL_BindGPUFragmentSamplers(crp, 0, &tb, 1);
                        struct {
                            float uv_rect[4];
                            uint32_t meta[4];
                        } cparams = {
                            {
                                (float) op->src_x / (float) EFB_LOGICAL_W,
                                (float) op->src_y / (float) EFB_LOGICAL_H,
                                (float) lw / (float) EFB_LOGICAL_W,
                                (float) lh / (float) EFB_LOGICAL_H,
                            },
                            { op->dst_fmt, 0, 0, 0 },
                        };
                        SDL_PushGPUFragmentUniformData(cmd, 0, &cparams, (uint32_t) sizeof(cparams));
                        SDL_DrawGPUPrimitives(crp, 3, 1, 0, 0);
                        SDL_EndGPURenderPass(crp);
                    }
                }
                if ((op->clear_flags & 1u) != 0 && lw > 0 && lh > 0) {
                    uint32_t px = (uint32_t) ((float) op->src_x * sx_scale + 0.5f);
                    uint32_t py = (uint32_t) ((float) op->src_y * sy_scale + 0.5f);
                    uint32_t pw = (uint32_t) ((float) lw * sx_scale + 0.5f);
                    uint32_t ph = (uint32_t) ((float) lh * sy_scale + 0.5f);
                    clear_efb_region(gpu, cmd, px, py, pw, ph,
                                     op->clear_flags, op->clear_rgba, op->clear_z);
                }
            }
        }
    }

    if (rp != NULL) {
        SDL_EndGPURenderPass(rp);
        rp = NULL;
    }

    /* 2b. When capturing readback, composite ui2d onto XFB so screenshots include mod HUDs */
    bool ui2d_drawn_on_xfb = false;
    if (frame->readback_rgba != NULL && frame->ui2d_op_count > 0 && frame->ui2d_vert_count > 0) {
        SDL_GPUGraphicsPipeline* uipipe =
            get_ui2d_pipeline(gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, false);
        if (uipipe != NULL) {
            SDL_GPUColorTargetInfo ct = { 0 };
            ct.texture = gpu->xfb_color;
            ct.load_op = SDL_GPU_LOADOP_LOAD;
            ct.store_op = SDL_GPU_STOREOP_STORE;
            SDL_GPURenderPass* urp = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
            if (urp != NULL) {
                draw_ui2d_into_pass(gpu, cmd, urp, frame, uipipe, ew, eh);
                SDL_EndGPURenderPass(urp);
                ui2d_drawn_on_xfb = true;
            }
        }
    }

    /* 3. Present XFB to claimed window swapchain (+ native-res ui2d overlay) */
    if (frame->present && gpu->window != NULL) {
        SDL_GPUTexture* swapchain = NULL;
        uint32_t sw = 0, sh = 0;
        if (SDL_WaitAndAcquireGPUSwapchainTexture(cmd, gpu->window, &swapchain, &sw, &sh) &&
            swapchain != NULL && sw > 0 && sh > 0)
        {
            SDL_GPUTextureFormat sfmt = SDL_GetGPUSwapchainTextureFormat(gpu->device, gpu->window);
            SDL_GPUGraphicsPipeline* ppipe = get_present_pipeline(gpu, sfmt);
            if (ppipe != NULL) {
                SDL_GPUColorTargetInfo ct = { 0 };
                ct.texture = swapchain;
                ct.load_op = SDL_GPU_LOADOP_CLEAR;
                ct.store_op = SDL_GPU_STOREOP_STORE;
                ct.clear_color.a = 1.0f;
                SDL_GPURenderPass* prp = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
                if (prp != NULL) {
                    /* Aspect-fit XFB (4:3 or widescreen) inside window */
                    float target_aspect = (float) ew / (float) eh;
                    float win_aspect = (float) sw / (float) sh;
                    float vx = 0.0f, vy = 0.0f, vw = (float) sw, vh = (float) sh;
                    if (win_aspect > target_aspect) {
                        vw = vh * target_aspect;
                        vx = ((float) sw - vw) * 0.5f;
                    } else {
                        vh = vw / target_aspect;
                        vy = ((float) sh - vh) * 0.5f;
                    }
                    SDL_GPUViewport vp = { vx, vy, vw, vh, 0.0f, 1.0f };
                    SDL_Rect sc = { 0, 0, (int) sw, (int) sh };
                    SDL_BindGPUGraphicsPipeline(prp, ppipe);
                    SDL_SetGPUViewport(prp, &vp);
                    SDL_SetGPUScissor(prp, &sc);
                    SDL_GPUTextureSamplerBinding tb = {
                        .texture = gpu->xfb_color,
                        .sampler = gpu->linear_sampler,
                    };
                    SDL_BindGPUFragmentSamplers(prp, 0, &tb, 1);
                    SDL_DrawGPUPrimitives(prp, 3, 1, 0, 0);

                    /* Composite native-res ui2d directly on swapchain (full window width!) */
                    if (!ui2d_drawn_on_xfb && frame->ui2d_op_count > 0 &&
                        frame->ui2d_vert_count > 0)
                    {
                        SDL_GPUGraphicsPipeline* uipipe = get_ui2d_pipeline(gpu, sfmt, true);
                        draw_ui2d_into_pass(gpu, cmd, prp, frame, uipipe, sw, sh);
                    }

                    SDL_EndGPURenderPass(prp);
                }
            }
        }
    }

    /* 4. Optional XFB readback for automated verification */
    if (frame->readback_rgba != NULL) {
        uint32_t fb_bytes = ew * eh * 4u;
        if (!ensure_xfer_down(gpu, fb_bytes)) {
            SDL_SubmitGPUCommandBuffer(cmd);
            return false;
        }
        SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureRegion src = { 0 };
        src.texture = gpu->xfb_color;
        src.w = ew;
        src.h = eh;
        src.d = 1;
        SDL_GPUTextureTransferInfo dst = { 0 };
        dst.transfer_buffer = gpu->xfer_down;
        dst.pixels_per_row = ew;
        dst.rows_per_layer = eh;
        SDL_DownloadFromGPUTexture(cp, &src, &dst);
        SDL_EndGPUCopyPass(cp);

        SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        if (fence == NULL) {
            return false;
        }
        SDL_WaitForGPUFences(gpu->device, true, &fence, 1);
        SDL_ReleaseGPUFence(gpu->device, fence);

        const void* mapped = SDL_MapGPUTransferBuffer(gpu->device, gpu->xfer_down, false);
        if (mapped != NULL) {
            memcpy(frame->readback_rgba, mapped, fb_bytes);
            SDL_UnmapGPUTransferBuffer(gpu->device, gpu->xfer_down);
        }
        return true;
    }

    return SDL_SubmitGPUCommandBuffer(cmd);
}

/* ---- M0 smoke test (kept intact for ctest -R gfx-smoke) ---- */

typedef struct {
    float x, y;
    float r, g, b, a;
} SmokeVertex;

typedef struct {
    float scale[2];
    float offset[2];
} SmokeVertUniform;

typedef struct {
    float tint[4];
} SmokeFragUniform;

bool tgg_gpu_smoke_triangle(TggGpu* gpu, uint32_t w, uint32_t h, uint8_t* out_rgba)
{
    if (gpu == NULL || gpu->device == NULL || out_rgba == NULL || w == 0 || h == 0) {
        return false;
    }

    bool ok = false;
    SDL_GPUShader* vs = NULL;
    SDL_GPUShader* fs = NULL;
    SDL_GPUTexture* target = NULL;
    SDL_GPUBuffer* vbuf = NULL;
    SDL_GPUTransferBuffer* up = NULL;
    SDL_GPUTransferBuffer* down = NULL;
    SDL_GPUGraphicsPipeline* pipe = NULL;

    vs = create_shader_from_blob(gpu, &tgg_shader_smoke_vert);
    fs = create_shader_from_blob(gpu, &tgg_shader_smoke_frag);
    if (vs == NULL || fs == NULL) {
        goto cleanup;
    }

    SDL_GPUTextureCreateInfo tex_info = { 0 };
    tex_info.type = SDL_GPU_TEXTURETYPE_2D;
    tex_info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tex_info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tex_info.width = w;
    tex_info.height = h;
    tex_info.layer_count_or_depth = 1;
    tex_info.num_levels = 1;
    tex_info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    target = SDL_CreateGPUTexture(gpu->device, &tex_info);
    if (target == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_CreateGPUTexture failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    const SmokeVertex verts[3] = {
        {  0.0f,  0.75f, 1.0f, 0.0f, 0.0f, 1.0f },
        { -0.75f, -0.75f, 0.0f, 1.0f, 0.0f, 1.0f },
        {  0.75f, -0.75f, 0.0f, 0.0f, 1.0f, 1.0f },
    };

    SDL_GPUBufferCreateInfo vbuf_info = { 0 };
    vbuf_info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    vbuf_info.size = (Uint32) sizeof(verts);
    vbuf = SDL_CreateGPUBuffer(gpu->device, &vbuf_info);
    if (vbuf == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_CreateGPUBuffer failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    SDL_GPUTransferBufferCreateInfo up_info = { 0 };
    up_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    up_info.size = (Uint32) sizeof(verts);
    up = SDL_CreateGPUTransferBuffer(gpu->device, &up_info);
    if (up == NULL) {
        goto cleanup;
    }
    void* up_ptr = SDL_MapGPUTransferBuffer(gpu->device, up, false);
    if (up_ptr == NULL) {
        goto cleanup;
    }
    memcpy(up_ptr, verts, sizeof(verts));
    SDL_UnmapGPUTransferBuffer(gpu->device, up);

    const Uint32 fb_bytes = w * h * 4u;
    SDL_GPUTransferBufferCreateInfo down_info = { 0 };
    down_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    down_info.size = fb_bytes;
    down = SDL_CreateGPUTransferBuffer(gpu->device, &down_info);
    if (down == NULL) {
        goto cleanup;
    }

    SDL_GPUVertexBufferDescription vb_desc = { 0 };
    vb_desc.slot = 0;
    vb_desc.pitch = (Uint32) sizeof(SmokeVertex);
    vb_desc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    SDL_GPUVertexAttribute attrs[2] = { 0 };
    attrs[0].location = 0;
    attrs[0].buffer_slot = 0;
    attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[0].offset = 0;
    attrs[1].location = 1;
    attrs[1].buffer_slot = 0;
    attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
    attrs[1].offset = 2u * (Uint32) sizeof(float);

    SDL_GPUColorTargetDescription ct_desc = { 0 };
    ct_desc.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    SDL_GPUGraphicsPipelineCreateInfo pinfo = { 0 };
    pinfo.vertex_shader = vs;
    pinfo.fragment_shader = fs;
    pinfo.vertex_input_state.vertex_buffer_descriptions = &vb_desc;
    pinfo.vertex_input_state.num_vertex_buffers = 1;
    pinfo.vertex_input_state.vertex_attributes = attrs;
    pinfo.vertex_input_state.num_vertex_attributes = 2;
    pinfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pinfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pinfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pinfo.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pinfo.target_info.color_target_descriptions = &ct_desc;
    pinfo.target_info.num_color_targets = 1;

    pipe = SDL_CreateGPUGraphicsPipeline(gpu->device, &pinfo);
    if (pipe == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_CreateGPUGraphicsPipeline failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device);
    if (cmd == NULL) {
        goto cleanup;
    }

    SDL_GPUCopyPass* copy_up = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation tb_loc = { .transfer_buffer = up, .offset = 0 };
    SDL_GPUBufferRegion vb_reg = { .buffer = vbuf, .offset = 0, .size = (Uint32) sizeof(verts) };
    SDL_UploadToGPUBuffer(copy_up, &tb_loc, &vb_reg, false);
    SDL_EndGPUCopyPass(copy_up);

    SDL_GPUColorTargetInfo target_info = { 0 };
    target_info.texture = target;
    target_info.clear_color.r = 0.05f;
    target_info.clear_color.g = 0.08f;
    target_info.clear_color.b = 0.10f;
    target_info.clear_color.a = 1.0f;
    target_info.load_op = SDL_GPU_LOADOP_CLEAR;
    target_info.store_op = SDL_GPU_STOREOP_STORE;

    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &target_info, 1, NULL);
    SDL_BindGPUGraphicsPipeline(pass, pipe);
    SDL_GPUBufferBinding vb_bind = { .buffer = vbuf, .offset = 0 };
    SDL_BindGPUVertexBuffers(pass, 0, &vb_bind, 1);

    const SmokeVertUniform vu = { { 1.0f, 1.0f }, { 0.0f, 0.0f } };
    const SmokeFragUniform fu = { { 1.0f, 1.0f, 1.0f, 1.0f } };
    SDL_PushGPUVertexUniformData(cmd, 0, &vu, (Uint32) sizeof(vu));
    SDL_PushGPUFragmentUniformData(cmd, 0, &fu, (Uint32) sizeof(fu));

    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);

    SDL_GPUCopyPass* copy_down = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src_reg = { .texture = target, .w = w, .h = h, .d = 1 };
    SDL_GPUTextureTransferInfo dst_info = {
        .transfer_buffer = down,
        .offset = 0,
        .pixels_per_row = w,
        .rows_per_layer = h,
    };
    SDL_DownloadFromGPUTexture(copy_down, &src_reg, &dst_info);
    SDL_EndGPUCopyPass(copy_down);

    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (fence == NULL) {
        goto cleanup;
    }
    if (!SDL_WaitForGPUFences(gpu->device, true, &fence, 1)) {
        SDL_ReleaseGPUFence(gpu->device, fence);
        goto cleanup;
    }
    SDL_ReleaseGPUFence(gpu->device, fence);

    const void* down_ptr = SDL_MapGPUTransferBuffer(gpu->device, down, false);
    if (down_ptr == NULL) {
        goto cleanup;
    }
    memcpy(out_rgba, down_ptr, fb_bytes);
    SDL_UnmapGPUTransferBuffer(gpu->device, down);
    ok = true;

cleanup:
    if (pipe != NULL) SDL_ReleaseGPUGraphicsPipeline(gpu->device, pipe);
    if (down != NULL) SDL_ReleaseGPUTransferBuffer(gpu->device, down);
    if (up != NULL) SDL_ReleaseGPUTransferBuffer(gpu->device, up);
    if (vbuf != NULL) SDL_ReleaseGPUBuffer(gpu->device, vbuf);
    if (target != NULL) SDL_ReleaseGPUTexture(gpu->device, target);
    if (fs != NULL) SDL_ReleaseGPUShader(gpu->device, fs);
    if (vs != NULL) SDL_ReleaseGPUShader(gpu->device, vs);
    return ok;
}
