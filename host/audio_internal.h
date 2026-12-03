/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Internal interface shared by sdk/audio.c, audio_out.c, and sound_play.c. */
#ifndef TGG_HOST_AUDIO_INTERNAL_H
#define TGG_HOST_AUDIO_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

#define HOST_AX_RATE 32000
#define HOST_AX_FRAME 160

/* What the DSP keeps for a voice between frames. */
typedef struct HostDspVoice {
    bool run;
    bool loop;
    uint16_t format;
    uint32_t cur;
    uint32_t loop_addr;
    uint32_t end_addr;
    int16_t coef[8][2];
    uint16_t ps;
    int16_t yn1, yn2;
    uint16_t loop_ps;
    int16_t loop_yn1, loop_yn2;
    uint32_t ratio; /* 16.16 */
    uint32_t frac;
    int32_t h0, h1;
    int32_t vol; /* 0x8000 is unity */
    int32_t delta;
    float gain_l, gain_r;
    float aux_gain[4]; /* bus A left and right, bus B left and right */
    int16_t itd_hist[64];
    uint32_t itd_pos;
} HostDspVoice;

static inline int32_t host_audio_clamp16(int32_t x)
{
    return x > 32767 ? 32767 : x < -32768 ? -32768 : x;
}

/* sdk/audio.c */
int32_t host_dsp_next(HostDspVoice* d);
bool host_audio_ready(void);

/* audio_out.c */
uint64_t host_audio_now_ns(void);
void host_audio_out_open(void);
void host_audio_out_write(const int16_t* samples, uint32_t frames);
bool host_audio_out_is_wav(void);

/* sound_play.c */
void host_sound_plays_mix(int16_t* out);

#endif
