/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Low-level GPU backend interface for host/gfx.
 * Only gpu.c includes <SDL3/SDL_gpu.h> so the graphics API stays isolated.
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

TggGpu* tgg_gpu_create(const TggGpuConfig* cfg);
void tgg_gpu_destroy(TggGpu* gpu);
const char* tgg_gpu_driver_name(const TggGpu* gpu);

/* M0 smoke test: draw a colored triangle into a w*h RGBA8 offscreen target
 * using the offline-compiled smoke shaders and read back RGBA8 pixels into
 * out_rgba (must be w * h * 4 bytes). Returns true on success. */
bool tgg_gpu_smoke_triangle(TggGpu* gpu, uint32_t w, uint32_t h, uint8_t* out_rgba);

#endif /* TGG_GFX_GPU_H */
