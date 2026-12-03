/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * SDL3 GPU device lifecycle, shader loading, EFB/XFB targets, and
 * growable pipeline / sampler / texture / buffer caches.
 */
#include "gpu_internal.h"

SDL_GPUShader* tgg_gpu_create_shader(TggGpu* gpu, const TggShaderBlob* blob)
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

bool tgg_gpu_ensure_xfer_up(TggGpu* gpu, uint32_t size)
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

bool tgg_gpu_ensure_xfer_down(TggGpu* gpu, uint32_t size)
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

bool tgg_gpu_ensure_geom_buffers(TggGpu* gpu, uint32_t vbytes, uint32_t ibytes)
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

bool tgg_gpu_ensure_ui2d_vbuf(TggGpu* gpu, uint32_t bytes)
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

bool tgg_gpu_ensure_efb_targets(TggGpu* gpu, uint32_t w, uint32_t h)
{
    if (w < EFB_LOGICAL_W) w = EFB_LOGICAL_W;
    if (h < EFB_LOGICAL_H) h = EFB_LOGICAL_H;
    if (w > 4096u) w = 4096u;
    if (h > 3072u) h = 3072u;
    if (gpu->efb_color != NULL && gpu->efb_depth != NULL && gpu->xfb_color != NULL &&
        gpu->efb_w == w && gpu->efb_h == h)
    {
        return true;
    }
    SDL_GPUTexture* old_xfb = NULL;
    uint32_t old_w = gpu->efb_w;
    uint32_t old_h = gpu->efb_h;
    if (gpu->efb_color != NULL) {
        SDL_ReleaseGPUTexture(gpu->device, gpu->efb_color);
        gpu->efb_color = NULL;
    }
    if (gpu->efb_depth != NULL) {
        SDL_ReleaseGPUTexture(gpu->device, gpu->efb_depth);
        gpu->efb_depth = NULL;
    }
    if (gpu->xfb_color != NULL) {
        if (gpu->efb_initialized && old_w > 0 && old_h > 0) {
            old_xfb = gpu->xfb_color;
        } else {
            SDL_ReleaseGPUTexture(gpu->device, gpu->xfb_color);
        }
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
        if (old_xfb) { SDL_ReleaseGPUTexture(gpu->device, old_xfb); }
        if (gpu->efb_color) { SDL_ReleaseGPUTexture(gpu->device, gpu->efb_color); gpu->efb_color = NULL; }
        if (gpu->efb_depth) { SDL_ReleaseGPUTexture(gpu->device, gpu->efb_depth); gpu->efb_depth = NULL; }
        if (gpu->xfb_color) { SDL_ReleaseGPUTexture(gpu->device, gpu->xfb_color); gpu->xfb_color = NULL; }
        gpu->efb_w = 0;
        gpu->efb_h = 0;
        gpu->efb_initialized = false;
        gpu->skip_first_copy_disp_blit = false;
        return false;
    }
    if (old_xfb != NULL) {
        if (gpu->prev_xfb_color != NULL) {
            SDL_ReleaseGPUTexture(gpu->device, gpu->prev_xfb_color);
        }
        gpu->prev_xfb_color = old_xfb;
        gpu->prev_xfb_w = old_w;
        gpu->prev_xfb_h = old_h;
        gpu->skip_first_copy_disp_blit = true;
    }
    gpu->efb_w = w;
    gpu->efb_h = h;
    gpu->efb_initialized = false;
    return true;
}

static void release_core_resources(TggGpu* gpu)
{
    if (gpu == NULL || gpu->device == NULL) {
        return;
    }
    if (gpu->copy_tex_pipe) { SDL_ReleaseGPUGraphicsPipeline(gpu->device, gpu->copy_tex_pipe); gpu->copy_tex_pipe = NULL; }
    if (gpu->linear_sampler) { SDL_ReleaseGPUSampler(gpu->device, gpu->linear_sampler); gpu->linear_sampler = NULL; }
    if (gpu->white_tex) { SDL_ReleaseGPUTexture(gpu->device, gpu->white_tex); gpu->white_tex = NULL; }
    if (gpu->prev_xfb_color) { SDL_ReleaseGPUTexture(gpu->device, gpu->prev_xfb_color); gpu->prev_xfb_color = NULL; }
    gpu->prev_xfb_w = 0;
    gpu->prev_xfb_h = 0;
    if (gpu->xfb_color) { SDL_ReleaseGPUTexture(gpu->device, gpu->xfb_color); gpu->xfb_color = NULL; }
    if (gpu->efb_depth) { SDL_ReleaseGPUTexture(gpu->device, gpu->efb_depth); gpu->efb_depth = NULL; }
    if (gpu->efb_color) { SDL_ReleaseGPUTexture(gpu->device, gpu->efb_color); gpu->efb_color = NULL; }
    gpu->efb_w = 0;
    gpu->efb_h = 0;
    gpu->efb_initialized = false;
    gpu->skip_first_copy_disp_blit = false;
    if (gpu->gx_vs) { SDL_ReleaseGPUShader(gpu->device, gpu->gx_vs); gpu->gx_vs = NULL; }
    if (gpu->gx_fs) { SDL_ReleaseGPUShader(gpu->device, gpu->gx_fs); gpu->gx_fs = NULL; }
    if (gpu->gx_ztex_fs) { SDL_ReleaseGPUShader(gpu->device, gpu->gx_ztex_fs); gpu->gx_ztex_fs = NULL; }
    if (gpu->present_vs) { SDL_ReleaseGPUShader(gpu->device, gpu->present_vs); gpu->present_vs = NULL; }
    if (gpu->present_fs) { SDL_ReleaseGPUShader(gpu->device, gpu->present_fs); gpu->present_fs = NULL; }
    if (gpu->clear_vs) { SDL_ReleaseGPUShader(gpu->device, gpu->clear_vs); gpu->clear_vs = NULL; }
    if (gpu->clear_fs) { SDL_ReleaseGPUShader(gpu->device, gpu->clear_fs); gpu->clear_fs = NULL; }
    if (gpu->copy_tex_fs) { SDL_ReleaseGPUShader(gpu->device, gpu->copy_tex_fs); gpu->copy_tex_fs = NULL; }
    if (gpu->ui2d_vs) { SDL_ReleaseGPUShader(gpu->device, gpu->ui2d_vs); gpu->ui2d_vs = NULL; }
    if (gpu->ui2d_fs) { SDL_ReleaseGPUShader(gpu->device, gpu->ui2d_fs); gpu->ui2d_fs = NULL; }
}

bool tgg_gpu_ensure_resources(TggGpu* gpu)
{
    if (gpu->shaders_ready) {
        return true;
    }
    if (gpu->resources_failed) {
        return false;
    }
    gpu->gx_vs = tgg_gpu_create_shader(gpu, &tgg_shader_gx_vert);
    gpu->gx_fs = tgg_gpu_create_shader(gpu, &tgg_shader_gx_frag);
    gpu->gx_ztex_fs = tgg_gpu_create_shader(gpu, &tgg_shader_gx_ztex_frag);
    gpu->present_vs = tgg_gpu_create_shader(gpu, &tgg_shader_present_vert);
    gpu->present_fs = tgg_gpu_create_shader(gpu, &tgg_shader_present_frag);
    gpu->clear_vs = tgg_gpu_create_shader(gpu, &tgg_shader_clear_vert);
    gpu->clear_fs = tgg_gpu_create_shader(gpu, &tgg_shader_clear_frag);
    gpu->copy_tex_fs = tgg_gpu_create_shader(gpu, &tgg_shader_copy_tex_frag);
    gpu->ui2d_vs = tgg_gpu_create_shader(gpu, &tgg_shader_ui2d_vert);
    gpu->ui2d_fs = tgg_gpu_create_shader(gpu, &tgg_shader_ui2d_frag);
    if (!gpu->gx_vs || !gpu->gx_fs || !gpu->gx_ztex_fs || !gpu->present_vs || !gpu->present_fs ||
        !gpu->clear_vs || !gpu->clear_fs || !gpu->copy_tex_fs || !gpu->ui2d_vs || !gpu->ui2d_fs)
    {
        goto fail;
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
        goto fail;
    }

    if (!tgg_gpu_ensure_efb_targets(gpu, EFB_LOGICAL_W, EFB_LOGICAL_H)) {
        goto fail;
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
        goto fail;
    }

    /* Upload 1x1 white fallback texel */
    if (!tgg_gpu_ensure_xfer_up(gpu, 4)) {
        goto fail;
    }
    uint8_t* ptr = (uint8_t*) SDL_MapGPUTransferBuffer(gpu->device, gpu->xfer_up, true);
    if (ptr == NULL) {
        fprintf(stderr, "tgg-gfx: failed mapping transfer buffer for white_tex: %s\n",
                SDL_GetError());
        goto fail;
    }
    ptr[0] = 255;
    ptr[1] = 255;
    ptr[2] = 255;
    ptr[3] = 255;
    SDL_UnmapGPUTransferBuffer(gpu->device, gpu->xfer_up);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device);
    if (cmd == NULL) {
        fprintf(stderr, "tgg-gfx: failed acquiring command buffer for white_tex: %s\n",
                SDL_GetError());
        goto fail;
    }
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
    if (!SDL_SubmitGPUCommandBuffer(cmd)) {
        fprintf(stderr, "tgg-gfx: failed submitting white_tex upload: %s\n", SDL_GetError());
        goto fail;
    }

    gpu->shaders_ready = true;
    return true;

fail:
    release_core_resources(gpu);
    gpu->resources_failed = true;
    return false;
}

bool tgg_gpu_init_resources(TggGpu* gpu)
{
    if (gpu == NULL || gpu->device == NULL) {
        return false;
    }
    return tgg_gpu_ensure_resources(gpu);
}

void tgg_gpu_show_fatal_error(const char* title, const char* message)
{
    if (title == NULL) title = "tgg-melee";
    if (message == NULL) message = "Graphics initialization failed.";
    fprintf(stderr, "%s: %s\n", title, message);
    const char* drv = SDL_GetCurrentVideoDriver();
    if (drv != NULL && strcmp(drv, "offscreen") != 0 && strcmp(drv, "dummy") != 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, message, NULL);
    }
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

SDL_GPUGraphicsPipeline* tgg_gpu_get_gx_pipeline(TggGpu* gpu, uint32_t key)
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
            bool use_ztex = ((key >> 19u) & 1u) != 0;
            bool dst_alpha_zero = ((key >> 20u) & 1u) != 0;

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

            SDL_GPUColorTargetDescription ct = { 0 };
            ct.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            uint8_t cmask = 0;
            if (clr_upd) {
                cmask |= SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
            }
            if (alp_upd) {
                cmask |= SDL_GPU_COLORCOMPONENT_A;
            }
            ct.blend_state.enable_color_write_mask = true;
            ct.blend_state.color_write_mask = cmask;
            if (blend_ty == 1u) {
                ct.blend_state.enable_blend = true;
                ct.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
                ct.blend_state.src_color_blendfactor = map_blend_factor(blend_src, true);
                ct.blend_state.dst_color_blendfactor = map_blend_factor(blend_dst, false);
                ct.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
                ct.blend_state.src_alpha_blendfactor =
                    dst_alpha_zero ? SDL_GPU_BLENDFACTOR_ZERO : SDL_GPU_BLENDFACTOR_ONE;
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
            /* Lines and points are expanded into screen-space quads in render.rs. */
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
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
                /* Negative-cache failed key so we don't retry and spam on every draw. */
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

SDL_GPUGraphicsPipeline* tgg_gpu_get_clear_pipeline(TggGpu* gpu, uint32_t mask3)
{
    mask3 &= 7u;
    if (gpu->clear_pipes[mask3] != NULL) {
        return gpu->clear_pipes[mask3];
    }
    if ((gpu->clear_pipe_failed_mask & (1u << mask3)) != 0) {
        return NULL;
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
    if (gpu->clear_pipes[mask3] == NULL) {
        fprintf(stderr, "tgg-gfx: CreateGPUGraphicsPipeline(clear mask=%u) failed: %s\n",
                mask3, SDL_GetError());
        gpu->clear_pipe_failed_mask |= (uint8_t) (1u << mask3);
    }
    return gpu->clear_pipes[mask3];
}

SDL_GPUGraphicsPipeline* tgg_gpu_get_present_pipeline(TggGpu* gpu, SDL_GPUTextureFormat fmt)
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

SDL_GPUGraphicsPipeline* tgg_gpu_get_ui2d_pipeline(TggGpu* gpu, SDL_GPUTextureFormat fmt,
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

static bool grow_sampler_table(TggGpu* gpu)
{
    uint32_t new_cap = gpu->samp_cap ? (gpu->samp_cap * 2u) : SAMP_HASH_INIT;
    SampEntry* next = calloc(new_cap, sizeof(*next));
    if (next == NULL) {
        return false;
    }
    uint32_t mask = new_cap - 1u;
    for (uint32_t i = 0; i < gpu->samp_cap; i++) {
        if (!gpu->samplers[i].used) {
            continue;
        }
        uint32_t slot = (gpu->samplers[i].key * 2654435761u) & mask;
        while (next[slot].used) {
            slot = (slot + 1u) & mask;
        }
        next[slot] = gpu->samplers[i];
    }
    free(gpu->samplers);
    gpu->samplers = next;
    gpu->samp_cap = new_cap;
    return true;
}

SDL_GPUSampler* tgg_gpu_get_sampler(TggGpu* gpu, uint32_t key)
{
    if (key == 0) {
        return gpu->linear_sampler;
    }
    if (gpu->samp_cap == 0 || (gpu->samp_count + 1u) * 10u >= gpu->samp_cap * 7u) {
        if (!grow_sampler_table(gpu) && gpu->samp_cap == 0) {
            return gpu->linear_sampler;
        }
    }
    uint32_t mask = gpu->samp_cap - 1u;
    uint32_t idx = (key * 2654435761u) & mask;
    for (uint32_t step = 0; step < gpu->samp_cap; step++) {
        uint32_t slot = (idx + step) & mask;
        if (!gpu->samplers[slot].used) {
            uint32_t wrap_s = key & 3u;
            uint32_t wrap_t = (key >> 2u) & 3u;
            uint32_t min_f = (key >> 4u) & 7u;
            uint32_t mag_f = (key >> 7u) & 1u;
            uint32_t aniso = (key >> 8u) & 3u;
            uint32_t min_lod = (key >> 10u) & 0xFu;
            uint32_t max_lod = (key >> 14u) & 0xFu;
            int8_t lod_bias_q5 = (int8_t) ((key >> 18u) & 0xFFu);

            SDL_GPUSamplerCreateInfo si = { 0 };
            si.address_mode_u = map_wrap(wrap_s);
            si.address_mode_v = map_wrap(wrap_t);
            si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            si.mag_filter = mag_f ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
            switch (min_f) {
            case 0:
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
            si.mip_lod_bias = ((float) lod_bias_q5) / 32.0f;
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
            gpu->samp_count++;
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
        const char* drv = cfg->preferred_driver;
        if (SDL_strcasecmp(drv, "d3d12") == 0 || SDL_strcasecmp(drv, "direct3d12") == 0) {
            drv = "direct3d12";
        } else if (SDL_strcasecmp(drv, "vulkan") == 0) {
            drv = "vulkan";
        } else if (SDL_strcasecmp(drv, "metal") == 0) {
            drv = "metal";
        }
        SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, drv);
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
    gpu->tex_next_hint = 1u;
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
        for (uint32_t i = 0; i < gpu->samp_cap; i++) {
            if (gpu->samplers[i].used && gpu->samplers[i].sampler != NULL) {
                SDL_ReleaseGPUSampler(gpu->device, gpu->samplers[i].sampler);
            }
        }
        free(gpu->samplers);
        gpu->samplers = NULL;
        gpu->samp_cap = 0;
        gpu->samp_count = 0;
        for (uint32_t i = 1; i < gpu->tex_cap; i++) {
            if (gpu->textures[i].tex != NULL) {
                SDL_ReleaseGPUTexture(gpu->device, gpu->textures[i].tex);
            }
        }
        free(gpu->textures);
        gpu->textures = NULL;
        gpu->tex_cap = 0;
        if (gpu->linear_sampler) SDL_ReleaseGPUSampler(gpu->device, gpu->linear_sampler);
        if (gpu->white_tex) SDL_ReleaseGPUTexture(gpu->device, gpu->white_tex);
        if (gpu->prev_xfb_color) SDL_ReleaseGPUTexture(gpu->device, gpu->prev_xfb_color);
        if (gpu->xfb_color) SDL_ReleaseGPUTexture(gpu->device, gpu->xfb_color);
        if (gpu->efb_depth) SDL_ReleaseGPUTexture(gpu->device, gpu->efb_depth);
        if (gpu->efb_color) SDL_ReleaseGPUTexture(gpu->device, gpu->efb_color);
        if (gpu->vbuf) SDL_ReleaseGPUBuffer(gpu->device, gpu->vbuf);
        if (gpu->ibuf) SDL_ReleaseGPUBuffer(gpu->device, gpu->ibuf);
        if (gpu->ui2d_vbuf) SDL_ReleaseGPUBuffer(gpu->device, gpu->ui2d_vbuf);
        if (gpu->xfer_up) SDL_ReleaseGPUTransferBuffer(gpu->device, gpu->xfer_up);
        if (gpu->xfer_down) SDL_ReleaseGPUTransferBuffer(gpu->device, gpu->xfer_down);
        if (gpu->tex_xfer_up) SDL_ReleaseGPUTransferBuffer(gpu->device, gpu->tex_xfer_up);
        free(gpu->tex_stage_bytes);
        gpu->tex_stage_bytes = NULL;
        gpu->tex_stage_len = 0;
        gpu->tex_stage_cap = 0;
        free(gpu->tex_uploads);
        gpu->tex_uploads = NULL;
        gpu->tex_upload_count = 0;
        gpu->tex_upload_cap = 0;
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

static uint32_t alloc_tex_slot(TggGpu* gpu)
{
    if (gpu->tex_cap == 0) {
        TexSlot* arr = calloc(TEX_TABLE_INIT, sizeof(*arr));
        if (arr == NULL) {
            return 0;
        }
        gpu->textures = arr;
        gpu->tex_cap = TEX_TABLE_INIT;
        gpu->tex_next_hint = 1u;
    }

    uint32_t cap = gpu->tex_cap;
    uint32_t start = gpu->tex_next_hint;
    if (start == 0 || start >= cap) {
        start = 1u;
    }
    for (uint32_t i = start; i < cap; i++) {
        if (gpu->textures[i].tex == NULL) {
            gpu->tex_next_hint = (i + 1u < cap) ? (i + 1u) : 1u;
            return i;
        }
    }
    for (uint32_t i = 1u; i < start; i++) {
        if (gpu->textures[i].tex == NULL) {
            gpu->tex_next_hint = (i + 1u < cap) ? (i + 1u) : 1u;
            return i;
        }
    }

    uint32_t new_cap = cap * 2u;
    if (new_cap < cap) {
        return 0;
    }
    TexSlot* grown = realloc(gpu->textures, (size_t) new_cap * sizeof(*grown));
    if (grown == NULL) {
        return 0;
    }
    memset(grown + cap, 0, (size_t) (new_cap - cap) * sizeof(*grown));
    gpu->textures = grown;
    gpu->tex_cap = new_cap;
    gpu->tex_next_hint = cap + 1u;
    return cap;
}

uint32_t tgg_gpu_tex_create(TggGpu* gpu, uint32_t w, uint32_t h, uint32_t mips, bool render_target)
{
    if (gpu == NULL || gpu->device == NULL || w == 0 || h == 0) {
        return 0;
    }
    if (mips == 0) {
        mips = 1;
    }
    uint32_t slot = alloc_tex_slot(gpu);
    if (slot == 0) {
        fprintf(stderr, "tgg-gfx: out of memory growing texture table\n");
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

static bool ensure_tex_xfer_up(TggGpu* gpu, uint32_t size)
{
    if (gpu->tex_xfer_up != NULL && gpu->tex_xfer_up_cap >= size) {
        return true;
    }
    uint32_t new_cap = gpu->tex_xfer_up_cap ? gpu->tex_xfer_up_cap : (256u * 1024u);
    while (new_cap < size) {
        if (new_cap > (UINT32_MAX / 2u)) {
            new_cap = size;
            break;
        }
        new_cap *= 2u;
    }
    if (gpu->tex_xfer_up != NULL) {
        SDL_ReleaseGPUTransferBuffer(gpu->device, gpu->tex_xfer_up);
        gpu->tex_xfer_up = NULL;
        gpu->tex_xfer_up_cap = 0;
    }
    SDL_GPUTransferBufferCreateInfo tci = { 0 };
    tci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tci.size = new_cap;
    gpu->tex_xfer_up = SDL_CreateGPUTransferBuffer(gpu->device, &tci);
    if (gpu->tex_xfer_up == NULL) {
        fprintf(stderr, "tgg-gfx: CreateGPUTransferBuffer(tex_up=%u) failed: %s\n",
                new_cap, SDL_GetError());
        return false;
    }
    gpu->tex_xfer_up_cap = new_cap;
    return true;
}

bool tgg_gpu_flush_tex_uploads(TggGpu* gpu, SDL_GPUCommandBuffer* cmd)
{
    if (gpu == NULL || gpu->device == NULL || cmd == NULL || gpu->tex_upload_count == 0) {
        return true;
    }
    if (gpu->tex_stage_len == 0 || gpu->tex_stage_len > UINT32_MAX) {
        gpu->tex_upload_count = 0;
        gpu->tex_stage_len = 0;
        return true;
    }
    uint32_t total = (uint32_t) gpu->tex_stage_len;
    if (!ensure_tex_xfer_up(gpu, total)) {
        gpu->tex_upload_count = 0;
        gpu->tex_stage_len = 0;
        return false;
    }
    void* mapped = SDL_MapGPUTransferBuffer(gpu->device, gpu->tex_xfer_up, true);
    if (mapped == NULL) {
        fprintf(stderr, "tgg-gfx: MapGPUTransferBuffer(tex_up) failed: %s\n", SDL_GetError());
        gpu->tex_upload_count = 0;
        gpu->tex_stage_len = 0;
        return false;
    }
    memcpy(mapped, gpu->tex_stage_bytes, total);
    SDL_UnmapGPUTransferBuffer(gpu->device, gpu->tex_xfer_up);

    SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
    if (cp == NULL) {
        gpu->tex_upload_count = 0;
        gpu->tex_stage_len = 0;
        return false;
    }
    for (uint32_t i = 0; i < gpu->tex_upload_count; i++) {
        const PendingTexUpload* u = &gpu->tex_uploads[i];
        TexSlot* ts = tgg_gpu_get_tex_slot(gpu, u->tex_id);
        if (ts == NULL || u->mip >= ts->mips) {
            continue;
        }
        SDL_GPUTextureTransferInfo src = { 0 };
        src.transfer_buffer = gpu->tex_xfer_up;
        src.offset = u->offset;
        src.pixels_per_row = u->w;
        src.rows_per_layer = u->h;

        SDL_GPUTextureRegion dst = { 0 };
        dst.texture = ts->tex;
        dst.mip_level = u->mip;
        dst.w = u->w;
        dst.h = u->h;
        dst.d = 1;
        SDL_UploadToGPUTexture(cp, &src, &dst, false);
    }
    SDL_EndGPUCopyPass(cp);

    gpu->tex_upload_count = 0;
    gpu->tex_stage_len = 0;
    /* Release oversized one-off stage-load buffers so steady-state RSS stays low. */
    if (gpu->tex_xfer_up_cap > (4u * 1024u * 1024u)) {
        SDL_ReleaseGPUTransferBuffer(gpu->device, gpu->tex_xfer_up);
        gpu->tex_xfer_up = NULL;
        gpu->tex_xfer_up_cap = 0;
    }
    if (gpu->tex_stage_cap > (2u * 1024u * 1024u)) {
        free(gpu->tex_stage_bytes);
        gpu->tex_stage_bytes = NULL;
        gpu->tex_stage_cap = 0;
    }
    return true;
}

void tgg_gpu_tex_upload(TggGpu* gpu, uint32_t tex_id, uint32_t mip, uint32_t w, uint32_t h,
                        const uint8_t* rgba8)
{
    if (gpu == NULL || gpu->device == NULL || rgba8 == NULL) {
        return;
    }
    TexSlot* ts = tgg_gpu_get_tex_slot(gpu, tex_id);
    if (ts == NULL || mip >= ts->mips || w == 0 || h == 0) {
        return;
    }
    size_t bytes = (size_t) w * (size_t) h * 4u;
    size_t aligned_off = (gpu->tex_stage_len + 15u) & ~(size_t) 15u;
    size_t needed = aligned_off + bytes;
    if (needed > (size_t) UINT32_MAX) {
        return;
    }
    if (needed > gpu->tex_stage_cap) {
        size_t new_cap = gpu->tex_stage_cap ? gpu->tex_stage_cap : (256u * 1024u);
        while (new_cap < needed) {
            new_cap *= 2u;
        }
        uint8_t* grown = realloc(gpu->tex_stage_bytes, new_cap);
        if (grown == NULL) {
            fprintf(stderr, "tgg-gfx: out of memory growing texture staging buffer\n");
            return;
        }
        gpu->tex_stage_bytes = grown;
        gpu->tex_stage_cap = new_cap;
    }
    if (gpu->tex_upload_count == gpu->tex_upload_cap) {
        uint32_t new_cap = gpu->tex_upload_cap ? (gpu->tex_upload_cap * 2u) : 128u;
        PendingTexUpload* grown = realloc(gpu->tex_uploads, (size_t) new_cap * sizeof(*grown));
        if (grown == NULL) {
            fprintf(stderr, "tgg-gfx: out of memory growing texture upload queue\n");
            return;
        }
        gpu->tex_uploads = grown;
        gpu->tex_upload_cap = new_cap;
    }
    memcpy(gpu->tex_stage_bytes + aligned_off, rgba8, bytes);
    gpu->tex_stage_len = needed;
    PendingTexUpload* u = &gpu->tex_uploads[gpu->tex_upload_count++];
    u->tex_id = tex_id;
    u->mip = mip;
    u->w = w;
    u->h = h;
    u->offset = (uint32_t) aligned_off;
}

void tgg_gpu_tex_destroy(TggGpu* gpu, uint32_t tex_id)
{
    if (gpu == NULL || gpu->device == NULL) {
        return;
    }
    TexSlot* ts = tgg_gpu_get_tex_slot(gpu, tex_id);
    if (ts != NULL) {
        SDL_ReleaseGPUTexture(gpu->device, ts->tex);
        memset(ts, 0, sizeof(*ts));
        if (tex_id < gpu->tex_next_hint) {
            gpu->tex_next_hint = tex_id;
        }
    }
}
