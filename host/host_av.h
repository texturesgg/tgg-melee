/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host audio, video/SDL, pad, frame stats, and GX/UI2D renderer interfaces. */
#ifndef TGG_HOST_AV_H
#define TGG_HOST_AV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct SDL_Window;

/* sdk/audio.c, audio_out.c, sound_play.c */
void host_audio_sim(bool on);
void host_audio_sim_pump(int frame, bool output);
void host_audio_pump(void);
int host_audio_play(int sound, float volume, float pan);
void host_audio_set_volume(float volume);
float host_audio_volume(void);
void host_audio_shutdown(void);
void host_audio_each_state(void (*fn)(uint8_t* state, size_t size, void* user),
                           void* user);

/* host/gfx (in-tree Rust GX frontend + SDL3 GPU renderer) */
void tgg_gfx_init(void* sdl_window, bool headless, bool allow_cpu);
void tgg_gfx_begin_frame(void);
void tgg_gfx_set_unshown(bool unshown);
void tgg_gfx_end_frame(bool shown);
void tgg_gfx_shutdown(void);

/* Native-resolution 2D UI batcher backing tgg/draw.h (host/gfx/src/ui2d.rs) */
void tgg_gfx_ui2d_bounds(float* out_left, float* out_right);
void tgg_gfx_ui2d_begin(float* out_left, float* out_right);
void tgg_gfx_ui2d_end(void);
void tgg_gfx_ui2d_clip(bool enabled, float x, float y, float w, float h);
void tgg_gfx_ui2d_tri(float x0, float y0, float x1, float y1, float x2, float y2,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void tgg_gfx_ui2d_circle(float cx, float cy, float radius,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void tgg_gfx_ui2d_circle_outline(float cx, float cy, float radius, float width,
                                 uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void tgg_gfx_ui2d_glyph(int glyph_idx, const void* atlas_base, int glyph_count,
                        float x, float y, float w, float h,
                        uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void tgg_gfx_ui2d_image(const void* data, uint16_t tex_w, uint16_t tex_h, uint32_t gx_fmt,
                        const void* tlut_data, uint32_t tlut_fmt, uint16_t tlut_entries,
                        float x, float y, float w, float h,
                        uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/* sdk/vi.c */
void host_sdl_init(bool headless, bool start_fullscreen);
void host_sdl_shutdown(void);
struct SDL_Window* host_window(void);
void host_vi_begin(void);
void host_vi_begin_unshown(void);
void host_vi_flush_unshown(void);

/* sdk/pad.c */
void host_pad_init(bool headless);
void host_pad_event(const void* sdl_event);
void host_pad_shutdown(void);

/* frame_stats.c */
void host_frame_stats_begin(void);
void host_frame_stats_end(uint32_t retrace_count);
void host_frame_stats_report(void);

#endif
