/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * AI, AX and AXFX: silent for now. Voices are handed out from a pool and
 * every setting is accepted and dropped; no audio frame callback ever runs,
 * so the synth never advances. A mixer replaces this.
 */
#include <string.h>

#include <dolphin/ai.h>
#include <dolphin/ax.h>
#include <dolphin/axfx.h>

#define VOICES 64

static AXVPB voices[VOICES];
static bool voice_used[VOICES];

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

void AXInit(void) {}

void AXRegisterCallback(void (*callback)())
{
    (void) callback;
}

void AXRegisterAuxACallback(void (*callback)(void*, void*), void* context)
{
    (void) callback;
    (void) context;
}

void AXRegisterAuxBCallback(void (*callback)(void*, void*), void* context)
{
    (void) callback;
    (void) context;
}

AXVPB* AXAcquireVoice(u32 priority, void (*callback)(void*), u32 userContext)
{
    for (u32 i = 0; i < VOICES; i++) {
        if (!voice_used[i]) {
            voice_used[i] = true;
            memset(&voices[i], 0, sizeof(voices[i]));
            voices[i].index = i;
            voices[i].priority = (int) priority;
            voices[i].callback = callback;
            voices[i].userContext = userContext;
            return &voices[i];
        }
    }
    return NULL;
}

void AXFreeVoice(AXVPB* p)
{
    if (p != NULL && p >= voices && p < voices + VOICES) {
        voice_used[p - voices] = false;
    }
}

void AXSetVoicePriority(AXVPB* p, u32 priority)
{
    p->priority = (int) priority;
}

void AXSetVoiceState(AXVPB* p, u16 state)
{
    (void) p;
    (void) state;
}

void AXSetVoiceAddr(AXVPB* p, AXPBADDR* addr)
{
    (void) p;
    (void) addr;
}

void AXSetVoiceCurrentAddr(AXVPB* p, u32 addr)
{
    (void) p;
    (void) addr;
}

void AXSetVoiceEndAddr(AXVPB* p, u32 addr)
{
    (void) p;
    (void) addr;
}

void AXSetVoiceLoopAddr(AXVPB* p, u32 addr)
{
    (void) p;
    (void) addr;
}

void AXSetVoiceLoop(AXVPB* p, u16 loop)
{
    (void) p;
    (void) loop;
}

void AXSetVoiceAdpcm(AXVPB* p, AXPBADPCM* adpcm)
{
    (void) p;
    (void) adpcm;
}

void AXSetVoiceAdpcmLoop(AXVPB* p, AXPBADPCMLOOP* adpcmloop)
{
    (void) p;
    (void) adpcmloop;
}

void AXSetVoiceMix(AXVPB* p, AXPBMIX* mix)
{
    (void) p;
    (void) mix;
}

void AXSetVoiceSrc(AXVPB* p, AXPBSRC* src)
{
    (void) p;
    (void) src;
}

void AXSetVoiceSrcRatio(AXVPB* p, float ratio)
{
    (void) p;
    (void) ratio;
}

void AXSetVoiceVe(AXVPB* p, AXPBVE* ve)
{
    (void) p;
    (void) ve;
}

void AXSetVoiceVeDelta(AXVPB* p, s16 delta)
{
    (void) p;
    (void) delta;
}

void AXSetVoiceItdOn(AXVPB* p)
{
    (void) p;
}

void AXSetVoiceItdTarget(AXVPB* p, u16 lShift, u16 rShift)
{
    (void) p;
    (void) lShift;
    (void) rShift;
}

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

int AXFXDelayInit(struct AXFX_DELAY* delay)
{
    (void) delay;
    return 1;
}

int AXFXDelayShutdown(struct AXFX_DELAY* delay)
{
    (void) delay;
    return 1;
}

void AXFXDelayCallback(struct AXFX_BUFFERUPDATE* update,
                       struct AXFX_DELAY* delay)
{
    (void) update;
    (void) delay;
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

int AXFXReverbStdInit(struct AXFX_REVERBSTD* rev)
{
    (void) rev;
    return 1;
}

int AXFXReverbStdShutdown(struct AXFX_REVERBSTD* rev)
{
    (void) rev;
    return 1;
}

void AXFXReverbStdCallback(struct AXFX_BUFFERUPDATE* update,
                           struct AXFX_REVERBSTD* rev)
{
    (void) update;
    (void) rev;
}
