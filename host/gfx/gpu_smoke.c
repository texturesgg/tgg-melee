/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Offline-compiled shader + SDL3 GPU smoke test (ctest -R gfx-smoke).
 */
#include "gpu_internal.h"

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

    vs = tgg_gpu_create_shader(gpu, &tgg_shader_smoke_vert);
    fs = tgg_gpu_create_shader(gpu, &tgg_shader_smoke_frag);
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
