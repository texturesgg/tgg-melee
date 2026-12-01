/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Smoke binary: verify SDL3 GPU device + offline shaders + readback. */
#include "gpu.h"

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
            fprintf(stderr, "tgg-gfx-smoke: SDL_Init(VIDEO) failed even with offscreen driver\n");
            return 1;
        }
    }

    const char* cpu_env = getenv("TGG_CPU_GPU");
    const char* drv = getenv("TGG_BACKEND");
    if (drv == NULL || drv[0] == '\0') {
        drv = getenv("TGG_GPU_DRIVER");
    }
    const TggGpuConfig cfg = {
        .debug = getenv("TGG_GFX_DEBUG") != NULL || getenv("TGG_GPU_DEBUG") != NULL,
        /* Smoke test runs on headless CI runners too; SDL3 still prefers a
         * hardware GPU when one is present, and falls back to lavapipe/WARP
         * otherwise unless TGG_CPU_GPU=0 explicitly forbids software GPUs. */
        .allow_cpu_adapter = cpu_env == NULL || cpu_env[0] != '0',
        .preferred_driver = (drv != NULL && drv[0] != '\0') ? drv : NULL,
    };
    TggGpu* gpu = tgg_gpu_create(&cfg);
    if (gpu == NULL) {
        SDL_Quit();
        return 1;
    }
    printf("tgg-gfx-smoke: driver=%s\n", tgg_gpu_driver_name(gpu));

    const uint32_t w = 128;
    const uint32_t h = 128;
    uint8_t* rgba = calloc((size_t) w * h, 4);
    if (rgba == NULL || !tgg_gpu_smoke_triangle(gpu, w, h, rgba)) {
        fprintf(stderr, "tgg-gfx-smoke: triangle draw failed\n");
        free(rgba);
        tgg_gpu_destroy(gpu);
        SDL_Quit();
        return 1;
    }

    const uint8_t* corner = &rgba[0];
    const uint8_t* center = &rgba[((h / 2) * w + (w / 2)) * 4];
    printf("tgg-gfx-smoke: corner=(%u,%u,%u,%u) center=(%u,%u,%u,%u)\n",
           corner[0], corner[1], corner[2], corner[3],
           center[0], center[1], center[2], center[3]);

    bool pass = corner[0] < 30 && corner[1] < 40 && corner[2] > 20 && corner[2] < 60 &&
                center[0] > 50 && center[1] > 50 && center[2] > 50 && center[3] == 255;

    if (out_ppm != NULL) {
        FILE* f = fopen(out_ppm, "wb");
        if (f != NULL) {
            fprintf(f, "P6\n%u %u\n255\n", w, h);
            for (uint32_t i = 0; i < w * h; i++) {
                fwrite(&rgba[i * 4], 1, 3, f);
            }
            fclose(f);
        }
    }

    free(rgba);
    tgg_gpu_destroy(gpu);
    SDL_Quit();
    if (!pass) {
        fprintf(stderr, "tgg-gfx-smoke: pixel check FAILED\n");
        return 2;
    }
    printf("tgg-gfx-smoke: OK\n");
    return 0;
}
