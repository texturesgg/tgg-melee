/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * AI, AX and AXFX. AX is the GameCube's 64-voice sample mixer: a voice reads
 * DSP-ADPCM (or PCM) samples out of ARAM, resamples them, applies its volume
 * envelope and pans them into the stereo output, 160 samples (5 ms at
 * 32 kHz) per frame. The game drives it through AXVPB parameter blocks and
 * runs its own per-frame callback after each frame.
 *
 * The mixer runs on the game thread, from host_audio_pump(), which
 * host_run_alarms calls where the console would have taken the AX
 * interrupt. That keeps the game's interrupt-masked sections atomic against
 * the callback, and lets the callback see a voice's state (current address,
 * stopped) the way it would after the DSP ran. Frames are produced against
 * the wall clock a little ahead of what has been played and handed to SDL,
 * or to a WAV file when $TGG_AUDIO_DUMP names one (no device is opened then).
 * In a match, the mixer runs at each logic frame's boundary
 * instead, as many frames as the logic frames call for: the game's sound code
 * is then a part of the simulation that a re-run repeats, and a re-run's
 * frames aren't played again. What's handed to SDL is kept in step with the
 * device on the output side only (output_put).
 *
 * Emulated per voice: ADPCM/PCM16/PCM8 decode, loop and end addresses,
 * linear resampling, the volume envelope, the main L/R mix, ITD delays and
 * the two auxiliary buses, which run the game's effects (the standard reverb
 * and the delay; AXFX implements them). Not emulated: surround, the FIR.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <SDL3/SDL.h>

#include "../host.h"
#include <dolphin/os.h>
#include "../platform.h"
#include <dolphin/ai.h>
#include <dolphin/ar.h>
#include <dolphin/ax.h>
#include <dolphin/axfx.h>
#include <dolphin/vi.h>
#include <sysdolphin/baselib/axdriver.h>
#include <sysdolphin/baselib/synth.h>

#define VOICES AX_MAX_VOICES
#define AX_RATE 32000
#define AX_FRAME 160
#define RING_FRAMES 64
#define FORMAT_ADPCM 0
#define FORMAT_PCM16 10

/* What the DSP keeps for a voice between frames */
typedef struct {
    bool run;
    bool loop;
    u16 format;
    u32 cur;
    u32 loop_addr;
    u32 end_addr;
    s16 coef[8][2];
    u16 ps;
    s16 yn1, yn2;
    u16 loop_ps;
    s16 loop_yn1, loop_yn2;
    u32 ratio; /* 16.16 */
    u32 frac;
    s32 h0, h1;
    s32 vol; /* 0x8000 is unity */
    s32 delta;
    float gain_l, gain_r;
    float aux_gain[4]; /* bus A left and right, bus B left and right */
    s16 itd_hist[64];
    u32 itd_pos;
} Dsp;

static AXVPB voices[VOICES];
static Dsp dsp[VOICES];
static bool voice_used[VOICES];
static void (*frame_callback)(void);
static void (*aux_callback[2])(void*, void*);
static void* aux_context[2];

static const u8* aram;
static u32 aram_size;

static bool ax_ready;

/* Output */
static FILE* wav;
static u32 wav_bytes;
static SDL_AudioStream* stream;
static float master_volume = 1.0f;
static s16 ring[RING_FRAMES][AX_FRAME * 2];
static u64 frames_made;
static u64 t0_ns;
static u64 t0_frames;

static u64 now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64) ts.tv_sec * 1000000000ull + (u64) ts.tv_nsec;
}

/* Rewritten after every write, so a run that is killed leaves a valid file */
static void wav_header(void)
{
    u8 h[44];
    const u32 rate = AX_RATE, byte_rate = AX_RATE * 4, fmt_size = 16;
    const u32 riff = 36 + wav_bytes;
    const u16 pcm = 1, channels = 2, align = 4, bits = 16;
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

static void output_open(void)
{
    const char* dump = getenv("TGG_AUDIO_DUMP");
    if (dump != NULL && dump[0] != '\0') {
        wav = fopen(dump, "wb");
        if (wav != NULL) {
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
    const SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, AX_RATE };
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                       &spec, NULL, NULL);
    if (stream == NULL) {
        fprintf(stderr, "tgg-melee: no audio: %s\n", SDL_GetError());
        return;
    }
    SDL_SetAudioStreamGain(stream, master_volume);
    SDL_ResumeAudioStreamDevice(stream);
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

static void plays_mix(s16* out);

/* The mixer and the device run on two clocks. In a match the mixer makes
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
 * code, and so the simulation, never sees it. */
#define OUT_TARGET_MS 12 /* least queued over a window */
#define OUT_FAR_MS 50    /* least queued above this: drop down to the target */
#define OUT_DROP_MS 80   /* queued above this: drop frames as they come */
#define OUT_WINDOW_NS 250000000ull
#define OUT_MAX_RATIO 0.005f
#define MS_BYTES(ms) ((ms) * (AX_RATE * 4 / 1000))

static struct {
    u64 t_window;
    int qmin;
    float ratio;
    int drop; /* bytes to drop, after a window far over */
    /* TGG_AUDIO_LATENCY=1: a line a second of how long sound waits */
    int log;
    u64 t_log;
    int lmin, lmax;
    double lsum;
    u32 n, made, dropped;
} out = { .qmin = 1 << 30, .ratio = 1.0f, .log = -1, .lmin = 1 << 30 };

static void output_log(u64 now, int queued, u32 frames, bool dropped)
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
        const double ms = 1000.0 / (AX_RATE * 4);
        fprintf(stderr,
                "audio: queued %.0f ms (least %.0f, most %.0f) plus the device's buffer, "
                "speed %.4f, made %u ms in %.0f ms, dropped %u ms\n",
                out.lsum / out.n * ms, out.lmin * ms, out.lmax * ms, out.ratio,
                out.made * 1000 / AX_RATE, (now - out.t_log) / 1e6,
                out.dropped * 1000 / AX_RATE);
        out.t_log = now;
        out.lmin = 1 << 30;
        out.lmax = 0;
        out.lsum = 0;
        out.n = out.made = out.dropped = 0;
    }
}

static void output_put(const s16* samples, u32 frames)
{
    const u64 now = now_ns();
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

static void output_write(const s16* samples, u32 frames)
{
    s16 mixed[AX_FRAME * 2];
    if (frames == AX_FRAME) {
        memcpy(mixed, samples, sizeof(mixed));
        plays_mix(mixed);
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

/* Voices */

static inline s32 clamp16(s32 x)
{
    return x > 32767 ? 32767 : x < -32768 ? -32768 : x;
}

static void voice_stop(int i)
{
    dsp[i].run = false;
    voices[i].pb.state = 0;
}

/* Reads a voice's next sample and steps its address, looping or stopping
 * (run cleared) at the end address */
static s32 dsp_next(Dsp* d)
{
    u32 a = d->cur;
    s32 sample = 0;
    if (aram == NULL) {
        d->run = false;
        return 0;
    }
    if (d->format == FORMAT_ADPCM) {
        /* Addresses count nibbles; each 16-nibble frame starts with a
         * header byte */
        if ((a & 15) == 0) {
            if ((a >> 1) < aram_size) {
                d->ps = aram[a >> 1];
            }
            a += 2;
        }
        const u32 byte = a >> 1;
        int n = 0;
        if (byte < aram_size) {
            n = (a & 1) ? aram[byte] & 15 : aram[byte] >> 4;
        }
        if (n >= 8) {
            n -= 16;
        }
        const int scale = 1 << (d->ps & 15);
        const int idx = (d->ps >> 4) & 7;
        const s64 acc = (s64) (s32) ((u32) (n * scale) << 11) + 0x400 +
                        (s64) d->coef[idx][0] * d->yn1 +
                        (s64) d->coef[idx][1] * d->yn2;
        sample = clamp16((s32) (acc >> 11));
        d->yn2 = d->yn1;
        d->yn1 = (s16) sample;
    } else if (d->format == FORMAT_PCM16) {
        const u32 byte = a * 2;
        if (byte + 1 < aram_size) {
            sample = (s16) ((aram[byte] << 8) | aram[byte + 1]);
        }
    } else if (a < aram_size) {
        sample = (s8) aram[a] * 256;
    }
    const bool at_end = a == d->end_addr;
    d->cur = a + 1;
    if (at_end) {
        if (d->loop) {
            d->cur = d->loop_addr;
            d->ps = d->loop_ps;
            d->yn1 = d->loop_yn1;
            d->yn2 = d->loop_yn2;
        } else {
            d->run = false;
        }
    }
    return sample;
}

static s32 voice_next(int i)
{
    const s32 sample = dsp_next(&dsp[i]);
    if (!dsp[i].run) {
        voice_stop(i);
    }
    return sample;
}

static void voice_render(int i, float* out_l, float* out_r,
                         float aux[2][2][AX_FRAME])
{
    Dsp* d = &dsp[i];
    AXPB* pb = &voices[i].pb;
    const float target_l = pb->mix.vL / 32768.0f;
    const float target_r = pb->mix.vR / 32768.0f;
    const float step_l = (target_l - d->gain_l) / AX_FRAME;
    const float step_r = (target_r - d->gain_r) / AX_FRAME;
    float gl = d->gain_l, gr = d->gain_r;
    const float aux_target[4] = { pb->mix.vAuxAL / 32768.0f,
                                  pb->mix.vAuxAR / 32768.0f,
                                  pb->mix.vAuxBL / 32768.0f,
                                  pb->mix.vAuxBR / 32768.0f };
    float aux_step[4], ga[4];
    for (int k = 0; k < 4; k++) {
        aux_step[k] = (aux_target[k] - d->aux_gain[k]) / AX_FRAME;
        ga[k] = d->aux_gain[k];
    }

    /* The interaural delays move one sample a frame towards their targets */
    if (pb->itd.flag != 0) {
        if (pb->itd.shiftL < pb->itd.targetShiftL) pb->itd.shiftL++;
        else if (pb->itd.shiftL > pb->itd.targetShiftL) pb->itd.shiftL--;
        if (pb->itd.shiftR < pb->itd.targetShiftR) pb->itd.shiftR++;
        else if (pb->itd.shiftR > pb->itd.targetShiftR) pb->itd.shiftR--;
    }
    const u32 sh_l = pb->itd.flag ? pb->itd.shiftL & 31 : 0;
    const u32 sh_r = pb->itd.flag ? pb->itd.shiftR & 31 : 0;

    for (int n = 0; n < AX_FRAME; n++) {
        float s = 0.0f;
        if (d->run && d->ratio != 0) {
            d->frac += d->ratio;
            while (d->frac >= 0x10000 && d->run) {
                d->frac -= 0x10000;
                d->h0 = d->h1;
                d->h1 = voice_next(i);
            }
            s = d->h0 + (d->h1 - d->h0) * (d->frac / 65536.0f);
        }
        d->itd_hist[d->itd_pos & 63] = (s16) clamp16((s32) s);
        const float sl = d->itd_hist[(d->itd_pos - sh_l) & 63];
        const float sr = d->itd_hist[(d->itd_pos - sh_r) & 63];
        d->itd_pos++;
        const float v = d->vol / 32768.0f;
        gl += step_l;
        gr += step_r;
        out_l[n] += sl * v * gl;
        out_r[n] += sr * v * gr;
        for (int k = 0; k < 4; k++) {
            ga[k] += aux_step[k];
        }
        aux[0][0][n] += sl * v * ga[0];
        aux[0][1][n] += sr * v * ga[1];
        aux[1][0][n] += sl * v * ga[2];
        aux[1][1][n] += sr * v * ga[3];
        d->vol += d->delta;
        if (d->vol < 0) d->vol = 0;
        if (d->vol > 0xFFFF) d->vol = 0xFFFF;
    }
    d->gain_l = target_l;
    d->gain_r = target_r;
    memcpy(d->aux_gain, aux_target, sizeof(aux_target));

    /* What the DSP writes back to the parameter block */
    pb->addr.currentAddressHi = d->cur >> 16;
    pb->addr.currentAddressLo = d->cur & 0xFFFF;
    pb->src.currentAddressFrac = (u16) d->frac;
    pb->ve.currentVolume = (u16) d->vol;
    pb->adpcm.pred_scale = d->ps;
    pb->adpcm.yn1 = (u16) d->yn1;
    pb->adpcm.yn2 = (u16) d->yn2;
}

/* Mixes one frame into the ring, then runs the game's callback */
static void ax_frame(void)
{
    float l[AX_FRAME] = { 0 }, r[AX_FRAME] = { 0 };
    float aux[2][2][AX_FRAME] = { 0 };
    for (int i = 0; i < VOICES; i++) {
        if (voice_used[i] && dsp[i].run) {
            voice_render(i, l, r, aux);
        }
    }
    /* Each effect turns what was sent to its bus into what the bus adds to
     * the output; a bus with no effect is dropped */
    for (int bus = 0; bus < 2; bus++) {
        if (aux_callback[bus] == NULL) {
            continue;
        }
        long buf[3][AX_FRAME] = { { 0 } };
        for (int n = 0; n < AX_FRAME; n++) {
            buf[0][n] = lrintf(aux[bus][0][n]);
            buf[1][n] = lrintf(aux[bus][1][n]);
        }
        struct AXFX_BUFFERUPDATE update = { buf[0], buf[1], buf[2] };
        aux_callback[bus](&update, aux_context[bus]);
        for (int n = 0; n < AX_FRAME; n++) {
            l[n] += (float) buf[0][n];
            r[n] += (float) buf[1][n];
        }
    }
    s16* out = ring[frames_made % RING_FRAMES];
    for (int n = 0; n < AX_FRAME; n++) {
        out[n * 2] = (s16) clamp16((s32) lrintf(l[n]));
        out[n * 2 + 1] = (s16) clamp16((s32) lrintf(r[n]));
    }
    frames_made++;
    if (frame_callback != NULL) {
        frame_callback();
    }
}

void host_audio_each_state(void (*fn)(uint8_t* state, size_t size, void* user),
                           void* user)
{
    fn((uint8_t*) voices, sizeof(voices), user);
    fn((uint8_t*) dsp, sizeof(dsp), user);
    fn((uint8_t*) voice_used, sizeof(voice_used), user);
    fn((uint8_t*) &frames_made, sizeof(frames_made), user);
}

/* In a match the mixer follows the logic frames instead of the wall
 * clock (host_audio_sim_pump), from this frame count on */
static bool sim_paced;
static u64 sim_start;

void host_audio_sim(bool on)
{
    if (on && !sim_paced) {
        sim_paced = true;
        sim_start = frames_made;
    } else if (!on && sim_paced) {
        sim_paced = false;
        t0_ns = now_ns();
        t0_frames = frames_made > 8 ? frames_made - 8 : 0;
    }
}

void host_audio_sim_pump(int frame, bool output)
{
    if (!ax_ready || !sim_paced) {
        return;
    }
    /* A logic frame is a field, 16.68335 ms; a mixer frame is 5 ms */
    const u64 target = sim_start + (u64) frame * 16683350ull / 5000000ull;
    BOOL intr = OSDisableInterrupts();
    while (frames_made < target) {
        ax_frame();
        if (output) {
            output_write(ring[(frames_made - 1) % RING_FRAMES], AX_FRAME);
        }
    }
    OSRestoreInterrupts(intr);
}

/* Runs the frames due since the last call. Called with interrupts masked on
 * the game thread. */
void host_audio_pump(void)
{
    static bool busy;
    if (!ax_ready || busy || sim_paced) {
        return;
    }
    busy = true;
    const u64 lead = 8; /* frames kept ahead of the wall clock */
    const u64 limit = wav != NULL ? 400 : 48;
    u64 target;
    if (host_clock_virtual()) {
        /* TGG_SYNC_DISC: the game's clock follows the retraces, and so does
         * the mixer, so the sound code runs in the same places on every run.
         * A retrace is a field, 16.68335 ms; a mixer frame is 5 ms */
        target = (u64) VIGetRetraceCount() * 16683350ull / 5000000ull + lead;
        if (target <= frames_made) {
            busy = false;
            return;
        }
    } else {
        const u64 now = now_ns();
        target = t0_frames + (now > t0_ns ? (now - t0_ns) / 5000000ull : 0) + lead;
        if (target > frames_made + limit) {
            /* Fell behind (a stall, or a slow frame): drop the gap */
            t0_ns = now;
            t0_frames = frames_made + limit - lead;
            target = frames_made + limit;
        }
    }
    while (frames_made < target) {
        const u64 first = frames_made;
        while (frames_made < target && frames_made - first < RING_FRAMES) {
            ax_frame();
        }
        for (u64 k = first; k < frames_made; k++) {
            output_write(ring[k % RING_FRAMES], AX_FRAME);
        }
    }
    busy = false;
}

/* Sounds a view plays (tgg_sound_play): the game's sound effects, run the
 * way the game's sound driver runs them (axdriver.c) and mixed into what's
 * heard, but kept out of the AX voices, so out of the simulation. They
 * start and step as frames are heard, never in a re-run. */

#define PLAYS 16
#define PLAY_FRAMES (10 * AX_RATE / AX_FRAME) /* 10 s at most */
#define PLAY_STEPS 64 /* commands in one mixer frame at most */

typedef struct {
    bool on;
    bool sleeping;    /* the commands are done, the sample plays out */
    const u32* cmd;
    u32 wait;         /* mixer frames until the next command */
    u16 loops;
    bool forever;
    int frames;       /* mixer frames left before it's cut */
    u32 pending;      /* 1 key on, 4 volume, 8 pan, 0x20 pitch */
    u32 fid;
    u8 vol, pan;
    int pan_by;       /* where the view put it, added to the pan */
    s16 cents;
    float volume;     /* what the view asked for, 0 to 1 */
    int voices;
    int rate;
    float gain_l, gain_r;
    Dsp d[2];
} Play;

static Play plays[PLAYS];

void host_audio_plays_stop(void)
{
    memset(plays, 0, sizeof(plays));
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void play_ratio(Play* p)
{
    const float r = p->rate / (float) AX_RATE * powf(2.0f, p->cents / 1200.0f);
    for (int k = 0; k < p->voices; k++) {
        p->d[k].ratio = (u32) (r * 65536.0f);
    }
}

static void play_gains(Play* p)
{
    const float g = p->vol / 255.0f * p->volume * HSD_SynthSFXVolume();
    const int pan = clampi(p->pan + p->pan_by, 0, 0xFF);
    p->gain_l = g * sqrtf((255 - pan) / 255.0f);
    p->gain_r = g * sqrtf(pan / 255.0f);
}

static void play_key_on(Play* p)
{
    AXPBADDR addr[2];
    AXPBADPCM adpcm[2];
    AXPBADPCMLOOP loop[2];
    memset(p->d, 0, sizeof(p->d));
    p->voices = HSD_SynthSFXSample((int) p->fid, &p->rate, addr, adpcm, loop);
    for (int k = 0; k < p->voices; k++) {
        Dsp* d = &p->d[k];
        d->run = true;
        d->loop = addr[k].loopFlag != 0;
        d->format = addr[k].format;
        d->loop_addr = (u32) addr[k].loopAddressHi << 16 | addr[k].loopAddressLo;
        d->end_addr = (u32) addr[k].endAddressHi << 16 | addr[k].endAddressLo;
        d->cur = (u32) addr[k].currentAddressHi << 16 | addr[k].currentAddressLo;
        for (int c = 0; c < 8; c++) {
            d->coef[c][0] = (s16) adpcm[k].a[c][0];
            d->coef[c][1] = (s16) adpcm[k].a[c][1];
        }
        d->ps = adpcm[k].pred_scale;
        d->yn1 = (s16) adpcm[k].yn1;
        d->yn2 = (s16) adpcm[k].yn2;
        d->loop_ps = loop[k].loop_pred_scale;
        d->loop_yn1 = (s16) loop[k].loop_yn1;
        d->loop_yn2 = (s16) loop[k].loop_yn2;
    }
    play_ratio(p);
}

/* What AXDriverExec does with the changes waiting */
static void play_exec(Play* p)
{
    if (p->pending & 1) {
        play_key_on(p);
    }
    if (p->pending & 0x20) {
        play_ratio(p);
    }
    play_gains(p);
    p->pending = 0;
}

static u32 play_wait(u32 type, u32 word)
{
    switch (type) {
    case 0:
        return word & 0xFFFFFF;
    case 6: case 7: case 8: case 9: case 10: case 11:
    case 16: case 17: case 18: case 19:
        return word >> 8 & 0xFFFF;
    case 12: case 13:
        return word >> 16 & 0xFF;
    default:
        return 0;
    }
}

/* What AXDriverInterp does in one mixer frame */
static void play_step(Play* p)
{
    if (p->sleeping) {
        return;
    }
    if (p->wait > 0) {
        p->wait--;
        if (p->wait > 0) {
            return;
        }
    }
    for (int steps = 0; steps < PLAY_STEPS; steps++) {
        const u32 word = *p->cmd;
        const u32 type = word >> 24;
        const u32 wait = play_wait(type, word);
        if (wait != 0) {
            play_exec(p);
        }
        switch (type) {
        case 1:
            p->pending |= 1;
            p->fid = word & 0xFFFFFF;
            break;
        case 2:
            p->loops = (u16) word;
            p->forever = p->loops == 0;
            break;
        case 3:
            if (p->forever || p->loops != 0) {
                p->cmd -= word & 0xFFFFFF;
                p->loops--;
            }
            break;
        case 6:
            p->pending |= 4;
            p->vol = (u8) word;
            break;
        case 7:
            p->pending |= 4;
            p->vol = (u8) clampi(p->vol + (s8) (u8) word, 0, 0xFF);
            break;
        case 8:
            p->pending |= 8;
            p->pan = (u8) word;
            break;
        case 9:
            p->pending |= 8;
            p->pan = (u8) clampi(p->pan + (s8) (u8) word, 0, 0xFF);
            break;
        case 12:
            p->pending |= 0x20;
            p->cents = (s16) (u16) word;
            break;
        case 13:
            p->pending |= 0x20;
            p->cents =
                (s16) clampi(p->cents + (s16) (u16) word, -0x2A30, 0x960);
            break;
        case 14:
            play_exec(p);
            p->sleeping = true;
            return;
        case 15:
            p->on = false;
            return;
        }
        p->cmd++;
        if (wait != 0) {
            p->wait = wait;
            return;
        }
    }
    p->on = false; /* a stream that never waits */
}

static void play_render(Play* p, float* l, float* r)
{
    bool any = false;
    for (int k = 0; k < p->voices; k++) {
        Dsp* d = &p->d[k];
        const float gl = p->voices == 1 || k == 0 ? p->gain_l : 0.0f;
        const float gr = p->voices == 1 || k == 1 ? p->gain_r : 0.0f;
        for (int n = 0; n < AX_FRAME && d->run && d->ratio != 0; n++) {
            d->frac += d->ratio;
            while (d->frac >= 0x10000 && d->run) {
                d->frac -= 0x10000;
                d->h0 = d->h1;
                d->h1 = dsp_next(d);
            }
            const float s = d->h0 + (d->h1 - d->h0) * (d->frac / 65536.0f);
            l[n] += s * gl;
            r[n] += s * gr;
        }
        any |= d->run;
    }
    if (p->sleeping && !any) {
        p->on = false;
    }
}

static void plays_mix(s16* out)
{
    float l[AX_FRAME] = { 0 }, r[AX_FRAME] = { 0 };
    bool any = false;
    for (int i = 0; i < PLAYS; i++) {
        Play* p = &plays[i];
        if (!p->on) {
            continue;
        }
        play_step(p);
        if (p->on && --p->frames <= 0) {
            p->on = false;
        }
        if (p->on) {
            play_render(p, l, r);
            any = true;
        }
    }
    if (!any) {
        return;
    }
    for (int n = 0; n < AX_FRAME; n++) {
        out[n * 2] = (s16) clamp16(out[n * 2] + (s32) lrintf(l[n]));
        out[n * 2 + 1] = (s16) clamp16(out[n * 2 + 1] + (s32) lrintf(r[n]));
    }
}

int host_audio_play(int sound, float volume, float pan)
{
    const u32* cmd = AXDriverSoundCommands(sound);
    if (!ax_ready || cmd == NULL || !(volume > 0.0f)) {
        return -1;
    }
    /* The oldest goes when all are taken */
    int pick = 0;
    for (int i = 0; i < PLAYS; i++) {
        if (!plays[i].on) {
            pick = i;
            break;
        }
        if (plays[i].frames < plays[pick].frames) {
            pick = i;
        }
    }
    Play* p = &plays[pick];
    memset(p, 0, sizeof(*p));
    p->on = true;
    p->cmd = cmd;
    p->frames = PLAY_FRAMES;
    p->vol = 0xFF;
    p->volume = volume > 1.0f ? 1.0f : volume;
    pan = !(pan >= -1.0f) ? -1.0f : pan > 1.0f ? 1.0f : pan;
    p->pan = 0x80;
    p->pan_by = (int) lrintf(pan * 128.0f);
    return 0;
}

/* AI */

void AIInit(u8* stack)
{
    (void) stack;
}

void AISetDSPSampleRate(u32 rate)
{
    (void) rate;
}

void AISetStreamVolLeft(u8 vol)
{
    (void) vol;
}

void AISetStreamVolRight(u8 vol)
{
    (void) vol;
}

/* AX */

void AXInit(void)
{
    if (ax_ready) {
        return;
    }
    aram = ARGetStorageAddress();
    aram_size = ARGetSize();
    output_open();
    t0_ns = now_ns();
    t0_frames = frames_made;
    ax_ready = true;
}

void AXRegisterCallback(void (*callback)())
{
    frame_callback = callback;
}

void AXRegisterAuxACallback(void (*callback)(void*, void*), void* context)
{
    aux_callback[0] = callback;
    aux_context[0] = context;
}

void AXRegisterAuxBCallback(void (*callback)(void*, void*), void* context)
{
    aux_callback[1] = callback;
    aux_context[1] = context;
}

static void voice_reset(int i)
{
    memset(&dsp[i], 0, sizeof(dsp[i]));
    memset(&voices[i], 0, sizeof(voices[i]));
    voices[i].index = i;
}

AXVPB* AXAcquireVoice(u32 priority, void (*callback)(void*), u32 userContext)
{
    int pick = -1;
    for (int i = 0; i < VOICES; i++) {
        if (!voice_used[i]) {
            pick = i;
            break;
        }
    }
    if (pick < 0) {
        /* Drop the lowest-priority voice if it ranks below the request
         * (priority 0 is never dropped). Its owner hears of it before the
         * voice is handed on. */
        for (int i = 0; i < VOICES; i++) {
            if (voices[i].priority > 0 &&
                (pick < 0 || voices[i].priority < voices[pick].priority))
            {
                pick = i;
            }
        }
        if (pick < 0 || (u32) voices[pick].priority >= priority) {
            return NULL;
        }
        voice_stop(pick);
        if (voices[pick].callback != NULL) {
            voices[pick].callback(&voices[pick]);
        }
    }
    voice_reset(pick);
    voice_used[pick] = true;
    voices[pick].priority = (int) priority;
    voices[pick].callback = callback;
    voices[pick].userContext = userContext;
    return &voices[pick];
}

void AXFreeVoice(AXVPB* p)
{
    if (p != NULL && p >= voices && p < voices + VOICES) {
        const int i = (int) (p - voices);
        voice_stop(i);
        voice_used[i] = false;
    }
}

void AXSetVoicePriority(AXVPB* p, u32 priority)
{
    p->priority = (int) priority;
}

void AXSetVoiceState(AXVPB* p, u16 state)
{
    p->pb.state = state;
    dsp[p - voices].run = state != 0;
}

void AXSetVoiceAddr(AXVPB* p, AXPBADDR* addr)
{
    Dsp* d = &dsp[p - voices];
    p->pb.addr = *addr;
    d->loop = addr->loopFlag != 0;
    d->format = addr->format;
    d->loop_addr = (u32) addr->loopAddressHi << 16 | addr->loopAddressLo;
    d->end_addr = (u32) addr->endAddressHi << 16 | addr->endAddressLo;
    d->cur = (u32) addr->currentAddressHi << 16 | addr->currentAddressLo;
    d->frac = 0;
    d->h0 = d->h1 = 0;
}

void AXSetVoiceCurrentAddr(AXVPB* p, u32 addr)
{
    p->pb.addr.currentAddressHi = addr >> 16;
    p->pb.addr.currentAddressLo = addr & 0xFFFF;
    dsp[p - voices].cur = addr;
}

void AXSetVoiceEndAddr(AXVPB* p, u32 addr)
{
    p->pb.addr.endAddressHi = addr >> 16;
    p->pb.addr.endAddressLo = addr & 0xFFFF;
    dsp[p - voices].end_addr = addr;
}

void AXSetVoiceLoopAddr(AXVPB* p, u32 addr)
{
    p->pb.addr.loopAddressHi = addr >> 16;
    p->pb.addr.loopAddressLo = addr & 0xFFFF;
    dsp[p - voices].loop_addr = addr;
}

void AXSetVoiceLoop(AXVPB* p, u16 loop)
{
    p->pb.addr.loopFlag = loop;
    dsp[p - voices].loop = loop != 0;
}

void AXSetVoiceAdpcm(AXVPB* p, AXPBADPCM* adpcm)
{
    Dsp* d = &dsp[p - voices];
    p->pb.adpcm = *adpcm;
    for (int k = 0; k < 8; k++) {
        d->coef[k][0] = (s16) adpcm->a[k][0];
        d->coef[k][1] = (s16) adpcm->a[k][1];
    }
    d->ps = adpcm->pred_scale;
    d->yn1 = (s16) adpcm->yn1;
    d->yn2 = (s16) adpcm->yn2;
}

void AXSetVoiceAdpcmLoop(AXVPB* p, AXPBADPCMLOOP* adpcmloop)
{
    Dsp* d = &dsp[p - voices];
    p->pb.adpcmLoop = *adpcmloop;
    d->loop_ps = adpcmloop->loop_pred_scale;
    d->loop_yn1 = (s16) adpcmloop->loop_yn1;
    d->loop_yn2 = (s16) adpcmloop->loop_yn2;
}

void AXSetVoiceMix(AXVPB* p, AXPBMIX* mix)
{
    p->pb.mix = *mix;
}

void AXSetVoiceSrc(AXVPB* p, AXPBSRC* src)
{
    Dsp* d = &dsp[p - voices];
    p->pb.src = *src;
    d->ratio = (u32) src->ratioHi << 16 | src->ratioLo;
    d->frac = src->currentAddressFrac;
}

void AXSetVoiceSrcRatio(AXVPB* p, float ratio)
{
    const u32 r = ratio <= 0.0f ? 0 : (u32) (ratio * 65536.0f);
    p->pb.src.ratioHi = r >> 16;
    p->pb.src.ratioLo = r & 0xFFFF;
    dsp[p - voices].ratio = r;
}

void AXSetVoiceVe(AXVPB* p, AXPBVE* ve)
{
    Dsp* d = &dsp[p - voices];
    p->pb.ve = *ve;
    d->vol = ve->currentVolume;
    d->delta = ve->currentDelta;
}

void AXSetVoiceVeDelta(AXVPB* p, s16 delta)
{
    p->pb.ve.currentDelta = delta;
    dsp[p - voices].delta = delta;
}

void AXSetVoiceItdOn(AXVPB* p)
{
    p->pb.itd.flag = 1;
}

void AXSetVoiceItdTarget(AXVPB* p, u16 lShift, u16 rShift)
{
    p->pb.itd.targetShiftL = lShift;
    p->pb.itd.targetShiftR = rShift;
}

/* AXFX: the effects the game puts on the auxiliary buses. The chorus and the
 * high-quality reverb aren't used. */

void AXFXSetHooks(void* (*alloc_hook)(size_t), void (*free_hook)(void*))
{
    (void) alloc_hook;
    (void) free_hook;
}

int AXFXChorusInit(struct AXFX_CHORUS* c)
{
    (void) c;
    return 1;
}

int AXFXChorusShutdown(struct AXFX_CHORUS* c)
{
    (void) c;
    return 1;
}

void AXFXChorusCallback(struct AXFX_BUFFERUPDATE* update,
                        struct AXFX_CHORUS* c)
{
    (void) update;
    (void) c;
}

/* The delay: a feedback delay line per bus channel, its length in
 * milliseconds. feedback and output are percentages. */

int AXFXDelayInit(struct AXFX_DELAY* delay)
{
    long** line[3] = { &delay->left, &delay->right, &delay->sur };
    for (int i = 0; i < 3; i++) {
        delay->currentSize[i] = delay->delay[i] * (AX_RATE / 1000);
        delay->currentPos[i] = 0;
        delay->currentFeedback[i] = delay->feedback[i];
        delay->currentOutput[i] = delay->output[i];
        *line[i] = calloc(delay->currentSize[i] + 1, sizeof(long));
    }
    return 1;
}

int AXFXDelayShutdown(struct AXFX_DELAY* delay)
{
    long** line[3] = { &delay->left, &delay->right, &delay->sur };
    for (int i = 0; i < 3; i++) {
        free(*line[i]);
        *line[i] = NULL;
    }
    return 1;
}

void AXFXDelayCallback(struct AXFX_BUFFERUPDATE* update,
                       struct AXFX_DELAY* delay)
{
    long* in[3] = { update->left, update->right, update->surround };
    long* line[3] = { delay->left, delay->right, delay->sur };
    for (int c = 0; c < 3; c++) {
        if (line[c] == NULL || delay->currentSize[c] == 0) {
            continue;
        }
        const float feedback = delay->currentFeedback[c] / 100.0f;
        const float output = delay->currentOutput[c] / 100.0f;
        for (int n = 0; n < AX_FRAME; n++) {
            u32* pos = &delay->currentPos[c];
            const long delayed = line[c][*pos];
            line[c][*pos] = in[c][n] + (long) (delayed * feedback);
            in[c][n] = (long) (delayed * output);
            *pos = (*pos + 1) % delay->currentSize[c];
        }
    }
}

int AXFXReverbHiInit(struct AXFX_REVERBHI* rev)
{
    (void) rev;
    return 1;
}

int AXFXReverbHiShutdown(struct AXFX_REVERBHI* rev)
{
    (void) rev;
    return 1;
}

void AXFXReverbHiCallback(struct AXFX_BUFFERUPDATE* update,
                          struct AXFX_REVERBHI* rev)
{
    (void) update;
    (void) rev;
}

/* The standard reverb: per bus channel, a pre-delay, two parallel comb
 * filters, a low-pass for damping and two all-pass filters. The comb gains
 * set the decay time. The line lengths are the ones the game budgets heap for
 * (HSD_AudioGetAuxHeapSize); the structure's own delay lines are used for
 * the state, indexed channel * 2 + filter. */

static const int comb_length[2] = { 0x6FD, 0x7CF };
static const int allpass_length[2] = { 0x1B1, 0x95 };

static bool line_init(struct AXFX_REVSTD_DELAYLINE* line, int length)
{
    line->length = length;
    line->inPoint = 0;
    line->outPoint = 0;
    line->inputs = calloc((size_t) length, sizeof(float));
    line->lastOutput = 0.0f;
    return line->inputs != NULL;
}

static void line_free(struct AXFX_REVSTD_DELAYLINE* line)
{
    free(line->inputs);
    line->inputs = NULL;
}

int AXFXReverbStdShutdown(struct AXFX_REVERBSTD* rev);

int AXFXReverbStdInit(struct AXFX_REVERBSTD* rev)
{
    if (rev == NULL || !isfinite(rev->time) || !(rev->time > 0.0f) ||
        !isfinite(rev->preDelay) || rev->preDelay < 0.0f || rev->preDelay > 10.0f)
    {
        return 0;
    }
    struct AXFX_REVSTD_WORK* rv = &rev->rv;
    memset(rv, 0, sizeof(*rv));
    const long pre = (long) (rev->preDelay * AX_RATE);
    for (int c = 0; c < 3; c++) {
        for (int i = 0; i < 2; i++) {
            if (!line_init(&rv->C[c * 2 + i], comb_length[i]) ||
                !line_init(&rv->AP[c * 2 + i], allpass_length[i]))
            {
                AXFXReverbStdShutdown(rev);
                return 0;
            }
            rv->combCoef[c * 2 + i] = powf(
                10.0f, -3.0f * comb_length[i] / (AX_RATE * rev->time));
        }
        rv->lpLastout[c] = 0.0f;
        rv->preDelayLine[c] = calloc((size_t) (pre > 0 ? pre : 1), sizeof(float));
        if (rv->preDelayLine[c] == NULL) {
            AXFXReverbStdShutdown(rev);
            return 0;
        }
        rv->preDelayPtr[c] = rv->preDelayLine[c];
    }
    rv->preDelayTime = pre;
    rv->allPassCoeff = rev->coloration;
    rv->damping = 1.0f - rev->damping;
    rv->level = rev->mix;
    return 1;
}

int AXFXReverbStdShutdown(struct AXFX_REVERBSTD* rev)
{
    if (rev == NULL) {
        return 0;
    }
    struct AXFX_REVSTD_WORK* rv = &rev->rv;
    for (int c = 0; c < 3; c++) {
        for (int i = 0; i < 2; i++) {
            line_free(&rv->C[c * 2 + i]);
            line_free(&rv->AP[c * 2 + i]);
        }
        free(rv->preDelayLine[c]);
        rv->preDelayLine[c] = NULL;
        rv->preDelayPtr[c] = NULL;
    }
    return 1;
}

void AXFXReverbStdCallback(struct AXFX_BUFFERUPDATE* update,
                           struct AXFX_REVERBSTD* rev)
{
    if (update == NULL || rev == NULL || rev->tempDisableFX) {
        return;
    }
    struct AXFX_REVSTD_WORK* rv = &rev->rv;
    long* bus[3] = { update->left, update->right, update->surround };
    for (int c = 0; c < 3; c++) {
        if (rv->C[c * 2].inputs == NULL || rv->C[c * 2 + 1].inputs == NULL ||
            rv->AP[c * 2].inputs == NULL || rv->AP[c * 2 + 1].inputs == NULL ||
            (rv->preDelayTime > 0 && rv->preDelayLine[c] == NULL))
        {
            continue;
        }
        for (int n = 0; n < AX_FRAME; n++) {
            const float dry = (float) bus[c][n];
            float x = dry;
            if (rv->preDelayTime > 0) {
                float* p = rv->preDelayPtr[c];
                const float delayed = *p;
                *p = x;
                if (++p >= rv->preDelayLine[c] + rv->preDelayTime) {
                    p = rv->preDelayLine[c];
                }
                rv->preDelayPtr[c] = p;
                x = delayed;
            }
            float sum = 0.0f;
            for (int i = 0; i < 2; i++) {
                struct AXFX_REVSTD_DELAYLINE* line = &rv->C[c * 2 + i];
                const float out = line->inputs[line->inPoint];
                line->inputs[line->inPoint] = x + out * rv->combCoef[c * 2 + i];
                line->inPoint = (line->inPoint + 1) % line->length;
                sum += out;
            }
            rv->lpLastout[c] =
                rv->lpLastout[c] * (1.0f - rv->damping) + sum * rv->damping;
            float y = rv->lpLastout[c] * 0.5f;
            for (int i = 0; i < 2; i++) {
                struct AXFX_REVSTD_DELAYLINE* line = &rv->AP[c * 2 + i];
                const float out = line->inputs[line->inPoint];
                const float w = y + out * rv->allPassCoeff;
                line->inputs[line->inPoint] = w;
                line->inPoint = (line->inPoint + 1) % line->length;
                y = out - w * rv->allPassCoeff;
            }
            bus[c][n] = (long) (dry * (1.0f - rv->level) + y * rv->level);
        }
    }
}
