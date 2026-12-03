/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Host audio output: SDL3 playback stream with adaptive drift control, master
 * volume, clean shutdown, and optional WAV dumping ($TGG_AUDIO_DUMP).
 *
 * The mixer and the device run on two clocks. In a match the mixer makes
 * 16.68 ms of sound per logic frame (host_audio_sim_pump), and logic frames
 * come from the game's pad poll alarm, 60 Hz of the machine's clock: 0.1%
 * more sound than the 59.94 Hz fields it's counted in, and the device plays
 * at its own crystal's rate besides. Left alone the difference waits in the
 * device's queue, a second of lag every 17 minutes. So the output keeps the
 * queue near OUT_TARGET_MS: over each window it takes the least that was
 * queued when new frames came (the device takes a buffer at a time, so that
 * is the sound that really waits), plays up to 0.5% faster or slower to
 * close the gap, and drops whole mixer frames only when far over (the burst
 * after a hitch, fast-forward). It's all after the mix: the game's sound
 * code, and so the simulation, never sees it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <SDL3/SDL.h>

#include "audio_internal.h"
#include "host_av.h"
#include "host_io.h"
#include "platform.h"

#define OUT_TARGET_MS 12 /* least queued over a window */
#define OUT_FAR_MS 50    /* least queued above this: drop down to the target */
#define OUT_DROP_MS 80   /* queued above this: drop frames as they come */
#define OUT_WINDOW_NS 250000000ull
#define OUT_MAX_RATIO 0.005f
#define MS_BYTES(ms) ((ms) * (HOST_AX_RATE * 4 / 1000))

static FILE* wav;
static uint32_t wav_bytes;
static SDL_AudioStream* stream;
static bool sdl_audio_init;
static float master_volume = 1.0f;

static struct {
    uint64_t t_window;
    int qmin;
    float ratio;
    int drop; /* bytes to drop, after a window far over */
    /* TGG_AUDIO_LATENCY=1: a line a second of how long sound waits */
    int log;
    uint64_t t_log;
    int lmin, lmax;
    double lsum;
    uint32_t n, made, dropped;
} out = { .qmin = 1 << 30, .ratio = 1.0f, .log = -1, .lmin = 1 << 30 };

uint64_t host_audio_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000000ull + (uint64_t) ts.tv_nsec;
}

/* Rewritten after every write, so a run that is killed leaves a valid file */
static void wav_header(void)
{
    uint8_t h[44];
    const uint32_t rate = HOST_AX_RATE, byte_rate = HOST_AX_RATE * 4, fmt_size = 16;
    const uint32_t riff = 36 + wav_bytes;
    const uint16_t pcm = 1, channels = 2, align = 4, bits = 16;
    memcpy(h, "RIFF", 4);
    memcpy(h + 4, &riff, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    memcpy(h + 16, &fmt_size, 4);
    memcpy(h + 20, &pcm, 2);
    memcpy(h + 22, &channels, 2);
    memcpy(h + 24, &rate, 4);
    memcpy(h + 28, &byte_rate, 4);
    memcpy(h + 32, &align, 2);
    memcpy(h + 34, &bits, 2);
    memcpy(h + 36, "data", 4);
    memcpy(h + 40, &wav_bytes, 4);
    fseek(wav, 0, SEEK_SET);
    fwrite(h, 1, sizeof(h), wav);
    fseek(wav, 0, SEEK_END);
    fflush(wav);
}

void host_audio_out_open(void)
{
    const char* dump = getenv("TGG_AUDIO_DUMP");
    if (dump != NULL && dump[0] != '\0') {
        wav = fopen(dump, "wb");
        if (wav != NULL) {
            wav_bytes = 0;
            wav_header();
            return;
        }
        fprintf(stderr, "tgg-melee: can't write %s\n", dump);
    }
    if (host_headless()) {
        /* Headless makes no sound unless SDL_AUDIODRIVER asks for a device */
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    }
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        fprintf(stderr, "tgg-melee: no audio: %s\n", SDL_GetError());
        return;
    }
    sdl_audio_init = true;
    const SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, HOST_AX_RATE };
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                       &spec, NULL, NULL);
    if (stream == NULL) {
        fprintf(stderr, "tgg-melee: no audio: %s\n", SDL_GetError());
        return;
    }
    SDL_SetAudioStreamGain(stream, master_volume);
    SDL_ResumeAudioStreamDevice(stream);
}

void host_audio_shutdown(void)
{
    if (wav != NULL) {
        wav_header();
        fclose(wav);
        wav = NULL;
    }
    if (stream != NULL) {
        SDL_DestroyAudioStream(stream);
        stream = NULL;
    }
    if (sdl_audio_init) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        sdl_audio_init = false;
    }
}

bool host_audio_out_is_wav(void)
{
    return wav != NULL;
}

void host_audio_set_volume(float volume)
{
    if (volume < 0.0f) {
        volume = 0.0f;
    } else if (volume > 1.0f) {
        volume = 1.0f;
    }
    master_volume = volume;
    if (stream != NULL) {
        SDL_SetAudioStreamGain(stream, master_volume);
    }
}

float host_audio_volume(void)
{
    return master_volume;
}

static void output_log(uint64_t now, int queued, uint32_t frames, bool dropped)
{
    if (out.log < 0) {
        const char* env = getenv("TGG_AUDIO_LATENCY");
        out.log = env != NULL && env[0] == '1';
        SDL_AudioSpec dev;
        int dev_frames = 0;
        if (out.log && SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream), &dev, &dev_frames)) {
            fprintf(stderr, "audio: %s device at %d Hz, %d-sample buffer (%.1f ms)\n",
                    SDL_GetCurrentAudioDriver(), dev.freq, dev_frames,
                    dev.freq != 0 ? 1000.0 * dev_frames / dev.freq : 0.0);
        }
    }
    if (!out.log) {
        return;
    }
    if (out.t_log == 0) {
        out.t_log = now;
    }
    out.lmin = queued < out.lmin ? queued : out.lmin;
    out.lmax = queued > out.lmax ? queued : out.lmax;
    out.lsum += queued;
    out.n++;
    out.made += frames;
    out.dropped += dropped ? frames : 0;
    if (now - out.t_log >= 1000000000ull) {
        const double ms = 1000.0 / (HOST_AX_RATE * 4);
        fprintf(stderr,
                "audio: queued %.0f ms (least %.0f, most %.0f) plus the device's buffer, "
                "speed %.4f, made %u ms in %.0f ms, dropped %u ms\n",
                out.lsum / out.n * ms, out.lmin * ms, out.lmax * ms, out.ratio,
                out.made * 1000 / HOST_AX_RATE, (now - out.t_log) / 1e6,
                out.dropped * 1000 / HOST_AX_RATE);
        out.t_log = now;
        out.lmin = 1 << 30;
        out.lmax = 0;
        out.lsum = 0;
        out.n = out.made = out.dropped = 0;
    }
}

static void output_put(const int16_t* samples, uint32_t frames)
{
    const uint64_t now = host_audio_now_ns();
    const int queued = SDL_GetAudioStreamQueued(stream);
    if (queued < out.qmin) {
        out.qmin = queued;
    }
    if (out.t_window == 0) {
        out.t_window = now;
    } else if (now - out.t_window >= OUT_WINDOW_NS) {
        const int over = out.qmin - MS_BYTES(OUT_TARGET_MS);
        out.drop = out.qmin > MS_BYTES(OUT_FAR_MS) ? over : 0;
        float ratio = 1.0f + 0.0002f * (float) over / MS_BYTES(1); /* 0.02% a ms */
        ratio = ratio > 1.0f + OUT_MAX_RATIO ? 1.0f + OUT_MAX_RATIO
              : ratio < 1.0f - OUT_MAX_RATIO ? 1.0f - OUT_MAX_RATIO
              : ratio;
        if (ratio != out.ratio && SDL_SetAudioStreamFrequencyRatio(stream, ratio)) {
            out.ratio = ratio;
        }
        out.t_window = now;
        out.qmin = 1 << 30;
    }
    bool drop = queued > MS_BYTES(OUT_DROP_MS);
    if (!drop && out.drop > 0 && queued > MS_BYTES(OUT_TARGET_MS)) {
        drop = true;
        out.drop -= (int) frames * 4;
    }
    output_log(now, queued, frames, drop);
    if (!drop) {
        SDL_PutAudioStreamData(stream, samples, (int) (frames * 4));
    }
}

void host_audio_out_write(const int16_t* samples, uint32_t frames)
{
    int16_t mixed[HOST_AX_FRAME * 2];
    if (frames == HOST_AX_FRAME) {
        memcpy(mixed, samples, sizeof(mixed));
        host_sound_plays_mix(mixed);
        samples = mixed;
    }
    if (wav != NULL) {
        fwrite(samples, 4, frames, wav);
        wav_bytes += frames * 4;
        wav_header();
    } else if (stream != NULL) {
        output_put(samples, frames);
    }
}
