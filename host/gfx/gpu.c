/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * SDL3 GPU backend for host/gfx.
 * This is the only translation unit that includes <SDL3/SDL_gpu.h>.
 */
#include "gpu.h"
#include "tgg_shaders.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_properties.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct TggGpu {
    SDL_GPUDevice* device;
    SDL_GPUShaderFormat shader_formats;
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

TggGpu* tgg_gpu_create(const TggGpuConfig* cfg)
{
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

void tgg_gpu_destroy(TggGpu* gpu)
{
    if (gpu == NULL) {
        return;
    }
    if (gpu->device != NULL) {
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

typedef struct {
    float x, y;
    float r, g, b, a;
} SmokeVertex;

bool tgg_gpu_smoke_triangle(TggGpu* gpu, uint32_t w, uint32_t h, uint8_t* out_rgba)
{
    if (gpu == NULL || gpu->device == NULL || out_rgba == NULL || w == 0 || h == 0) {
        return false;
    }

    bool ok = false;
    SDL_GPUShader* vs = create_shader_from_blob(gpu, &tgg_shader_smoke_vert);
    SDL_GPUShader* fs = create_shader_from_blob(gpu, &tgg_shader_smoke_frag);
    SDL_GPUTexture* target = NULL;
    SDL_GPUBuffer* vbuf = NULL;
    SDL_GPUTransferBuffer* up = NULL;
    SDL_GPUTransferBuffer* down = NULL;
    SDL_GPUGraphicsPipeline* pipe = NULL;

    if (vs == NULL || fs == NULL) {
        goto cleanup;
    }

    SDL_GPUTextureCreateInfo tinfo = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = w,
        .height = h,
        .layer_count_or_depth = 1,
        .num_levels = 1,
        .sample_count = SDL_GPU_SAMPLECOUNT_1,
    };
    target = SDL_CreateGPUTexture(gpu->device, &tinfo);
    if (target == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_CreateGPUTexture failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    const SmokeVertex verts[3] = {
        {  0.0f,  0.75f, 1.0f, 0.0f, 0.0f, 1.0f },
        { -0.75f, -0.75f, 0.0f, 1.0f, 0.0f, 1.0f },
        {  0.75f, -0.75f, 0.0f, 0.0f, 1.0f, 1.0f },
    };

    SDL_GPUBufferCreateInfo binfo = {
        .usage = SDL_GPU_BUFFERUSAGE_VERTEX,
        .size = (Uint32) sizeof(verts),
    };
    vbuf = SDL_CreateGPUBuffer(gpu->device, &binfo);
    if (vbuf == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_CreateGPUBuffer failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    SDL_GPUTransferBufferCreateInfo up_info = {
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
        .size = (Uint32) sizeof(verts),
    };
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
    SDL_GPUTransferBufferCreateInfo down_info = {
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
        .size = fb_bytes,
    };
    down = SDL_CreateGPUTransferBuffer(gpu->device, &down_info);
    if (down == NULL) {
        goto cleanup;
    }

    SDL_GPUVertexBufferDescription vb_desc = {
        .slot = 0,
        .pitch = (Uint32) sizeof(SmokeVertex),
        .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX,
    };
    SDL_GPUVertexAttribute attrs[2] = {
        { .location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = 0 },
        { .location = 1, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, .offset = 8 },
    };
    SDL_GPUColorTargetDescription ct_desc = {
        .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
    };
    SDL_GPUGraphicsPipelineCreateInfo pinfo = {
        .vertex_shader = vs,
        .fragment_shader = fs,
        .vertex_input_state = {
            .vertex_buffer_descriptions = &vb_desc,
            .num_vertex_buffers = 1,
            .vertex_attributes = attrs,
            .num_vertex_attributes = 2,
        },
        .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .rasterizer_state = {
            .fill_mode = SDL_GPU_FILLMODE_FILL,
            .cull_mode = SDL_GPU_CULLMODE_NONE,
            .front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE,
        },
        .target_info = {
            .color_target_descriptions = &ct_desc,
            .num_color_targets = 1,
        },
    };
    pipe = SDL_CreateGPUGraphicsPipeline(gpu->device, &pinfo);
    if (pipe == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_CreateGPUGraphicsPipeline failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device);
    if (cmd == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_AcquireGPUCommandBuffer failed: %s\n", SDL_GetError());
        goto cleanup;
    }

    SDL_GPUCopyPass* copy_up = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation src_buf = { .transfer_buffer = up, .offset = 0 };
    SDL_GPUBufferRegion dst_buf = { .buffer = vbuf, .offset = 0, .size = (Uint32) sizeof(verts) };
    SDL_UploadToGPUBuffer(copy_up, &src_buf, &dst_buf, false);
    SDL_EndGPUCopyPass(copy_up);

    SDL_GPUColorTargetInfo color_target = {
        .texture = target,
        .clear_color = { 0.05f, 0.08f, 0.14f, 1.0f },
        .load_op = SDL_GPU_LOADOP_CLEAR,
        .store_op = SDL_GPU_STOREOP_STORE,
    };
    SDL_GPURenderPass* rp = SDL_BeginGPURenderPass(cmd, &color_target, 1, NULL);
    SDL_BindGPUGraphicsPipeline(rp, pipe);
    SDL_GPUBufferBinding vb_bind = { .buffer = vbuf, .offset = 0 };
    SDL_BindGPUVertexBuffers(rp, 0, &vb_bind, 1);
    const float vert_u[4] = { 1.0f, 1.0f, 0.0f, 0.0f };
    const float frag_u[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    SDL_PushGPUVertexUniformData(cmd, 0, vert_u, sizeof(vert_u));
    SDL_PushGPUFragmentUniformData(cmd, 0, frag_u, sizeof(frag_u));
    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
    SDL_EndGPURenderPass(rp);

    SDL_GPUCopyPass* copy_down = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src_tex = { .texture = target, .w = w, .h = h, .d = 1 };
    SDL_GPUTextureTransferInfo dst_tex = { .transfer_buffer = down, .offset = 0, .pixels_per_row = w, .rows_per_layer = h };
    SDL_DownloadFromGPUTexture(copy_down, &src_tex, &dst_tex);
    SDL_EndGPUCopyPass(copy_down);

    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (fence == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_SubmitGPUCommandBufferAndAcquireFence failed: %s\n", SDL_GetError());
        goto cleanup;
    }
    if (!SDL_WaitForGPUFences(gpu->device, true, &fence, 1)) {
        fprintf(stderr, "tgg-gfx: SDL_WaitForGPUFences failed: %s\n", SDL_GetError());
        SDL_ReleaseGPUFence(gpu->device, fence);
        goto cleanup;
    }
    SDL_ReleaseGPUFence(gpu->device, fence);

    void* down_ptr = SDL_MapGPUTransferBuffer(gpu->device, down, false);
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
