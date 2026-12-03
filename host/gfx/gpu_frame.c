/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Per-frame SDL3 GPU submission: EFB draws, clears, EFB->XFB / EFB->Tex copies,
 * native-resolution ui2d overlay, swapchain present, and optional readback.
 */
#include "gpu_internal.h"

/* Verify C push-uniform layouts against SPIR-V reflected UBO block sizes. */
_Static_assert(TGG_UBO_GX_FRAG_FSTEV_SIZE == TGG_UBO_GX_ZTEX_FRAG_FSTEV_SIZE,
               "gx.frag and gx_ztex.frag FsTev UBO sizes must match");
_Static_assert(TGG_UBO_CLEAR_VERT_CLEARVS_SIZE == 4u * sizeof(float),
               "clear.vert ClearVS UBO size mismatch");
_Static_assert(TGG_UBO_CLEAR_FRAG_CLEARFS_SIZE == 4u * sizeof(float),
               "clear.frag ClearFS UBO size mismatch");
_Static_assert(TGG_UBO_UI2D_VERT_UI2DGLOBALS_SIZE == 4u * sizeof(float),
               "ui2d.vert Ui2dGlobals UBO size mismatch");
_Static_assert(TGG_UBO_COPY_TEX_FRAG_COPYTEXPARAMS_SIZE == 32u,
               "copy_tex.frag CopyTexParams UBO size mismatch");
_Static_assert(TGG_UBO_GX_VERT_VSGLOBALS_SIZE <= 4096u,
               "VsGlobals UBO exceeds Vulkan 4096-byte push-uniform range");
_Static_assert(TGG_UBO_GX_VERT_VSLIGHTS_SIZE <= 4096u,
               "VsLights UBO exceeds Vulkan 4096-byte push-uniform range");
_Static_assert(TGG_UBO_GX_FRAG_FSTEV_SIZE <= 4096u,
               "FsTev UBO exceeds Vulkan 4096-byte push-uniform range");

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
    SDL_GPUGraphicsPipeline* cp = tgg_gpu_get_clear_pipeline(gpu, mask3);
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

static bool draw_ui2d_into_pass(TggGpu* gpu, SDL_GPUCommandBuffer** cmd_io,
                                SDL_GPURenderPass** rp_io, uint32_t* sampler_descs_io,
                                SDL_GPUTexture* split_target,
                                const TggFrameSubmit* frame, SDL_GPUGraphicsPipeline* pipe,
                                uint32_t target_w, uint32_t target_h)
{
    if (pipe == NULL || frame->ui2d_op_count == 0 || frame->ui2d_ops == NULL ||
        frame->ui2d_vert_count == 0 || gpu->ui2d_vbuf == NULL ||
        target_w == 0 || target_h == 0 || *cmd_io == NULL || *rp_io == NULL)
    {
        return true;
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
    SDL_GPUBufferBinding vbind = { .buffer = gpu->ui2d_vbuf, .offset = 0 };
    float bounds[4] = { left, right, 0.0f, 480.0f };

    SDL_BindGPUGraphicsPipeline(*rp_io, pipe);
    SDL_SetGPUViewport(*rp_io, &vp);
    SDL_BindGPUVertexBuffers(*rp_io, 0, &vbind, 1);
    SDL_PushGPUVertexUniformData(*cmd_io, 0, bounds, sizeof(bounds));

    uint32_t last_tex = UINT32_MAX;
    for (uint32_t i = 0; i < frame->ui2d_op_count; i++) {
        const TggUi2dOp* op = &frame->ui2d_ops[i];
        if (op->vert_count == 0 || op->first_vert > frame->ui2d_vert_count ||
            op->vert_count > frame->ui2d_vert_count - op->first_vert)
        {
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

        if (op->tex_id != last_tex) {
            if (*sampler_descs_io + 1u > D3D12_SAFE_SAMPLER_DESC_BUDGET) {
                if (split_target != NULL) {
                    SDL_EndGPURenderPass(*rp_io);
                    *rp_io = NULL;
                    if (!SDL_SubmitGPUCommandBuffer(*cmd_io)) {
                        fprintf(stderr, "tgg-gfx: SDL_SubmitGPUCommandBuffer(ui2d split) failed: %s\n",
                                SDL_GetError());
                        *cmd_io = NULL;
                        return false;
                    }
                    *cmd_io = SDL_AcquireGPUCommandBuffer(gpu->device);
                    if (*cmd_io == NULL) {
                        fprintf(stderr, "tgg-gfx: SDL_AcquireGPUCommandBuffer(ui2d split) failed: %s\n",
                                SDL_GetError());
                        return false;
                    }
                    *sampler_descs_io = 0;
                    SDL_GPUColorTargetInfo ct = { 0 };
                    ct.texture = split_target;
                    ct.load_op = SDL_GPU_LOADOP_LOAD;
                    ct.store_op = SDL_GPU_STOREOP_STORE;
                    *rp_io = SDL_BeginGPURenderPass(*cmd_io, &ct, 1, NULL);
                    if (*rp_io == NULL) {
                        return false;
                    }
                    SDL_BindGPUGraphicsPipeline(*rp_io, pipe);
                    SDL_SetGPUViewport(*rp_io, &vp);
                    SDL_BindGPUVertexBuffers(*rp_io, 0, &vbind, 1);
                    SDL_PushGPUVertexUniformData(*cmd_io, 0, bounds, sizeof(bounds));
                    last_tex = UINT32_MAX;
                } else {
                    static bool warned = false;
                    if (!warned) {
                        warned = true;
                        fprintf(stderr, "tgg-gfx: ui2d swapchain pass hit D3D12 sampler budget; clamping remaining ops\n");
                    }
                    break;
                }
            }
            TexSlot* ts = tgg_gpu_get_tex_slot(gpu, op->tex_id);
            SDL_GPUTexture* tex = ts != NULL ? ts->tex : gpu->white_tex;
            SDL_GPUTextureSamplerBinding tb = {
                .texture = tex,
                .sampler = gpu->linear_sampler,
            };
            SDL_BindGPUFragmentSamplers(*rp_io, 0, &tb, 1);
            *sampler_descs_io += 1u;
            last_tex = op->tex_id;
        }

        SDL_SetGPUScissor(*rp_io, &sc);
        SDL_DrawGPUPrimitives(*rp_io, op->vert_count, 1, op->first_vert, 0);
    }
    return true;
}

static bool split_cmd_if_needed(TggGpu* gpu, SDL_GPUCommandBuffer** cmd_io,
                                SDL_GPURenderPass** rp_io, uint32_t* sampler_descs_io,
                                uint32_t next_descs,
                                uint32_t* last_pipe_key, uint32_t* last_vsg,
                                uint32_t* last_vsl, uint32_t* last_fst,
                                bool* geom_bound, bool* have_vp,
                                bool* have_sc, bool* have_samplers)
{
    if (*sampler_descs_io == 0 ||
        *sampler_descs_io + next_descs <= D3D12_SAFE_SAMPLER_DESC_BUDGET)
    {
        return true;
    }
    if (*rp_io != NULL) {
        SDL_EndGPURenderPass(*rp_io);
        *rp_io = NULL;
    }
    if (!SDL_SubmitGPUCommandBuffer(*cmd_io)) {
        fprintf(stderr, "tgg-gfx: SDL_SubmitGPUCommandBuffer(split) failed: %s\n", SDL_GetError());
        *cmd_io = NULL;
        return false;
    }
    *cmd_io = SDL_AcquireGPUCommandBuffer(gpu->device);
    if (*cmd_io == NULL) {
        fprintf(stderr, "tgg-gfx: SDL_AcquireGPUCommandBuffer(split) failed: %s\n", SDL_GetError());
        return false;
    }
    *sampler_descs_io = 0;
    *last_pipe_key = UINT32_MAX;
    *last_vsg = UINT32_MAX;
    *last_vsl = UINT32_MAX;
    *last_fst = UINT32_MAX;
    *geom_bound = false;
    *have_vp = false;
    *have_sc = false;
    *have_samplers = false;
    return true;
}

bool tgg_gpu_submit_frame(TggGpu* gpu, const TggFrameSubmit* frame)
{
    if (gpu == NULL || gpu->device == NULL || frame == NULL) {
        return false;
    }
    if (!tgg_gpu_ensure_resources(gpu)) {
        return false;
    }
    uint32_t req_w = frame->efb_w ? frame->efb_w : EFB_LOGICAL_W;
    uint32_t req_h = frame->efb_h ? frame->efb_h : EFB_LOGICAL_H;
    if ((frame->op_count > 0 && frame->ops == NULL) ||
        (frame->ui2d_op_count > 0 && frame->ui2d_ops == NULL) ||
        (frame->vert_count > 0 && frame->vert_stride != 168u) ||
        (frame->ui2d_vert_count > 0 && frame->ui2d_vert_stride != 48u) ||
        (frame->vs_globals_count > 0 &&
         (frame->vs_globals == NULL || frame->vs_globals_stride != TGG_UBO_GX_VERT_VSGLOBALS_SIZE)) ||
        (frame->vs_lights_count > 0 &&
         (frame->vs_lights == NULL || frame->vs_lights_stride != TGG_UBO_GX_VERT_VSLIGHTS_SIZE)) ||
        (frame->fs_tev_count > 0 &&
         (frame->fs_tev == NULL || frame->fs_tev_stride != TGG_UBO_GX_FRAG_FSTEV_SIZE)) ||
        (frame->vs_globals != NULL && frame->vs_globals_stride != TGG_UBO_GX_VERT_VSGLOBALS_SIZE) ||
        (frame->vs_lights != NULL && frame->vs_lights_stride != TGG_UBO_GX_VERT_VSLIGHTS_SIZE) ||
        (frame->fs_tev != NULL && frame->fs_tev_stride != TGG_UBO_GX_FRAG_FSTEV_SIZE))
    {
        fprintf(stderr,
                "tgg_gpu: FFI layout mismatch (v=%u/168 ui=%u/48 vsg=%u/%u vsl=%u/%u fst=%u/%u)\n",
                frame->vert_stride, frame->ui2d_vert_stride,
                frame->vs_globals_stride, TGG_UBO_GX_VERT_VSGLOBALS_SIZE,
                frame->vs_lights_stride, TGG_UBO_GX_VERT_VSLIGHTS_SIZE,
                frame->fs_tev_stride, TGG_UBO_GX_FRAG_FSTEV_SIZE);
        return false;
    }
    if (!tgg_gpu_ensure_efb_targets(gpu, req_w, req_h)) {
        return false;
    }
    const uint32_t ew = gpu->efb_w;
    const uint32_t eh = gpu->efb_h;
    const float sx_scale = (float) ew / (float) EFB_LOGICAL_W;
    const float sy_scale = (float) eh / (float) EFB_LOGICAL_H;

    uint64_t vbytes64 = (uint64_t) frame->vert_count * (uint64_t) frame->vert_stride;
    uint64_t ibytes64 = (uint64_t) frame->index_count * (uint64_t) sizeof(uint32_t);
    uint64_t uibytes64 = (uint64_t) frame->ui2d_vert_count * (uint64_t) frame->ui2d_vert_stride;
    if (vbytes64 > UINT32_MAX || ibytes64 > UINT32_MAX || uibytes64 > UINT32_MAX ||
        vbytes64 + ibytes64 + uibytes64 > UINT32_MAX)
    {
        fprintf(stderr, "tgg-gfx: frame geometry upload size overflow\n");
        return false;
    }
    uint32_t vbytes = (uint32_t) vbytes64;
    uint32_t ibytes = (uint32_t) ibytes64;
    uint32_t uibytes = (uint32_t) uibytes64;
    uint32_t total_up = vbytes + ibytes + uibytes;
    if ((vbytes > 0 && frame->verts == NULL) ||
        (ibytes > 0 && frame->indices == NULL) ||
        (uibytes > 0 && frame->ui2d_verts == NULL))
    {
        return false;
    }
    if (total_up > 0) {
        if (vbytes > 0 || ibytes > 0) {
            if (!tgg_gpu_ensure_geom_buffers(gpu, vbytes ? vbytes : 256, ibytes ? ibytes : 256)) {
                return false;
            }
        }
        if (uibytes > 0) {
            if (!tgg_gpu_ensure_ui2d_vbuf(gpu, uibytes)) {
                return false;
            }
        }
        if (!tgg_gpu_ensure_xfer_up(gpu, total_up)) {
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

    /* 1. Flush queued texture uploads + frame vertex/index/ui2d buffers */
    if (!tgg_gpu_flush_tex_uploads(gpu, cmd)) {
        SDL_CancelGPUCommandBuffer(cmd);
        return false;
    }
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

    uint32_t cmd_sampler_descs = 0;

    /* Ensure both EFB and XFB have defined contents on first frame or after resize */
    if (!gpu->efb_initialized) {
        SDL_GPURenderPass* init_rp = begin_efb_pass(gpu, cmd, true);
        if (init_rp != NULL) {
            SDL_EndGPURenderPass(init_rp);
        }
        if (gpu->prev_xfb_color != NULL) {
            SDL_GPUBlitInfo blit = { 0 };
            blit.source.texture = gpu->prev_xfb_color;
            blit.source.w = gpu->prev_xfb_w;
            blit.source.h = gpu->prev_xfb_h;
            blit.destination.texture = gpu->xfb_color;
            blit.destination.w = ew;
            blit.destination.h = eh;
            blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
            blit.filter = SDL_GPU_FILTER_LINEAR;
            SDL_BlitGPUTexture(cmd, &blit);
            cmd_sampler_descs += 1u;
            SDL_ReleaseGPUTexture(gpu->device, gpu->prev_xfb_color);
            gpu->prev_xfb_color = NULL;
            gpu->prev_xfb_w = 0;
            gpu->prev_xfb_h = 0;
        } else {
            SDL_GPUColorTargetInfo xct = { 0 };
            xct.texture = gpu->xfb_color;
            xct.load_op = SDL_GPU_LOADOP_CLEAR;
            xct.store_op = SDL_GPU_STOREOP_STORE;
            xct.clear_color.a = 1.0f;
            SDL_GPURenderPass* xfb_rp = SDL_BeginGPURenderPass(cmd, &xct, 1, NULL);
            if (xfb_rp != NULL) {
                SDL_EndGPURenderPass(xfb_rp);
            }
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
            if (op->index_count == 0 || frame->vert_count == 0 ||
                op->first_index > frame->index_count ||
                op->index_count > frame->index_count - op->first_index ||
                op->vs_globals_idx >= frame->vs_globals_count ||
                op->vs_lights_idx >= frame->vs_lights_count ||
                op->fs_tev_idx >= frame->fs_tev_count)
            {
                continue;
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
            SDL_GPUGraphicsPipeline* pipe = tgg_gpu_get_gx_pipeline(gpu, op->pipeline_key);
            if (pipe == NULL) {
                continue;
            }
            bool need_pipe = (rp == NULL) || (op->pipeline_key != last_pipe_key);
            bool need_samp = (rp == NULL) || !have_samplers
                || memcmp(op->tex_ids, last_tex_ids, sizeof(last_tex_ids)) != 0
                || memcmp(op->sampler_keys, last_sampler_keys, sizeof(last_sampler_keys)) != 0;
            if (need_pipe || need_samp) {
                if (!split_cmd_if_needed(gpu, &cmd, &rp, &cmd_sampler_descs, 8u,
                                         &last_pipe_key, &last_vsg, &last_vsl, &last_fst,
                                         &geom_bound, &have_vp, &have_sc, &have_samplers))
                {
                    return false;
                }
                if (rp == NULL) {
                    need_pipe = true;
                    need_samp = true;
                }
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

            if (need_samp) {
                SDL_GPUTextureSamplerBinding tbinds[8];
                for (int t = 0; t < 8; t++) {
                    TexSlot* ts = tgg_gpu_get_tex_slot(gpu, op->tex_ids[t]);
                    tbinds[t].texture = ts != NULL ? ts->tex : gpu->white_tex;
                    tbinds[t].sampler = tgg_gpu_get_sampler(gpu, op->sampler_keys[t]);
                }
                SDL_BindGPUFragmentSamplers(rp, 0, tbinds, 8);
                memcpy(last_tex_ids, op->tex_ids, sizeof(last_tex_ids));
                memcpy(last_sampler_keys, op->sampler_keys, sizeof(last_sampler_keys));
                have_samplers = true;
            }
            SDL_DrawGPUIndexedPrimitives(rp, op->index_count, 1, op->first_index, 0, 0);
            gpu->skip_first_copy_disp_blit = false;
            if (need_pipe || need_samp) {
                cmd_sampler_descs += 8u;
            }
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
                if (gpu->skip_first_copy_disp_blit) {
                    /* Right after an EFB/XFB resize, EFB was just cleared to black;
                     * keep the preserved pre-resize XFB instead of flashing black. */
                    gpu->skip_first_copy_disp_blit = false;
                } else {
                    if (!split_cmd_if_needed(gpu, &cmd, &rp, &cmd_sampler_descs, 1u,
                                             &last_pipe_key, &last_vsg, &last_vsl, &last_fst,
                                             &geom_bound, &have_vp, &have_sc, &have_samplers))
                    {
                        return false;
                    }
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
                    cmd_sampler_descs += 1u;
                }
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
                TexSlot* dst = tgg_gpu_get_tex_slot(gpu, op->dst_tex_id);
                if (lw > 0 && lh > 0 && dst != NULL) {
                    if (!split_cmd_if_needed(gpu, &cmd, &rp, &cmd_sampler_descs, 1u,
                                             &last_pipe_key, &last_vsg, &last_vsl, &last_fst,
                                             &geom_bound, &have_vp, &have_sc, &have_samplers))
                    {
                        return false;
                    }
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
                        cmd_sampler_descs += 1u;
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

    /* Ensure the post-pass (ui2d + swapchain present) has ample D3D12 sampler headroom. */
    uint64_t tail_descs = 2ull + (uint64_t) frame->ui2d_op_count * 2ull;
    if (cmd_sampler_descs > 0 &&
        (uint64_t) cmd_sampler_descs + tail_descs > (uint64_t) D3D12_SAFE_SAMPLER_DESC_BUDGET)
    {
        if (!SDL_SubmitGPUCommandBuffer(cmd)) {
            fprintf(stderr, "tgg-gfx: SDL_SubmitGPUCommandBuffer(pre-present split) failed: %s\n",
                    SDL_GetError());
            return false;
        }
        cmd = SDL_AcquireGPUCommandBuffer(gpu->device);
        if (cmd == NULL) {
            fprintf(stderr, "tgg-gfx: SDL_AcquireGPUCommandBuffer(pre-present split) failed: %s\n",
                    SDL_GetError());
            return false;
        }
        cmd_sampler_descs = 0;
    }

    /* 2b. When capturing readback, composite ui2d onto XFB so screenshots include mod HUDs */
    bool ui2d_drawn_on_xfb = false;
    if (frame->readback_rgba != NULL && frame->ui2d_op_count > 0 && frame->ui2d_vert_count > 0) {
        SDL_GPUGraphicsPipeline* uipipe =
            tgg_gpu_get_ui2d_pipeline(gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, false);
        if (uipipe != NULL) {
            SDL_GPUColorTargetInfo ct = { 0 };
            ct.texture = gpu->xfb_color;
            ct.load_op = SDL_GPU_LOADOP_LOAD;
            ct.store_op = SDL_GPU_STOREOP_STORE;
            SDL_GPURenderPass* urp = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
            if (urp != NULL) {
                bool ok = draw_ui2d_into_pass(gpu, &cmd, &urp, &cmd_sampler_descs,
                                              gpu->xfb_color, frame, uipipe, ew, eh);
                if (urp != NULL) {
                    SDL_EndGPURenderPass(urp);
                }
                if (!ok) {
                    return false;
                }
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
            SDL_GPUGraphicsPipeline* ppipe = tgg_gpu_get_present_pipeline(gpu, sfmt);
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
                    cmd_sampler_descs += 1u;
                    SDL_DrawGPUPrimitives(prp, 3, 1, 0, 0);

                    /* Composite native-res ui2d directly on swapchain (full window width!) */
                    if (!ui2d_drawn_on_xfb && frame->ui2d_op_count > 0 &&
                        frame->ui2d_vert_count > 0)
                    {
                        SDL_GPUGraphicsPipeline* uipipe = tgg_gpu_get_ui2d_pipeline(gpu, sfmt, true);
                        draw_ui2d_into_pass(gpu, &cmd, &prp, &cmd_sampler_descs,
                                            NULL, frame, uipipe, sw, sh);
                    }

                    SDL_EndGPURenderPass(prp);
                }
            }
        }
    }

    /* 4. Optional XFB readback for automated verification */
    if (frame->readback_rgba != NULL) {
        uint64_t fb_bytes64 = (uint64_t) ew * (uint64_t) eh * 4ull;
        if (fb_bytes64 > UINT32_MAX) {
            SDL_SubmitGPUCommandBuffer(cmd);
            return false;
        }
        uint32_t fb_bytes = (uint32_t) fb_bytes64;
        if (!tgg_gpu_ensure_xfer_down(gpu, fb_bytes)) {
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
        bool waited = SDL_WaitForGPUFences(gpu->device, true, &fence, 1);
        SDL_ReleaseGPUFence(gpu->device, fence);
        if (!waited) {
            return false;
        }

        const void* mapped = SDL_MapGPUTransferBuffer(gpu->device, gpu->xfer_down, false);
        if (mapped == NULL) {
            return false;
        }
        memcpy(frame->readback_rgba, mapped, fb_bytes);
        SDL_UnmapGPUTransferBuffer(gpu->device, gpu->xfer_down);
        return true;
    }

    return SDL_SubmitGPUCommandBuffer(cmd);
}
