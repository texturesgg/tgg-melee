/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Presentation sound effects (tgg_sound_play): Melee's AXDriver command VM,
 * run outside the game's AX voices so presentation sounds never touch
 * simulation state or rollback. They step and mix into audio_out as frames
 * are heard, never during re-runs.
 */
#include <dolphin/ax.h>
#include <sysdolphin/baselib/axdriver.h>
#include <sysdolphin/baselib/synth.h>

#include <math.h>
#include <string.h>

#include "audio_internal.h"
#include "host_av.h"
#include "host_game.h"

#define PLAYS 16
#define PLAY_FRAMES (10 * HOST_AX_RATE / HOST_AX_FRAME) /* 10 s at most */
#define PLAY_STEPS 64                                   /* commands in one mixer frame at most */

typedef struct {
    bool on;
    bool sleeping; /* the commands are done, the sample plays out */
    const u32* cmd;
    u32 wait; /* mixer frames until the next command */
    u16 loops;
    bool forever;
    int frames;  /* mixer frames left before it's cut */
    u32 pending; /* 1 key on, 4 volume, 8 pan, 0x20 pitch */
    u32 fid;
    u8 vol, pan;
    int pan_by; /* where the view put it, added to the pan */
    s16 cents;
    float volume; /* what the view asked for, 0 to 1 */
    int voices;
    int rate;
    float gain_l, gain_r;
    HostDspVoice d[2];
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
    const float r = p->rate / (float) HOST_AX_RATE * powf(2.0f, p->cents / 1200.0f);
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
        HostDspVoice* d = &p->d[k];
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
        HostDspVoice* d = &p->d[k];
        const float gl = p->voices == 1 || k == 0 ? p->gain_l : 0.0f;
        const float gr = p->voices == 1 || k == 1 ? p->gain_r : 0.0f;
        for (int n = 0; n < HOST_AX_FRAME && d->run && d->ratio != 0; n++) {
            d->frac += d->ratio;
            while (d->frac >= 0x10000 && d->run) {
                d->frac -= 0x10000;
                d->h0 = d->h1;
                d->h1 = host_dsp_next(d);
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

void host_sound_plays_mix(int16_t* out)
{
    float l[HOST_AX_FRAME] = { 0 }, r[HOST_AX_FRAME] = { 0 };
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
    for (int n = 0; n < HOST_AX_FRAME; n++) {
        out[n * 2] = (int16_t) host_audio_clamp16(out[n * 2] + (int32_t) lrintf(l[n]));
        out[n * 2 + 1] = (int16_t) host_audio_clamp16(out[n * 2 + 1] + (int32_t) lrintf(r[n]));
    }
}

int host_audio_play(int sound, float volume, float pan)
{
    const u32* cmd = AXDriverSoundCommands(sound);
    if (!host_audio_ready() || cmd == NULL || !(volume > 0.0f)) {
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
