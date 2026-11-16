#include "synth.h"

#include <math.h> // IWYU pragma: keep
#include <placeholder.h>
#include <string.h>

#include "debug.h"
#include "devcom.h"
#include <dolphin/ai.h>
#include <dolphin/ar.h>
#include <dolphin/ax.h>
#include <dolphin/os.h>

OSHeapHandle HSD_Synth_804D6018 = -1; // audio heap

#ifdef TARGET_PC
#include <stddef.h>
#include <unistd.h>

#define PC_ALIGN32 __attribute__((aligned(32)))

static inline u32 be32(const void* p)
{
    u32 v;
    memcpy(&v, p, sizeof(v));
    return __builtin_bswap32(v);
}

// The banks and streams are big-endian on the disc. The synth reads them
// into native structures, swapping each 16-bit field of an AX block on its
// own: a 32-bit address in one is a Hi/Lo pair of them.
static void swap16s(void* dst, const void* src, int count)
{
    int i;
    for (i = 0; i < count; i++) {
        u16 v;
        memcpy(&v, (const u8*) src + i * 2, sizeof(v));
        v = __builtin_bswap16(v);
        memcpy((u8*) dst + i * 2, &v, sizeof(v));
    }
}

static inline u32 voice_addr(AXVPB* voice)
{
    return (u32) voice->pb.addr.currentAddressHi << 16 |
           voice->pb.addr.currentAddressLo;
}

/// The voice blocks of one SFX, as a bank file lays them out.
struct SfxVoice {
    AXPBADDR addr;
    AXPBADPCM adpcm;
    AXPBADPCMLOOP loop;
};

/// One SFX: the voices to start (one, or two for stereo) and their pitch.
struct foo {
    struct foo* next; // hash chain
    int unk4;         // sound ID
    int unk8;         // voice count
    int unkC;         // sample rate
    struct SfxVoice voice[];
};

/// The sounds of one bank file, in one allocation: this header, then its
/// `struct foo`s.
struct SfxGroup {
    struct SfxGroup* next;
    int entrynum;
    int base_id;
    int count;
    uintptr_t aram_start; ///< bytes
    u32 aram_size;        ///< bytes
};

#define SFX_FOO_SIZE(n)                                                       \
    ((offsetof(struct foo, voice) + (n) * sizeof(struct SfxVoice) + 7) & ~7)

static struct foo* SfxGroup_after(struct foo* e)
{
    return (struct foo*) ((u8*) e + SFX_FOO_SIZE(e->unk8));
}
#else
#define PC_ALIGN32
#endif

struct SfxLoadStreamNode;

/// Named after the assertion text pooled in this TU's `.data`.
struct HSD_SynthSFXGroup {
    int arsize;
};

#define USERVOL_NUM 2

struct HSD_SynthSFXNode {
    /* 00 */ int x0;
    /* 04 */ int sfx_id;
    /* 08 */ u8 pad8;
    /* 09 */ u8 flags;
    /* 0A */ u8 voice_count;
    /* 0B */ u8 xB;
    /* 0C */ AXVPB* voice[2];
    /* 14 */ float x14;
    /* 18 */ float x18[2];
    /* 20 */ struct HSD_SynthSFXNode* x20;
    /* 24 */ u16 x24;
    /* 26 */ u8 volume_update_pending;
    /* 27 */ u8 x27;
    /* 28 */ float unk28;
    /* 2C */ struct HSD_SynthSFXNode_user_vol {
        /* 2C */ float volume;
        /* 30 */ int x4;
        union HSD_SynthSFXNode_user_vol_x8 {
            /* 34 */ u8 x8;
            /* 34 */ float x8_float;
        } x8_u;
    } user_vol[USERVOL_NUM];
    /* 44 */ float x44;
    /* 48 */ float x48;
    /* 4C */ float x4C;
};

static AXVPB* voicelist[0x100 / 4];
static void* hsd_SynthSFXDataHash[0x80 / 4];
static struct HSD_Synth_804C2A60_t {
    /* 00 */ int entrynum;
    /* 04 */ int bankID;
    /* 08 */ void (*x8)(int, int);
    /* 0C */ int xC;
} HSD_Synth_804C2A60[6];
static u32 hsd_SynthSFXLoadBuf[0x20 / 4] PC_ALIGN32;
#ifdef TARGET_PC
static struct SfxGroup* HSD_Synth_804C2AE0[0x80 / 4];
#else
static AXVPB* HSD_Synth_804C2AE0[0x80 / 4];
#endif
static int hsd_SynthSFXBank[0x80 / 4];
static int hsd_SynthSFXBankHead[0x84 / 4];
static struct HSD_SynthSFXNode hsd_SynthSFXNodes[0x40];

static struct voicelist_1784_t {
    float x1784;
    float x1788;
    int x178C;
} voicelist_1784[0xC0 / 0xC];

#define HSD_SYNTHSFXGROUP_MAX 0x100

static int voicelist_1844[HSD_SYNTHSFXGROUP_MAX];

static u8 lbl_804C4524[0x1C];

static struct pstHakoHeader_t {
    /* 00 */ s32 x0;
    /* 04 */ s32 x4;
    /* 08 */ s32 x8;
    /* 0C */ char pad[0x14];
} pstHakoHeader[3] PC_ALIGN32;

/* 4D7720 */ static int HSD_Synth_804D7720;
/* 4D7724 */ static int hsd_SynthSFXBankNum;
/* 4D7728 */ static u32 hsd_SynthSFXBankAREnd;
/* 4D772C */ static volatile int HSD_Synth_804D772C;
/* 4D7730 */ static struct SfxLoadStreamNode* HSD_Synth_804D7730;
/* 4D7734 */ static u32* HSD_Synth_804D7734;
/* 4D7738 */ static int HSD_Synth_804D7738;
/* 4D773C */ static volatile int sfxGroupDataReaddressCounter;
/* 4D7740 */ static void (*driverInactivatedCallback)(int);
/* 4D7744 */ static void (*driverMasterClockCallback)(int);
/* 4D7748 */ static void (*driverPauseCallback)(s32);
/* 4D774C */ static struct HSD_SynthSFXNode* HSD_Synth_804D774C;
/* 4D7750 */ static int HSD_Synth_804D7750;
/* 4D7754 */ static u32 HSD_Synth_804D7754; // sound mode
/* 4D7758 */ static u32 HSD_Synth_804D7758;
/* 4D7754 */ static int HSD_Synth_804D775C;
/* 4D7760 */ static int HSD_Synth_804D7760;
/* 4D7764 */ static s32 HSD_Synth_804D7764;
/* 4D7768 */ static u32 HSD_Synth_804D7768;
/* 4D776C */ static u32 HSD_Synth_804D776C;
/* 4D7770 */ static u32 HSD_Synth_804D7770;
/* 4D7774 */ static u32 HSD_Synth_804D7774;
/* 4D7778 */ static volatile u8 HSD_Synth_804D7778;
/* 4D777C */ static s32 HSD_Synth_804D777C;
/* 4D7780 */ static u32 HSD_Synth_804D7780;
/* 4D7784 */ static u32 HSD_Synth_804D7784;

/* 389334 */ static int HSD_Synth_80389334(int sfx_id, u8 vol, u8 vol2, u8 pan,
                                           int priority, int itd_flag,
                                           float pitch1, float pitch2,
                                           float mix_main, float mix_auxA,
                                           float mix_auxB);

void* HSD_AudioMalloc(size_t size)
{
    void* p = OSAllocFromHeap(HSD_Synth_804D6018, size);
    HSD_ASSERTREPORT(0x29U, p, "audio heap overflow.\n");
    return p;
}

void HSD_AudioFree(void* ptr)
{
    OSFreeToHeap(HSD_Synth_804D6018, ptr);
}

static int HSD_Synth_804D6028[2] = { 0 };
static float HSD_Synth_804D6030 = 1.0f;

struct SfxLoadStreamNode {
    /* 0x00 */ struct SfxLoadStreamNode* x0;
    /* 0x04 */ s32 x4;
    /* 0x08 */ s32 x8;
    /* 0x0C */ s32 xC;
    /* 0x10 */ s32 x10;
    /* 0x14 */ s32 x14;
};

static inline s32 SfxLoadStreamDataSize(s32 size)
{
    return size + 8;
}

#ifdef TARGET_PC
/// Size in bytes of the disc read of a bank file's table, which starts at its
/// offset 0x20 (the 16 bytes before it came with the header).
static size_t sfx_table_size;

/// A bank file is [size of this table, size of the samples, group count, first
/// sound ID, 16 bytes of the table...][the rest of the table][samples]. The
/// table is, per sound, a voice count, a sample rate and that many 0x40-byte
/// voice blocks. The samples go to ARAM as they are; the table is built into
/// native structures here, addressed into ARAM.
static void HSD_SynthSFXSampleLoadCallback(int result, uintptr_t args,
                                           void* addr, bool cancelflag)
{
    BOOL intr;
    s32 i;

    if (HSD_Synth_804D7738 == 0) {
        const u8* table = (const u8*) HSD_Synth_804D7730 + 16;
        const u8* end = table + 16 + sfx_table_size;
        int bankID = HSD_Synth_804C2A60[0].bankID;
        u32 count = hsd_SynthSFXLoadBuf[2];
        s32 base = hsd_SynthSFXLoadBuf[3];
        u32 nibbles = hsd_SynthSFXBank[bankID] * 2;
        size_t total = sizeof(struct SfxGroup);
        const u8* p = table;
        struct SfxGroup* group;
        struct SfxGroup** pp;
        struct foo* e;

        for (i = 0; i < count; i++) {
            HSD_ASSERT(0xE0, p + 8 <= end);
            total += SFX_FOO_SIZE(be32(p));
            p += 8 + be32(p) * 0x40;
            HSD_ASSERT(0xE1, p <= end);
        }
        group = HSD_AudioMalloc(total);
        memset(group, 0, total);
        group->entrynum = HSD_Synth_804C2A60[0].entrynum;
        group->base_id = base;
        group->count = count;
        group->aram_start = hsd_SynthSFXBank[bankID];
        group->aram_size = hsd_SynthSFXLoadBuf[1];

        pp = &HSD_Synth_804C2AE0[bankID];
        while (*pp != NULL) {
            pp = &(*pp)->next;
        }
        *pp = group;

        p = table;
        e = (struct foo*) (group + 1);
        for (i = 0; i < count; i++) {
            u32 n = be32(p);
            u32 k;
            struct foo** bucket;

            e->unk4 = base + i;
            e->unk8 = n;
            e->unkC = be32(p + 4);
            for (k = 0; k < n; k++) {
                const u8* block = p + 8 + k * 0x40;
                struct SfxVoice* v = &e->voice[k];
                u32 loop;

                swap16s(&v->addr, block, 8);
                swap16s(&v->adpcm, block + 0x10, 20);
                swap16s(&v->loop, block + 0x38, 3);
                // The addresses count nibbles, from the start of the bank
                if (v->addr.loopFlag != 0) {
                    loop = ((u32) v->addr.loopAddressHi << 16 |
                            v->addr.loopAddressLo) +
                           nibbles;
                } else {
                    loop = HSD_Synth_804D7784;
                }
                v->addr.loopAddressHi = loop >> 16;
                v->addr.loopAddressLo = loop & 0xFFFF;
                loop = ((u32) v->addr.endAddressHi << 16 |
                        v->addr.endAddressLo) +
                       nibbles;
                v->addr.endAddressHi = loop >> 16;
                v->addr.endAddressLo = loop & 0xFFFF;
                loop = ((u32) v->addr.currentAddressHi << 16 |
                        v->addr.currentAddressLo) +
                       nibbles;
                v->addr.currentAddressHi = loop >> 16;
                v->addr.currentAddressLo = loop & 0xFFFF;
            }
            bucket = (struct foo**) &hsd_SynthSFXDataHash[e->unk4 & 0x1F];
            e->next = *bucket;
            *bucket = e;
            p += 8 + n * 0x40;
            e = SfxGroup_after(e);
        }
        if (HSD_Synth_804C2A60[0].x8 != NULL) {
            HSD_Synth_804C2A60[0].x8(HSD_Synth_804C2A60[0].entrynum,
                                     HSD_Synth_804C2A60[0].xC);
        }
        hsd_SynthSFXBank[bankID] += hsd_SynthSFXLoadBuf[1];
    } else {
        HSD_Synth_804D7738 = 0;
    }
    if (HSD_Synth_804D7730 != NULL) {
        HSD_AudioFree(HSD_Synth_804D7730);
        HSD_Synth_804D7730 = NULL;
    }
    intr = OSDisableInterrupts();
    HSD_Synth_804D772C -= 1;
    for (i = 0; i < HSD_Synth_804D772C; i++) {
        HSD_Synth_804C2A60[i] = HSD_Synth_804C2A60[i + 1];
    }
    HSD_SynthSFXLoadNewProc();
    OSRestoreInterrupts(intr);
}

static void HSD_SynthSFXHeaderLoadCallback(int result, uintptr_t args,
                                           void* addr, bool cancelflag)
{
    if (HSD_Synth_804D7738 == 0) {
        int bankID = HSD_Synth_804C2A60[0].bankID;
        int i;
        s32 header_size;

        // The table starts at file offset 0x10, which a disc read can't
        // begin at: its first 16 bytes came with the file's header, and the
        // read of the rest goes in after them
        u32 table_head[4];

        memcpy(table_head, &hsd_SynthSFXLoadBuf[4], 16);
        for (i = 0; i < 8; i++) {
            hsd_SynthSFXLoadBuf[i] = be32(&hsd_SynthSFXLoadBuf[i]);
        }
        sfx_table_size = OSRoundUp32B(hsd_SynthSFXLoadBuf[0] - 0x10);
        HSD_Synth_804D7730 = HSD_AudioMalloc(32 + sfx_table_size);
        memcpy((u8*) HSD_Synth_804D7730 + 16, table_head, 16);
        HSD_ASSERTREPORT(0xCD,
                         hsd_SynthSFXBankHead[bankID + 1] -
                                 hsd_SynthSFXBank[bankID] >=
                             hsd_SynthSFXLoadBuf[1],
                         "Can't load SFX file; bank(id=%d) buffer overflow.\n",
                         HSD_Synth_804C2A60[0].bankID);

        header_size = hsd_SynthSFXLoadBuf[0];
        HSD_Synth_804D6028[1] = HSD_DevComRequest(
            HSD_Synth_804C2A60[0].entrynum, 0x20,
            (uintptr_t) HSD_Synth_804D7730 + 32, sfx_table_size, 0x21, 1, NULL,
            0);
        HSD_Synth_804D6028[0] = HSD_DevComRequest(
            HSD_Synth_804C2A60[0].entrynum, OSRoundUp32B(header_size + 0x10),
            hsd_SynthSFXBank[bankID], hsd_SynthSFXLoadBuf[1], 0x23, 1,
            HSD_SynthSFXSampleLoadCallback, 0);
        return;
    }
    HSD_Synth_804D7730 = NULL;
    HSD_SynthSFXSampleLoadCallback(0, 0, NULL, 0);
}
#else
static void HSD_SynthSFXSampleLoadCallback(int result, uintptr_t args,
                                           void* addr, bool cancelflag)
{
    BOOL intr;
    s32 i;

    if (HSD_Synth_804D7738 == 0) {
        s32 j;
        s32 header_size = hsd_SynthSFXLoadBuf[0];
        u32 data_bytes = header_size - 0x10;
        size_t alloc_size;
        u32 total;
        u32 dnw;
        int bankID;
        AXVPB** pp;
        s32 count;
        s32 base;

        alloc_size =
            hsd_SynthSFXLoadBuf[2] * 8 + sizeof(struct SfxLoadStreamNode);
        total = OSRoundUp32B(alloc_size + header_size);
        for (j = (data_bytes >> 2) - 1; j >= 0; j--) {
            ((u32*) HSD_Synth_804D7730)[j + ((total - data_bytes) >> 2)] =
                ((u32*) HSD_Synth_804D7730)[j];
        }
        dnw = total - header_size;
        for (i = 0; i != 4; i++) {
            ((u32*) HSD_Synth_804D7730)[(dnw >> 2) + i] =
                hsd_SynthSFXLoadBuf[4U + i];
        }
        HSD_Synth_804D7734 = (u32*) ((u8*) HSD_Synth_804D7730 + (dnw & ~3));

        bankID = HSD_Synth_804C2A60[0].bankID;
        pp = &HSD_Synth_804C2AE0[bankID];
        while (*pp != NULL) {
            pp = &(*pp)->next;
        }
        *pp = (AXVPB*) HSD_Synth_804D7730;

        HSD_Synth_804D7730->x0 = NULL;
        HSD_Synth_804D7730->x4 = HSD_Synth_804C2A60[0].entrynum;
        HSD_Synth_804D7730->x10 = hsd_SynthSFXBank[bankID];
        HSD_Synth_804D7730->x14 = hsd_SynthSFXLoadBuf[1];
        count = hsd_SynthSFXLoadBuf[2];
        base = hsd_SynthSFXLoadBuf[3];
        HSD_Synth_804D7730->x8 = base;
        HSD_Synth_804D7730->xC = count;
        HSD_Synth_804D7730 = HSD_Synth_804D7730 + 1;
        for (i = 0; i < count; i++) {
            s32 n;
            s32 nbytes;
            s32 k;
            s32 id;
            void** bucket;

            n = *HSD_Synth_804D7734;
            (void) n;
            nbytes = SfxLoadStreamDataSize(n << 6);
            memcpy((u8*) HSD_Synth_804D7730 + 8, HSD_Synth_804D7734, nbytes);
            for (k = 0; k < n; k++) {
                u8* e = (u8*) HSD_Synth_804D7730 + k * 0x40;
                if (e + 0x10 != NULL) {
                    *(u32*) (e + 0x14) += hsd_SynthSFXBank[bankID] * 2;
                } else {
                    *(u32*) (e + 0x14) = HSD_Synth_804D7784;
                }
                *(u32*) ((u8*) HSD_Synth_804D7730 + k * 0x40 + 0x18) +=
                    hsd_SynthSFXBank[bankID] * 2;
                *(u32*) ((u8*) HSD_Synth_804D7730 + k * 0x40 + 0x1C) +=
                    hsd_SynthSFXBank[bankID] * 2;
            }
            id = base + i;
            HSD_Synth_804D7730->x4 = id;
            id &= 0x1F;
            bucket = &hsd_SynthSFXDataHash[id];
            HSD_Synth_804D7730->x0 = (struct SfxLoadStreamNode*) *bucket;
            *bucket = HSD_Synth_804D7730;
            HSD_Synth_804D7734 += (u32) nbytes >> 2;
            HSD_Synth_804D7730 =
                (struct SfxLoadStreamNode*) ((u32*) HSD_Synth_804D7730 +
                                             ((u32) ((n << 6) + 0x10) >> 2));
        }
        if (HSD_Synth_804C2A60[0].x8 != NULL) {
            HSD_Synth_804C2A60[0].x8(HSD_Synth_804C2A60[0].entrynum,
                                     HSD_Synth_804C2A60[0].xC);
        }
        hsd_SynthSFXBank[bankID] += hsd_SynthSFXLoadBuf[1];
    } else {
        if (HSD_Synth_804D7730 != NULL) {
            HSD_AudioFree(HSD_Synth_804D7730);
        }
        HSD_Synth_804D7738 = 0;
    }
    intr = OSDisableInterrupts();
    HSD_Synth_804D772C -= 1;
    for (i = 0; i < HSD_Synth_804D772C; i++) {
        HSD_Synth_804C2A60[i] = HSD_Synth_804C2A60[i + 1];
    }
    HSD_SynthSFXLoadNewProc();
    OSRestoreInterrupts(intr);
}

static void HSD_SynthSFXHeaderLoadCallback(int result, uintptr_t args,
                                           void* addr, bool cancelflag)
{
    s32 header_size;
    size_t alloc_size;

    if (HSD_Synth_804D7738 == 0) {
        int bankID = HSD_Synth_804C2A60[0].bankID;

        HSD_ASSERTREPORT(0xCD,
                         hsd_SynthSFXBankHead[bankID + 1] -
                                 hsd_SynthSFXBank[bankID] >=
                             hsd_SynthSFXLoadBuf[1],
                         "Can't load SFX file; bank(id=%d) buffer overflow.\n",
                         HSD_Synth_804C2A60[0].bankID);

        alloc_size =
            hsd_SynthSFXLoadBuf[2] * 8 + sizeof(struct SfxLoadStreamNode);
        header_size = hsd_SynthSFXLoadBuf[0];
        HSD_Synth_804D7730 =
            HSD_AudioMalloc(OSRoundUp32B(alloc_size + header_size));
        HSD_Synth_804D6028[1] = HSD_DevComRequest(
            HSD_Synth_804C2A60[0].entrynum, 0x20,
            (uintptr_t) HSD_Synth_804D7730,
            OSRoundUp32B(header_size - 0x10), 0x21, 1, NULL, 0);
        HSD_Synth_804D6028[0] = HSD_DevComRequest(
            HSD_Synth_804C2A60[0].entrynum, OSRoundUp32B(header_size + 0x10),
            hsd_SynthSFXBank[HSD_Synth_804C2A60[0].bankID],
            hsd_SynthSFXLoadBuf[1], 0x23, 1, HSD_SynthSFXSampleLoadCallback,
            0);
        return;
    }
    HSD_Synth_804D7730 = NULL;
    HSD_SynthSFXSampleLoadCallback(0, 0, NULL, 0);
}

#endif

void HSD_SynthSFXLoadNewProc(void)
{
    if (HSD_Synth_804D772C != 0) {
        bool enabled = OSDisableInterrupts();
        HSD_Synth_804D6028[0] = HSD_DevComRequest(
            HSD_Synth_804C2A60[0].entrynum, 0, (size_t) hsd_SynthSFXLoadBuf,
            0x20, 0x21, 1, HSD_SynthSFXHeaderLoadCallback, 0);
        OSRestoreInterrupts(enabled);
    }
}

int HSD_SynthSFXLoad(const char* filename, int bankID, void (*cb)(int, int),
                     int mode)
{
    int entrynum;
    bool enabled;

    HSD_ASSERTREPORT(0x103, (bankID >= 0 && bankID < hsd_SynthSFXBankNum),
                     "invalid bankID = %d; filename = %s\n", bankID, filename);

    entrynum = DVDConvertPathToEntrynum(filename);

    while (HSD_Synth_804D772C >= 6) {
#ifdef TARGET_PC
        // The loads move on from alarms, which run when interrupts are
        // re-enabled; nothing in this loop does that on its own
        OSRestoreInterrupts(OSDisableInterrupts());
        usleep(200);
#endif
    }

    enabled = OSDisableInterrupts();
    HSD_Synth_804C2A60[HSD_Synth_804D772C].entrynum = entrynum;
    HSD_Synth_804C2A60[HSD_Synth_804D772C].bankID = bankID;
    HSD_Synth_804C2A60[HSD_Synth_804D772C].x8 = cb;
    HSD_Synth_804C2A60[HSD_Synth_804D772C].xC = mode;
    HSD_Synth_804D772C += 1;

    if (HSD_Synth_804D772C == 1) {
        HSD_SynthSFXLoadNewProc();
    }

    OSRestoreInterrupts(enabled);
    return entrynum;
}

void HSD_SynthSFXWaitForLoadCompletion(void (*callback)(void))
{
    while (HSD_Synth_804D772C != 0) {
        callback();
#ifdef TARGET_PC
        // The loads move on from alarms, which run when interrupts are
        // re-enabled; nothing in this loop does that on its own
        OSRestoreInterrupts(OSDisableInterrupts());
        usleep(200);
#endif
    }
}

int HSD_SynthSFXGetPendingLoadCount(void)
{
    return HSD_Synth_804D772C - HSD_Synth_804D7738;
}

int HSD_SynthSFXCancelLoad(int entrynum)
{
    int result = 0;
    bool enabled = OSDisableInterrupts();

    if (HSD_Synth_804D772C != 0) {
        if (HSD_Synth_804C2A60[0].entrynum == entrynum &&
            HSD_Synth_804D7738 == 0)
        {
            int i;
            HSD_Synth_804D7738 = 1;
            for (i = 0; i < 2; i++) {
                HSD_DevComCancelEx(HSD_Synth_804D6028[i], 0, 0, 0);
            }
            result = 1;
        } else {
            int idx = 1;
            while (idx < HSD_Synth_804D772C) {
                if (HSD_Synth_804C2A60[idx].entrynum == entrynum) {
                    int j;
                    for (j = idx; j < HSD_Synth_804D772C - 1; j++) {
                        HSD_Synth_804C2A60[j] = HSD_Synth_804C2A60[j + 1];
                    }
                    HSD_Synth_804D772C--;
                    result = 1;
                    break;
                }
                idx++;
            }
        }
    }
    OSRestoreInterrupts(enabled);
    return result;
}

void HSD_SynthSFXAllocateBank(int size)
{
    int base = hsd_SynthSFXBankHead[hsd_SynthSFXBankNum];

    hsd_SynthSFXBank[hsd_SynthSFXBankNum] = base;
    hsd_SynthSFXBankHead[hsd_SynthSFXBankNum + 1] = size + base;

    HSD_ASSERTREPORT(0x158,
                     hsd_SynthSFXBankHead[hsd_SynthSFXBankNum + 1] <=
                         hsd_SynthSFXBankAREnd,
                     "bank overflow\n");
    hsd_SynthSFXBankNum += 1;
}

#ifdef MUST_MATCH
static void order_data_0(void)
{
    (void) "bank stack underflow\n";
    (void) "hsd_SynthSFXBankNum";
}
#endif

#ifdef TARGET_PC
static void HSD_SynthSFXGroupDataUnlink(struct SfxGroup* group)
{
    int i;
    for (i = 0; i < group->count; i++) {
        HSD_SynthSFXDataUnlink(group->base_id + i);
    }
}

void HSD_SynthSFXUnloadBank(int bank_id)
{
    struct SfxGroup** head;
#ifdef TARGET_PC
    host_audio_plays_stop();
#endif
    HSD_SynthSFXStopRange(bank_id);
    head = &HSD_Synth_804C2AE0[bank_id];
    while (*head != NULL) {
        struct SfxGroup* cur;
        HSD_SynthSFXGroupDataUnlink(*head);
        cur = *head;
        *head = (*head)->next;
        HSD_AudioFree(cur);
    }
    hsd_SynthSFXBank[bank_id] = hsd_SynthSFXBankHead[bank_id];
}

void HSD_SynthSFXDataUnlink(int sfx_id)
{
    struct foo** pcur = (struct foo**) &hsd_SynthSFXDataHash[sfx_id & 0x1F];
    struct foo* cur;

    while ((cur = *pcur) != NULL) {
        if (cur->unk4 == sfx_id) {
            *pcur = cur->next;
            return;
        }
        pcur = &cur->next;
    }
}

void HSD_SynthSFXGroupDataRemove(int entrynum)
{
    struct SfxGroup* cur;
    struct SfxGroup** pcur;
    int i;

    for (i = 0; i < 0x20; i++) {
        pcur = &HSD_Synth_804C2AE0[i];
        while (*pcur != NULL) {
            cur = *pcur;
            if (cur->entrynum == entrynum) {
                HSD_SynthSFXGroupDataUnlink(cur);
                *pcur = cur->next;
                HSD_AudioFree(cur);
                return;
            }
            pcur = &cur->next;
        }
    }
}
#else
static void HSD_SynthSFXGroupDataUnlink(AXVPB* vpb)
{
    int i;
    for (i = 0; i < vpb->priority; i++) {
        HSD_SynthSFXDataUnlink((int) (intptr_t) vpb->next1 + i);
    }
}

void HSD_SynthSFXUnloadBank(int bank_id)
{
    AXVPB** head;
    HSD_SynthSFXStopRange(bank_id);
    head = &HSD_Synth_804C2AE0[bank_id];
    while (*head != NULL) {
        AXVPB* cur;
        HSD_SynthSFXGroupDataUnlink(*head);
        cur = *head;
        *head = (*head)->next;
        HSD_AudioFree(cur);
    }
    hsd_SynthSFXBank[bank_id] = hsd_SynthSFXBankHead[bank_id];
}

void HSD_SynthSFXDataUnlink(int sfx_id)
{
    void* cur;
    void** pcur = &hsd_SynthSFXDataHash[sfx_id & 0x1F];

    while ((cur = *pcur) != NULL) {
        if (((int*) cur)[1] == sfx_id) {
            *pcur = *(void**) cur;
            return;
        }
        pcur = (void**) cur;
    }
}

void HSD_SynthSFXGroupDataRemove(int sfx_id)
{
    AXVPB* cur;
    AXVPB** pcur;
    int i;

    for (i = 0; i < 0x20; i++) {
        pcur = &HSD_Synth_804C2AE0[i];
        while (*pcur != NULL) {
            cur = *pcur;
            /// @todo AXVPB prev must be a signed int type, not a pointer
            if ((int) (intptr_t) cur->prev == sfx_id) {
                HSD_SynthSFXGroupDataUnlink(cur);
                *pcur = cur->next;
                HSD_AudioFree(cur);
                return;
            }
            pcur = &cur->next;
        }
    }
}
#endif

static void HSD_SynthSFXGroupDataReaddressCallback(int result, uintptr_t args,
                                                   void* addr, bool cancelflag)
{
    HSD_ASSERT(0x182, sfxGroupDataReaddressCounter > 0);
    sfxGroupDataReaddressCounter--;
}

#ifdef MUST_MATCH
static void order_data_1(void)
{
    (void) "Can't relocate SFX group; bank = %d; sfxgroup = %d\n";
    (void) "hsd_SynthSFXBank[bankID] + group->arsize <= "
           "hsd_SynthSFXBankHead[bankID + 1]";
}
#endif

#ifdef TARGET_PC
/// Moves a group's samples to `aram_start` and points its sounds at them.
void HSD_SynthSFXGroupDataReaddress(struct SfxGroup* group, uintptr_t start)
{
    struct foo* e = (struct foo*) (group + 1);
    u32 delta = (u32) (start - group->aram_start) * 2;
    int i;
    u32 k;

    sfxGroupDataReaddressCounter += 1;
    HSD_DevComRequest(0, group->aram_start, start, group->aram_size, 0x1B, 0,
                      HSD_SynthSFXGroupDataReaddressCallback, 0);
    for (i = 0; i < group->count; i++) {
        for (k = 0; k < e->unk8; k++) {
            AXPBADDR* a = &e->voice[k].addr;
            u32 addr;
            if (a->loopFlag != 0) {
                addr = ((u32) a->loopAddressHi << 16 | a->loopAddressLo) +
                       delta;
                a->loopAddressHi = addr >> 16;
                a->loopAddressLo = addr & 0xFFFF;
            }
            addr = ((u32) a->endAddressHi << 16 | a->endAddressLo) + delta;
            a->endAddressHi = addr >> 16;
            a->endAddressLo = addr & 0xFFFF;
            addr = ((u32) a->currentAddressHi << 16 | a->currentAddressLo) +
                   delta;
            a->currentAddressHi = addr >> 16;
            a->currentAddressLo = addr & 0xFFFF;
        }
        e = SfxGroup_after(e);
    }
    group->aram_start = start;
}

void HSD_SynthSFXBankDeflag(int bank_id)
{
    struct SfxGroup* group;
    uintptr_t offset;

    HSD_SynthSFXStopRange(bank_id);
    group = HSD_Synth_804C2AE0[bank_id];
    offset = hsd_SynthSFXBankHead[bank_id];
    while (group != NULL) {
        if (group->aram_start != offset) {
            HSD_SynthSFXGroupDataReaddress(group, offset);
        }
        offset += group->aram_size;
        group = group->next;
    }
    hsd_SynthSFXBank[bank_id] = offset;
}

void HSD_SynthSFXBankDeflagSync(void)
{
    while (sfxGroupDataReaddressCounter) {
        // The transfers finish from alarms, which run when interrupts are
        // re-enabled
        OSRestoreInterrupts(OSDisableInterrupts());
        usleep(200);
    }
}
#else
void HSD_SynthSFXGroupDataReaddress(AXVPB* arg0, void* callback)
{
    u8* q;
    int i;
    int count;
    int delta;
    u8* p;
    int j;

    p = (u8*) arg0 + offsetof(AXVPB, index);
    sfxGroupDataReaddressCounter += 1;
    HSD_DevComRequest(0, (uintptr_t) arg0->callback, (uintptr_t) callback,
                      arg0->userContext, 0x1B, 0,
                      HSD_SynthSFXGroupDataReaddressCallback, 0);
    i = 0;
    delta = ((u8*) callback - (u8*) arg0->callback) * 2;
    while (i < arg0->priority) {
        count = *(int*) (p + 8);
        q = p;
        for (j = 0; j < count; j++) {
            if (*(u16*) (q + 0x10) != 0) {
                *(u32*) (q + 0x14) += delta;
            }
            *(u32*) (q + 0x18) += delta;
            *(u32*) (q + 0x1C) += delta;
            q += 0x40;
        }
        p = (u8*) ((count << 6) + (uintptr_t) p);
        p += 0x10;
        i++;
    }
    arg0->callback = (void (*)(void*)) callback;
}

void HSD_SynthSFXBankDeflag(int bank_id)
{
    AXVPB* vpb;
    intptr_t offset;

    HSD_SynthSFXStopRange(bank_id);
    vpb = HSD_Synth_804C2AE0[bank_id];
    offset = hsd_SynthSFXBankHead[bank_id];
    while (vpb != NULL) {
        if ((intptr_t) vpb->callback != offset) {
            HSD_SynthSFXGroupDataReaddress(vpb, (void*) offset);
        }
        offset += vpb->userContext;
        vpb = vpb->next;
    }
    HSD_Synth_804C2AE0[bank_id + 0x80 / 4] = (void*) offset;
}

void HSD_SynthSFXBankDeflagSync(void)
{
    while (sfxGroupDataReaddressCounter) {
        continue;
    }
}
#endif

u32 HSD_SynthGetSoundMode(void)
{
    return OSGetSoundMode();
}

void HSD_SynthSetSoundMode(int mode)
{
    int i;
    HSD_Synth_804D7754 = mode;
    for (i = 0; i < (int) ARRAY_SIZE(hsd_SynthSFXNodes); i++) {
        if (hsd_SynthSFXNodes[i].x0 > 0) {
            HSD_SynthSFXUpdateMix(&hsd_SynthSFXNodes[i], 1);
        }
    }
    OSSetSoundMode(mode);
}

void HSD_SynthSFXStopNode(struct HSD_SynthSFXNode* node)
{
    int i;
    PAD_STACK(0x10);

    if (!(node->flags & 1) && node->x27 == 1 &&
        driverInactivatedCallback != NULL)
    {
        driverInactivatedCallback(node->x0);
    }
    for (i = 0; i < node->voice_count; i++) {
        AXFreeVoice(node->voice[i]);
        hsd_SynthSFXNodes[node->voice[i]->index].x0 = 0;
    }
}

void dropcallback(void* dropped)
{
    AXVPB* voice = dropped;
    struct HSD_SynthSFXNode* node;
    bool enabled;
    int i;

    PAD_STACK(0x10);

    enabled = OSDisableInterrupts();

    node = &hsd_SynthSFXNodes[voice->index];

    /// Search voicelist queue for this voice and remove it
    for (i = 0; i < HSD_Synth_804D7720; i++) {
        if (voicelist[i] == voice) {
            voicelist[i] = NULL;
            break;
        }
    }

    if (node->x0 == 0) {
        OSRestoreInterrupts(enabled);
        return;
    }

    if (node->x0 == -1) {
        /// Secondary voice - follow to primary node
        node = &hsd_SynthSFXNodes[node->voice[0]->index];
    }

    if (!(node->flags & 1) && node->x27 == 1 &&
        driverInactivatedCallback != NULL)
    {
        driverInactivatedCallback(node->x0);
    }

    for (i = 0; i < node->voice_count; i++) {
        AXVPB* v = node->voice[i];
        if (v != voice) {
            voicelist[HSD_Synth_804D7720++] = v;
        }
        hsd_SynthSFXNodes[node->voice[i]->index].x0 = 0;
    }

    OSRestoreInterrupts(enabled);
}

#ifdef TARGET_PC
#define SFX_VOICE_ADDR(i) (&sfx_entry->voice[i].addr)
#define SFX_VOICE_ADPCM(i) (&sfx_entry->voice[i].adpcm)
#define SFX_VOICE_LOOP(i) (&sfx_entry->voice[i].loop)
#else
struct foo {
    void* next;
    int unk4; // sound ID
    int unk8; // voice count
    int unkC; // audio parameter
    AXPBADDR x10;
    AXPBADPCM x20;
    AXPBADPCMLOOP x48;
};

/** @remarks The per-voice blocks of an SFX entry are 0x40 apart, which is
 *  less than the AX structures they carry.
 */
#define SFX_VOICE(i) ((struct foo*) ((u8*) sfx_entry + (i) * 0x40))
#define SFX_VOICE_ADDR(i) (&SFX_VOICE(i)->x10)
#define SFX_VOICE_ADPCM(i) (&SFX_VOICE(i)->x20)
#define SFX_VOICE_LOOP(i) (&SFX_VOICE(i)->x48)
#endif

#ifdef TARGET_PC
int HSD_SynthSFXSample(int fid, int* rate, AXPBADDR addr[2],
                       AXPBADPCM adpcm[2], AXPBADPCMLOOP loop[2])
{
    struct foo* sfx_entry = hsd_SynthSFXDataHash[fid & 0x1F];
    int i, n;
    for (; sfx_entry != NULL; sfx_entry = sfx_entry->next) {
        if (sfx_entry->unk4 != fid) {
            continue;
        }
        n = sfx_entry->unk8 < 0 ? 0 : sfx_entry->unk8 > 2 ? 2 : sfx_entry->unk8;
        for (i = 0; i < n; i++) {
            addr[i] = *SFX_VOICE_ADDR(i);
            adpcm[i] = *SFX_VOICE_ADPCM(i);
            loop[i] = *SFX_VOICE_LOOP(i);
        }
        *rate = sfx_entry->unkC;
        return n;
    }
    return 0;
}

float HSD_SynthSFXVolume(void)
{
    return HSD_Synth_804D6030 * voicelist_1784[0].x1784;
}
#endif

static AXPBMIX lbl_80407FB4 = { 0 };

static AXPBSRC HSD_Synth_80407FD8 = { 1, 0, 0, { 0, 0, 0, 0 } };

/// The voice's resampling ratio, a 16.16 fixed-point number, is stored through
/// the high half's address as one word; a little-endian host sets the halves.
#ifdef TARGET_PC
#define SET_SRC_RATIO(ratio)                                                  \
    do {                                                                      \
        u32 ratio_ = (ratio);                                                 \
        HSD_Synth_80407FD8.ratioHi = ratio_ >> 16;                            \
        HSD_Synth_80407FD8.ratioLo = ratio_ & 0xFFFF;                         \
    } while (0)
#else
#define SET_SRC_RATIO(ratio) (*(u32*) &HSD_Synth_80407FD8.ratioHi = (ratio))
#endif

int HSD_Synth_80389334(int sfx_id, u8 vol, u8 vol2, u8 pan, int priority,
                       int itd_flag, float pitch1, float pitch2,
                       float mix_main, float mix_auxA, float mix_auxB)
{
    AXVPB* voices[2] = { NULL, NULL };
    UNUSED u8 stack_pad[8];
    AXPBVE ve;
    float vol_norm;
    float vol2_norm;
    int voice_idx;
    u32 node_idx;
    struct foo* sfx_entry;
    struct HSD_SynthSFXNode* sfx_node;
    int saved_interrupts;

    PAD_STACK(0x14);

    saved_interrupts = OSDisableInterrupts();
    sfx_entry = hsd_SynthSFXDataHash[sfx_id & 0x1F];

    while (sfx_entry != NULL) {
        if (sfx_entry->unk4 == sfx_id) {
            voice_idx = 0;
            while (voice_idx < sfx_entry->unk8) {
                voices[voice_idx] =
                    AXAcquireVoice(priority + 1, dropcallback, 0U);
                if (voices[voice_idx] == NULL) {
                    if (voices[0] != NULL) {
                        AXFreeVoice(voices[0]);
                    }
                    OSRestoreInterrupts(saved_interrupts);
                    return -1;
                }
                voice_idx += 1;
            }
            if ((sfx_entry->unk8 == 2) && (voices[0] == voices[1])) {
                AXFreeVoice(voices[0]);
                OSRestoreInterrupts(saved_interrupts);
                return -1;
            }
            if (sfx_entry->unk8 == 2) {
                hsd_SynthSFXNodes[voices[1]->index].x0 = -1;
                hsd_SynthSFXNodes[voices[1]->index].voice[0] = voices[0];
            }

            node_idx = voices[0]->index;

            sfx_node = &hsd_SynthSFXNodes[node_idx];
            sfx_node->x27 = 1;
            sfx_node->sfx_id = sfx_id;
            sfx_node->flags = 0;
            sfx_node->voice_count = sfx_entry->unk8;
            sfx_node->xB = itd_flag;
            sfx_node->voice[0] = voices[0];
            sfx_node->voice[1] = voices[1];
            sfx_node->x14 = 0.00003125F * sfx_entry->unkC;
            sfx_node->x18[0] = pitch1;
            sfx_node->x18[1] = pitch2;
            vol_norm = 1 / 255.0F * vol;
            vol2_norm = 1 / 255.0F * vol2;
            sfx_node->unk28 = vol_norm;
            sfx_node->user_vol[0].volume = vol_norm;
            sfx_node->user_vol[0].x4 = 0;
            sfx_node->user_vol[0].x8_u.x8_float = vol2_norm;
            sfx_node->user_vol[1].volume = vol2_norm;
            sfx_node->user_vol[1].x4 = 0;
            sfx_node->user_vol[1].x8_u.x8 = pan;
            sfx_node->x44 = mix_main;
            sfx_node->x48 = mix_auxA;
            sfx_node->x4C = mix_auxB;
            HSD_SynthSFXUpdateVolume(sfx_node);
            HSD_SynthSFXUpdateMix(sfx_node, 0);
            ve.currentVolume =
                (32767.0F *
                 (sfx_node->user_vol[0].x8_u.x8_float *
                  (sfx_node->unk28 * (HSD_Synth_804D6030 *
                                      voicelist_1784[sfx_node->xB].x1784))));
            ve.currentDelta = 0;
            sfx_node->x24 = ve.currentVolume;

            voice_idx = 0;
            while (voice_idx < sfx_entry->unk8) {
                AXSetVoicePriority(voices[voice_idx], priority);
                AXSetVoiceVe(voices[voice_idx], &ve);
                SET_SRC_RATIO(
                    (65536.0F *
                     (sfx_node->x18[1] * (sfx_node->x14 * sfx_node->x18[0]))));
                AXSetVoiceSrc(voices[voice_idx], &HSD_Synth_80407FD8);
                AXSetVoiceAddr(voices[voice_idx], SFX_VOICE_ADDR(voice_idx));
                AXSetVoiceAdpcm(voices[voice_idx], SFX_VOICE_ADPCM(voice_idx));
                AXSetVoiceAdpcmLoop(voices[voice_idx],
                                    SFX_VOICE_LOOP(voice_idx));
                AXSetVoiceState(voices[voice_idx], 1U);
                voice_idx += 1;
            }
            HSD_Synth_804D7750 += 0x40;
            if (HSD_Synth_804D7750 < 0) {
                HSD_Synth_804D7750 = 0x40;
            }
            sfx_node->x0 = HSD_Synth_804D7750 + node_idx;
            OSRestoreInterrupts(saved_interrupts);
            return sfx_node->x0;
        }
        sfx_entry = sfx_entry->next;
    }

    OSRestoreInterrupts(saved_interrupts);
    return -1;
}

static inline struct HSD_SynthSFXNode* getNode(int sfx_id)
{
    struct HSD_SynthSFXNode* node = &hsd_SynthSFXNodes[sfx_id & 0x3F];
    if (sfx_id > 0 && node->x0 == sfx_id) {
        return node;
    } else {
        return NULL;
    }
}

bool HSD_SynthSFXPlayWithGroup(int sfx_id, u8 vol, u8 vol2, u8 pan,
                               int priority, int itd_flag, int group,
                               f32 pitch1, f32 pitch2, f32 mix_main,
                               f32 mix_auxA, f32 mix_auxB)
{
    bool result;
    int nodeID;
    struct HSD_SynthSFXNode* node;

    PAD_STACK(0x8);

    HSD_ASSERTREPORT(0x30B, group >= 0 && group < HSD_SYNTHSFXGROUP_MAX,
                     "sfx group ID %d out of range.", group);

    if (group != 0) {
        nodeID = voicelist_1844[group];
        if (nodeID > 0) {
            node = getNode(nodeID);
            if (node != NULL && node->flags != 1) {
                if (node->x27 == 1 && driverInactivatedCallback != NULL) {
                    driverInactivatedCallback(node->x0);
                }
                HSD_SynthSFXKeyOff(voicelist_1844[group]);
            }
        }
    }

    result = HSD_Synth_80389334(sfx_id, vol, vol2, pan, priority, itd_flag,
                                pitch1, pitch2, mix_main, mix_auxA, mix_auxB);
    voicelist_1844[group] = result;
    return result;
}

static inline void freeVoices(struct HSD_SynthSFXNode* node)
{
    int j;
    for (j = 0; j < node->voice_count; j++) {
        AXFreeVoice(node->voice[j]);
        hsd_SynthSFXNodes[node->voice[j]->index].x0 = 0;
    }
}

void HSD_SynthSFXKeyOff(int id)
{
    struct HSD_SynthSFXNode* node;
    int i;

    PAD_STACK(0x10);

    if ((node = getNode(id))) {
        if (node->flags & 8) {
            if (!(node->flags & 1) && node->x27 == 1 &&
                driverInactivatedCallback != NULL)
            {
                driverInactivatedCallback(node->x0);
            }
            freeVoices(node);
        } else if (!(node->flags & 1)) {
            node->flags |= 1;
            HSD_SynthSFXUpdateVolume(node);
            for (i = 0; i < node->voice_count; i++) {
                AXSetVoicePriority(node->voice[i], 1U);
            }
        }
    }
}

static inline void stopRange(size_t lo, size_t hi)
{
    size_t addr;
    int i;
    for (i = 0; i < 0x40; i++) {
        struct HSD_SynthSFXNode* node = &hsd_SynthSFXNodes[i];
        if (hsd_SynthSFXNodes[i].x0 > 0) {
#ifdef TARGET_PC
            addr = voice_addr(hsd_SynthSFXNodes[i].voice[0]);
#else
            addr = *(size_t*) &hsd_SynthSFXNodes[i]
                        .voice[0]
                        ->pb.addr.currentAddressHi;
#endif
            if (addr >= lo && addr < hi) {
                HSD_SynthSFXStopNode(&hsd_SynthSFXNodes[i]);
            }
        }
    }
}

void HSD_SynthSFXStopRange(int bank_id)
{
    stopRange(hsd_SynthSFXBankHead[bank_id + 0] * 2,
              hsd_SynthSFXBankHead[bank_id + 1] * 2);
}

void HSD_SynthSFXPause(int sfx_id)
{
    struct HSD_SynthSFXNode* node;

    if ((node = getNode(sfx_id))) {
        node->flags |= 2;
        HSD_SynthSFXUpdateVolume(node);
        if (node->flags & 8) {
            node->flags |= 6;
        }
    }
}

void HSD_SynthSFXResume(int sfx_id)
{
    struct HSD_SynthSFXNode* node;

    if ((node = getNode(sfx_id))) {
        if (node->flags & 2) {
            node->flags &= ~6;
            HSD_SynthSFXUpdatePitch(node);
            HSD_SynthSFXUpdateVolume(node);
        }
    }
}

int HSD_SynthSFXCheck(int sfx_id)
{
    struct HSD_SynthSFXNode* node = getNode(sfx_id);
    int i;

    if (node != NULL) {
        if (node->flags & 1) {
            return -1;
        }
        for (i = 0; i < node->voice_count; i++) {
            if (node->voice[i]->pb.state == 0) {
                return -1;
            }
        }
        return sfx_id;
    }
    return -1;
}

void HSD_SynthSFXSetVolumeFade(int sfx_id, u8 vol, int flag)
{
    struct HSD_SynthSFXNode* node;

    if ((node = getNode(sfx_id))) {
        HSD_ASSERT(0x376, flag >= 0 && flag < USERVOL_NUM);
        node->user_vol[flag].volume = 1 / 255.0 * vol;
        node->user_vol[flag].x4 = 1;
        HSD_SynthSFXUpdateVolume(node);
    }
}

void HSD_SynthSFXSetPan(int sfx_id, u8 vol)
{
    struct HSD_SynthSFXNode* node;

    if ((node = getNode(sfx_id))) {
        node->user_vol[1].x8_u.x8 = vol;
        HSD_SynthSFXUpdateMix(node, 1);
    }
}

void HSD_SynthSFXSetMix(int sfx_id, float mix_main, float mix_auxA,
                        float mix_auxB)
{
    int* unused;
    struct HSD_SynthSFXNode* node;

    if ((node = getNode(sfx_id))) {
        node->x44 = mix_main;
        node->x48 = mix_auxA;
        node->x4C = mix_auxB;
        HSD_SynthSFXUpdateMix(node, 1);
    }
}

void HSD_SynthSFXUpdatePitch(struct HSD_SynthSFXNode* node)
{
    float ratio;

    if (node->flags & 4) {
        ratio = 0.0F;
    } else {
        ratio = node->x14 * node->x18[0] * node->x18[1];
    }
    if (!(node->flags & 8)) {
        int i;
        for (i = 0; i < node->voice_count; i++) {
            AXSetVoiceSrcRatio(node->voice[i], ratio);
        }
    }
}

void HSD_SynthSFXSetPitchRatio(int sfx_id, int flag, float ratio)
{
    struct HSD_SynthSFXNode* node = getNode(sfx_id);

    if (node != NULL && !(node->flags & 1)) {
        HSD_ASSERT(0x3A7, flag == 0 || flag == 1);

        node->x18[flag] = ratio;

        HSD_SynthSFXUpdatePitch(node);
    }
}

void HSD_SynthSFXSetPriority(int id, int prio)
{
    struct HSD_SynthSFXNode* node = getNode(id);
    int i;

    if (node != NULL && !(node->flags & 1)) {
        for (i = 0; i < node->voice_count; i++) {
            AXSetVoicePriority(node->voice[i], prio);
        }
    }
}

static inline int user_vol_dst_offset(int k)
{
    return k * 3;
}

static inline int user_vol_src_offset(int k)
{
    return k * 3;
}

s32 HSD_SynthSFXVolumeEnvelope(void)
{
    struct HSD_SynthSFXNode* node;
    BOOL intr;
    int i;
    struct HSD_SynthSFXNode** pnode;
    AXPBVE ve;

    intr = OSDisableInterrupts();
    if (HSD_Synth_804D7758 != 0) {
        int ch;
        for (ch = 0; ch < 16; ch++) {
            if (HSD_Synth_804D7758 & (1 << ch)) {
                int cnt = voicelist_1784[ch].x178C;
                if (cnt != 0) {
                    f32 cur = voicelist_1784[ch].x1784;
                    voicelist_1784[ch].x1784 =
                        (cur * ((f32) cnt - 1.0f)) / (f32) cnt +
                        voicelist_1784[ch].x1788 / (f32) cnt;
                    voicelist_1784[ch].x178C -= 1;
                }
                if (voicelist_1784[ch].x178C == 0) {
                    voicelist_1784[ch].x1784 = voicelist_1784[ch].x1788;
                    HSD_Synth_804D7758 &= ~(1 << ch);
                }
            }
        }
    }
    pnode = &HSD_Synth_804D774C;
    while (*pnode != NULL) {
        int active = 0;
        s32 vol;
        s32 delta;
        s32 delta_tmp;
        node = *pnode;

        if (node->x0 <= 0) {
            node->volume_update_pending = 0;
            *pnode = node->x20;
            continue;
        }
        {
            int k;
            for (k = 0; k < USERVOL_NUM; k++) {
                if (*(volatile int*) &node->user_vol[k].x4 != 0) {
                    int c = node->user_vol[k].x4;
                    (&node->user_vol[k]
                          .volume)[user_vol_dst_offset(k) - k * 3 - 1] =
                        ((&node->user_vol[k]
                               .volume)[user_vol_src_offset(k) - k * 3 - 1] *
                         ((f32) c - 1.0f)) /
                            (f32) c +
                        node->user_vol[k].volume / (f32) c;
                    node->user_vol[k].x4 -= 1;
                    if (node->user_vol[k].x4 != 0) {
                        active = 1;
                    }
                }
            }
        }
        if (voicelist_1784[node->xB].x178C != 0) {
            active = 1;
        }
        if (!(node->flags & 3)) {
            vol = 32767.0f *
                  (node->user_vol[0].x8_u.x8_float *
                   (node->unk28 *
                    (HSD_Synth_804D6030 * voicelist_1784[node->xB].x1784)));
        } else {
            vol = 0;
            active = 0;
        }
        delta_tmp = (vol - node->x24) / 160;
        delta = delta_tmp;
        if (delta_tmp > 0x14) {
            delta = 0x14;
        } else if (delta < -0x14) {
            delta = -0x14;
        }
        for (i = 0; i < node->voice_count; i++) {
            AXSetVoiceVeDelta(node->voice[i], (s16) delta);
        }
        node->x24 += delta * 0xA0;
        if (delta == 0 && (active == 0 || (f32) vol == 0.0f)) {
            node->x24 = (u16) vol;
            ve.currentVolume = vol;
            ve.currentDelta = 0;
            for (i = 0; i < node->voice_count; i++) {
                node->voice[i]->sync &= 0xFFFFFBFF;
                AXSetVoiceVe(node->voice[i], &ve);
            }
            if (active == 0) {
                u8 flags;
                node->volume_update_pending = 0;
                *pnode = node->x20;
                flags = node->flags;
                if (flags & 1) {
                    for (i = 0; i < node->voice_count; i++) {
                        AXFreeVoice(node->voice[i]);
                        hsd_SynthSFXNodes[node->voice[i]->index].x0 = 0;
                    }
                } else if ((flags & 6) == 2) {
                    node->flags = flags | 6;
                    for (i = 0; i < node->voice_count; i++) {
                        HSD_SynthSFXUpdatePitch(node);
                    }
                    if (driverPauseCallback != NULL && node->x27 == 1) {
                        driverPauseCallback(node->x0);
                    }
                }
                continue;
            }
        }
        pnode = &node->x20;
    }
    return OSRestoreInterrupts(intr);
}

void HSD_SynthSFXUpdateVolume(struct HSD_SynthSFXNode* node)
{
    bool enabled = OSDisableInterrupts();
    if (!node->volume_update_pending && !(node->flags & 8)) {
        node->volume_update_pending = true;
        node->x20 = HSD_Synth_804D774C;
        HSD_Synth_804D774C = node;
    }
    OSRestoreInterrupts(enabled);
}

static u8 lbl_8040806C[] = {
    0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x02, 0x02, 0x03, 0x03, 0x04, 0x04,
    0x05, 0x05, 0x06, 0x06, 0x07, 0x07, 0x08, 0x08, 0x09, 0x09, 0x0A, 0x0A,
    0x0B, 0x0B, 0x0C, 0x0C, 0x0D, 0x0D, 0x0E, 0x0E, 0x0F, 0x0F, 0x10, 0x10,
    0x11, 0x11, 0x12, 0x12, 0x13, 0x13, 0x14, 0x14, 0x15, 0x15, 0x16, 0x16,
    0x16, 0x17, 0x17, 0x17, 0x17, 0x18, 0x18, 0x18, 0x18, 0x19, 0x19, 0x19,
    0x19, 0x19, 0x1A, 0x1A, 0x1A, 0x1A, 0x1A, 0x1A, 0x1B, 0x1B, 0x1B, 0x1B,
    0x1B, 0x1B, 0x1B, 0x1C, 0x1C, 0x1C, 0x1C, 0x1C, 0x1C, 0x1C, 0x1C, 0x1D,
    0x1D, 0x1D, 0x1D, 0x1D, 0x1D, 0x1D, 0x1D, 0x1D, 0x1E, 0x1E, 0x1E, 0x1E,
    0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F,
    0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F,
    0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F,
};

static inline void my_memzero(void* dst_raw, size_t size)
{
    int i;
    int* dst = dst_raw;
    for (i = 0; i < size; i += 4) {
        *dst++ = 0;
    }
}

void HSD_SynthSFXUpdateMix(struct HSD_SynthSFXNode* node, int interpolate)
{
    int i;
    int shiftL;
    int shiftR;

    f32 l;
    f32 r;

    if (HSD_Synth_804D7754 != 0) {
        l = 32767.0F *
            sqrtf_accurate(0.003921569F * (0xFF - node->user_vol[1].x8_u.x8));
        r = 32767.0F *
            sqrtf_accurate(0.003921569F * node->user_vol[1].x8_u.x8);
    } else {
        l = 23169.768F;
        r = 23169.768F;
    }
    if (node->voice_count == 1) {
        lbl_80407FB4.vL = l * node->x44;
        lbl_80407FB4.vR = r * node->x44;
        lbl_80407FB4.vAuxAL = l * node->x48;
        lbl_80407FB4.vAuxAR = r * node->x48;
        lbl_80407FB4.vAuxBL = l * node->x4C;
        lbl_80407FB4.vAuxBR = r * node->x4C;
        AXSetVoiceMix(node->voice[0], &lbl_80407FB4);
    } else if (HSD_Synth_804D7754 != 0) {
        lbl_80407FB4.vL = l * node->x44;
        lbl_80407FB4.vAuxAL = l * node->x48;
        lbl_80407FB4.vAuxBL = l * node->x4C;
        AXSetVoiceMix(node->voice[0], &lbl_80407FB4);
        lbl_80407FB4.vAuxBL = 0;
        lbl_80407FB4.vAuxAL = 0;
        lbl_80407FB4.vL = 0;
        lbl_80407FB4.vR = r * node->x44;
        lbl_80407FB4.vAuxAR = r * node->x48;
        lbl_80407FB4.vAuxBR = r * node->x4C;
        AXSetVoiceMix(node->voice[1], &lbl_80407FB4);
    } else {
        l /= 2;
        lbl_80407FB4.vL = l * node->x44;
        lbl_80407FB4.vR = l * node->x44;
        lbl_80407FB4.vAuxAL = l * node->x48;
        lbl_80407FB4.vAuxAR = l * node->x48;
        lbl_80407FB4.vAuxBL = l * node->x4C;
        lbl_80407FB4.vAuxBR = l * node->x4C;
        AXSetVoiceMix(node->voice[0], &lbl_80407FB4);
        AXSetVoiceMix(node->voice[1], &lbl_80407FB4);
    }

    my_memzero(&lbl_80407FB4, sizeof(lbl_80407FB4));

    shiftL = 0;
    shiftR = 0;
    if (HSD_Synth_804D7754 != 0) {
        if (node->user_vol[1].x8_u.x8 < 0x80) {
            shiftL = lbl_8040806C[0x7F - node->user_vol[1].x8_u.x8];
        } else {
            shiftR = lbl_8040806C[node->user_vol[1].x8_u.x8 - 0x80];
        }
    }
    for (i = 0; i < node->voice_count; i++) {
        if (shiftL != 0 || shiftR != 0 || node->voice[0]->pb.itd.flag == 1) {
            if (node->voice[i]->pb.itd.flag == 0 ||
                (node->voice[i]->sync & 0x20))
            {
                AXSetVoiceItdOn(node->voice[i]);
                if (interpolate == 0) {
                    node->voice[i]->pb.itd.shiftR = shiftR;
                    node->voice[i]->pb.itd.shiftL = shiftL;
                }
                node->voice[i]->pb.itd.targetShiftR = shiftR;
                node->voice[i]->pb.itd.targetShiftL = shiftL;
            } else {
                AXSetVoiceItdTarget(node->voice[i], shiftL, shiftR);
            }
        }
    }
}

static inline void updateAllVolume(u32 mask)
{
    int i;
    HSD_Synth_804D7758 |= mask;
    for (i = 0; i < 0x40; i++) {
        struct HSD_SynthSFXNode* node = &hsd_SynthSFXNodes[i];
        if (node->x0 > 0 && ((1 << node->xB) & mask)) {
            HSD_SynthSFXUpdateVolume(node);
        }
    }
}

void HSD_SynthSFXUpdateAllVolume(int vol, u16 fade_frames, int channel)
{
    voicelist_1784[channel].x1788 = 1 / 255.0F * vol;
    if (voicelist_1784[channel].x1784 != voicelist_1784[channel].x1788) {
        voicelist_1784[channel].x178C = fade_frames;
        updateAllVolume(1 << channel);
    }
}

void HSD_SynthSFXSetDriverInactivatedCallback(UNK_T callback)
{
    driverInactivatedCallback = callback;
}

void HSD_SynthSFXSetDriverMasterClockCallback(UNK_T callback)
{
    driverMasterClockCallback = callback;
}

void HSD_SynthSFXSetDriverPauseCallback(void (*callback)(s32))
{
    driverPauseCallback = callback;
}

void HSD_SynthCallback(void)
{
    int i;
    int j;
    bool enabled;
    int base;
    PAD_STACK(0x8);

    base = HSD_Synth_804D775C % 8 * 8;

    enabled = OSDisableInterrupts();

    while (HSD_Synth_804D7720-- > 0) {
        if (voicelist[HSD_Synth_804D7720] != 0) {
            AXFreeVoice(voicelist[HSD_Synth_804D7720]);
        }
    }
    HSD_Synth_804D7720 = 0;

    for (i = 0; i < 8; i++) {
        struct HSD_SynthSFXNode* node = &hsd_SynthSFXNodes[base + i];
        if (node->x0 > 0) {
            if (!(node->flags & 8) && node->voice[0]->pb.state == 0 &&
                (node->voice_count == 1 || node->voice[1]->pb.state == 0))
            {
                HSD_SynthSFXStopNode(node);
            }
        }
    }

    HSD_SynthSFXVolumeEnvelope();

    if (driverMasterClockCallback != NULL) {
        driverMasterClockCallback(HSD_Synth_804D775C);
    }

    HSD_SynthPStreamMasterClockCallback();
    HSD_Synth_804D775C++;
    OSRestoreInterrupts(enabled);
}

void HSD_SynthResetStreamCounters(int result, uintptr_t args, void* buf,
                                  bool b)
{
    HSD_Synth_804D776C = HSD_Synth_804D7768;
    HSD_Synth_804D7778 = 0;
}

#ifdef TARGET_PC
/// Converts a block header, just read big-endian into pstHakoHeader[idx]: the
/// block size, the last address and the next header's file offset, then the
/// ADPCM loop state of each channel.
static void HakoHeaderSwap(int idx)
{
    struct pstHakoHeader_t* h = &pstHakoHeader[idx];

    h->x0 = be32(&h->x0);
    h->x4 = be32(&h->x4);
    h->x8 = be32(&h->x8);
    swap16s(h->pad, h->pad, 8);
}
#endif

void HSD_SynthPStreamHakoHeaderCallback(int dcReq, uintptr_t src, void* buf,
                                        bool cancelflag)
{
#ifdef TARGET_PC
    HakoHeaderSwap(HSD_Synth_804D7768);
#endif
    HSD_DevComRequest(HSD_Synth_804D7764, src,
                      HSD_Synth_804D7780 + (HSD_Synth_804D7768 << 16),
                      pstHakoHeader[HSD_Synth_804D7768].x0, 0x23, 0,
                      HSD_SynthResetStreamCounters, 0);
}

static inline void HSD_SynthPStreamMasterClockCallback_inline(u32 pos)
{
    BOOL intr;
    s32 src;

    if ((s32) ((HSD_Synth_804D776C + 1) % 3) != pos) {
        intr = OSDisableInterrupts();
        if (HSD_Synth_804D7778 != 0 ||
            HSD_Synth_804D7768 != HSD_Synth_804D776C)
        {
            OSRestoreInterrupts(intr);
            return;
        }
        if (getNode(HSD_Synth_804D7760) != NULL) {
            src = pstHakoHeader[HSD_Synth_804D776C].x8;
            if (src == -1) {
                HSD_Synth_804D776C = (HSD_Synth_804D776C + 1) % 3;
            } else {
                HSD_Synth_804D7768 = (HSD_Synth_804D776C + 1) % 3;
                HSD_Synth_804D7778 = 1;
                HSD_DevComRequest(
                    HSD_Synth_804D7764, src,
                    (uintptr_t) &pstHakoHeader[HSD_Synth_804D7768], 0x20, 0x21,
                    0, HSD_SynthPStreamHakoHeaderCallback, src + 0x20);
            }
        }
        OSRestoreInterrupts(intr);
    }
}

void HSD_SynthPStreamMasterClockCallback(void)
{
    struct HSD_SynthSFXNode* node = getNode(HSD_Synth_804D7760);
    u32 pos;
    s32 i;

    if (node == NULL) {
        return;
    }
    if (node->flags & 8) {
        return;
    }
#ifdef TARGET_PC
    pos = (voice_addr(node->voice[0]) - HSD_Synth_804D7780 * 2) >> 0x11;
#else
    pos = (*(u32*) ((u8*) node->voice[0] + 0x1B2) - HSD_Synth_804D7780 * 2) >>
          0x11;
#endif
    if (pos != HSD_Synth_804D7774) {
        HSD_Synth_804D7774 = pos;
        for (i = 0; i < node->voice_count; i++) {
            AXSetVoiceEndAddr(
                node->voice[i],
                (HSD_Synth_804D7780 + (HSD_Synth_804D7774 << 0x10)) * 2 +
                    i * pstHakoHeader[HSD_Synth_804D7774].x0 +
                    pstHakoHeader[HSD_Synth_804D7774].x4);
        }
    }
    if (pos == HSD_Synth_804D7770 && pos != HSD_Synth_804D776C) {
        if ((u32) pstHakoHeader[HSD_Synth_804D7770].x8 == -1U) {
            HSD_Synth_804D7770 = (HSD_Synth_804D7770 + 1) % 3;
            for (i = 0; i < node->voice_count; i++) {
                AXSetVoiceLoop(node->voice[i], 0);
                AXSetVoiceLoopAddr(node->voice[i], HSD_Synth_804D7784);
            }
        } else {
            HSD_Synth_804D7770 = (HSD_Synth_804D7770 + 1) % 3;
            for (i = 0; i < node->voice_count; i++) {
                AXSetVoiceLoopAddr(
                    node->voice[i],
                    (HSD_Synth_804D7780 + (HSD_Synth_804D7770 << 0x10)) * 2 +
                        i * pstHakoHeader[HSD_Synth_804D7770].x0 + 2);
                AXSetVoiceAdpcmLoop(
                    node->voice[i],
                    (AXPBADPCMLOOP*) ((u32*) &pstHakoHeader
                                          [HSD_Synth_804D7770] +
                                      (i * 2 + 3)));
            }
        }
    }
    HSD_SynthPStreamMasterClockCallback_inline(pos);
}

void HSD_SynthPStreamFirstHakoDataCallback(void)
{
    AXPBVE ve;
    int i;
    bool enabled;
    struct HSD_SynthSFXNode* node;

    PAD_STACK(0x10);

    node = getNode(HSD_Synth_804D7760);
    if (node != NULL) {
        if (!(node->flags & 2)) {
            ve.currentVolume =
                (32767.0F *
                 (node->user_vol[0].x8_u.x8_float *
                  (node->unk28 *
                   (HSD_Synth_804D6030 * voicelist_1784[node->xB].x1784))));
        } else {
            ve.currentVolume = 0;
        }
        ve.currentDelta = 0;
        node->x24 = ve.currentVolume;
        for (i = 0; i < node->voice_count; i++) {
            AXSetVoiceVe(node->voice[i], &ve);
            if (node->flags & 4) {
                SET_SRC_RATIO(0);
            } else {
                SET_SRC_RATIO((u32) (65536.0F * (node->x14 * node->x18[0] *
                                                 node->x18[1])));
            }
            AXSetVoiceSrc(node->voice[i], &HSD_Synth_80407FD8);
            AXSetVoiceCurrentAddr(
                node->voice[i],
                (HSD_Synth_804D7780 + (HSD_Synth_804D7768 << 16)) * 2 +
                    i * pstHakoHeader[HSD_Synth_804D7768].x0 + 2);
            AXSetVoiceEndAddr(
                node->voice[i],
                (HSD_Synth_804D7780 + (HSD_Synth_804D7768 << 16)) * 2 +
                    i * pstHakoHeader[HSD_Synth_804D7768].x0 +
                    pstHakoHeader[HSD_Synth_804D7768].x4);
            AXSetVoiceLoopAddr(
                node->voice[i],
                (HSD_Synth_804D7780 + (HSD_Synth_804D7768 << 16)) * 2 +
                    i * pstHakoHeader[HSD_Synth_804D7768].x0 + 2);
            AXSetVoiceState(node->voice[i], 1);
        }
        node->flags &= ~8;
        enabled = OSDisableInterrupts();
        if (!node->volume_update_pending && !(node->flags & 8)) {
            node->volume_update_pending = 1;
            node->x20 = HSD_Synth_804D774C;
            HSD_Synth_804D774C = node;
        }
        OSRestoreInterrupts(enabled);
        HSD_SynthSFXUpdateMix(node, 0);
        HSD_Synth_804D7778 = 0;
    } else {
        HSD_Synth_804D7778 = 0;
    }
}

void HSD_SynthPStreamFirstHakoHeaderCallback(int dcReq, uintptr_t args,
                                             void* buf, bool cancelflag)
{
#ifdef TARGET_PC
    HakoHeaderSwap(HSD_Synth_804D7768);
#endif
    HSD_DevComRequest(
        HSD_Synth_804D7764, 0xA0,
        HSD_Synth_804D7780 + (HSD_Synth_804D7768 << 16),
        pstHakoHeader[HSD_Synth_804D7768].x0, 0x23, 0,
        (HSD_DevComCallback) HSD_SynthPStreamFirstHakoDataCallback, 0);
}

void HSD_SynthPStreamHeaderCallback(int arg0, uintptr_t arg1, void* arg2,
                                    bool cancelflag)
{
    u32* entry = arg2;
    struct HSD_SynthSFXNode* node;
    int i;

    node = getNode(HSD_Synth_804D7760);
    if (node != NULL) {
#ifdef TARGET_PC
        // The stream's header: "\x20HALPST\0", the sample rate, the channel
        // count, then an AX address block and ADPCM block for each channel
        entry[2] = be32(&entry[2]);
        entry[3] = be32(&entry[3]);
        swap16s(&entry[4], &entry[4], 2 * 28);
#endif
        node->voice_count = entry[3];
        if (node->voice_count == 2) {
            node->voice[1] = AXAcquireVoice(0x1D, dropcallback, 0);
            HSD_ASSERTMSG(0x5CF, node->voice[1], "entry->voice[1]");
        }
        node->x14 = 0.00003125f * (f32) entry[2];
        for (i = 0; i < node->voice_count; i++) {
            SET_SRC_RATIO((u32) (65536.0f * node->x14));
            AXSetVoiceAddr(node->voice[i], (AXPBADDR*) &entry[i * 14 + 4]);
            AXSetVoiceAdpcm(node->voice[i], (AXPBADPCM*) &entry[i * 14 + 8]);
        }
        HSD_Synth_804D7774 = (HSD_Synth_804D7774 + 2) % 3;
        HSD_Synth_804D776C = HSD_Synth_804D7770 = HSD_Synth_804D7768 =
            HSD_Synth_804D7774;
        HSD_DevComRequest(HSD_Synth_804D7764, 0x80,
                          (uintptr_t) &pstHakoHeader[HSD_Synth_804D7768], 0x20,
                          0x21, 0, HSD_SynthPStreamFirstHakoHeaderCallback, 0);
    } else {
        HSD_Synth_804D7778 = 0;
    }
}

static inline void HSD_SynthPStreamStart_inline(void)
{
    struct HSD_SynthSFXNode* node = getNode(HSD_Synth_804D7760);
    int i;
    int saved_interrupts;

    if (!node) {
        return;
    }

    if (node->flags & 8) {
        HSD_SynthSFXStopNode(node);
    } else if (!(node->flags & 1)) {
        node->flags |= 1;
        saved_interrupts = OSDisableInterrupts();
        if (node->volume_update_pending == 0 && !(node->flags & 8)) {
            node->volume_update_pending = 1;
            node->x20 = HSD_Synth_804D774C;
            HSD_Synth_804D774C = node;
        }
        OSRestoreInterrupts(saved_interrupts);
        for (i = 0; i < node->voice_count; i++) {
            AXSetVoicePriority(node->voice[i], 1);
        }
    }
}

int HSD_SynthPStreamStart(int entrynum, u8 vol, u8 vol2, int channel)
{
    bool enabled;

    struct HSD_SynthSFXNode* voice_node;
    int idx;
    AXVPB* voice;

    PAD_STACK(8);

    do {
#ifdef TARGET_PC
        // A stream still loading its first header clears this from a disc
        // read's completion, which runs when interrupts are re-enabled
        OSRestoreInterrupts(OSDisableInterrupts());
#endif
    } while (HSD_Synth_804D7778 != 0);

    HSD_Synth_804D7778 = 1;
    enabled = OSDisableInterrupts();

    if (getNode(HSD_Synth_804D7760) != NULL) {
        HSD_SynthPStreamStart_inline();
    }
    HSD_Synth_804D7764 = entrynum;
    voice = AXAcquireVoice(0x1D, dropcallback, 0);
    idx = voice->index;
    voice_node = &hsd_SynthSFXNodes[idx];
    HSD_Synth_804D7750 += 0x40;
    if (HSD_Synth_804D7750 < 0) {
        HSD_Synth_804D7750 = 0x40;
    }
    voice_node->x27 = 2;
    voice_node->x0 = HSD_Synth_804D7760 = HSD_Synth_804D7750 + idx;
    voice_node->sfx_id = 0;
    voice_node->flags = 8;
    voice_node->voice_count = 1;
    voice_node->xB = (u8) channel;
    voice_node->voice[0] = voice;
    voice_node->x18[0] = 1.0F;
    voice_node->x18[1] = 1.0F;
    voice_node->unk28 = 0.003921569F * vol;
    voice_node->user_vol[0].volume = 0.003921569F * vol;
    voice_node->user_vol[0].x4 = 0;
    voice_node->user_vol[0].x8_u.x8_float = 0.003921569F * vol2;
    voice_node->user_vol[1].volume = 0.003921569F * vol2;
    voice_node->user_vol[1].x4 = 0;
    voice_node->user_vol[1].x8_u.x8 = 0x80;
    voice_node->x44 = 1.0F;
    voice_node->x48 = 0.0F;
    voice_node->x4C = 0.0F;
    HSD_DevComRequest(entrynum, 0, 0, 0x80, 0x22, 1,
                      HSD_SynthPStreamHeaderCallback, 0);
    OSRestoreInterrupts(enabled);
    return HSD_Synth_804D7760;
}

void HSD_SynthStreamSetVolume(f32 volume)
{
    HSD_Synth_804D6030 = volume;
    AISetStreamVolLeft(HSD_Synth_804D6030 * (f32) HSD_Synth_804D777C);
    AISetStreamVolRight(HSD_Synth_804D6030 * (f32) HSD_Synth_804D777C);
    updateAllVolume(0xFFFF);
}

void HSD_SynthInit(int dsp_size, int voices, int stream_size, int bank_size)
{
    AXInit();
    AISetDSPSampleRate(0);
    HSD_Synth_804D7784 = ARAlloc(0x500);
    HSD_DevComRequest(0, 0, HSD_Synth_804D7784, 0x500, 3, 0, 0, 0);
    HSD_Synth_804D7784 *= 2;
    hsd_SynthSFXBankHead[0] = ARAlloc(bank_size);
    AXRegisterCallback(HSD_SynthCallback);
    HSD_Synth_804D777C = 0xFF;
    AISetStreamVolLeft(HSD_Synth_804D6030 * (f32) HSD_Synth_804D777C);
    AISetStreamVolRight(HSD_Synth_804D6030 * (f32) HSD_Synth_804D777C);
    /// Loop unrolled to match original binary (loop version adds 8 bytes
    /// to stack frame due to compiler allocating space for the counter)
    voicelist_1784[0].x1784 = 1.0F;
    voicelist_1784[0].x1788 = 1.0F;
    voicelist_1784[0].x178C = 0;
    voicelist_1784[1].x1784 = 1.0F;
    voicelist_1784[1].x1788 = 1.0F;
    voicelist_1784[1].x178C = 0;
    voicelist_1784[2].x1784 = 1.0F;
    voicelist_1784[2].x1788 = 1.0F;
    voicelist_1784[2].x178C = 0;
    voicelist_1784[3].x1784 = 1.0F;
    voicelist_1784[3].x1788 = 1.0F;
    voicelist_1784[3].x178C = 0;
    voicelist_1784[4].x1784 = 1.0F;
    voicelist_1784[4].x1788 = 1.0F;
    voicelist_1784[4].x178C = 0;
    voicelist_1784[5].x1784 = 1.0F;
    voicelist_1784[5].x1788 = 1.0F;
    voicelist_1784[5].x178C = 0;
    voicelist_1784[6].x1784 = 1.0F;
    voicelist_1784[6].x1788 = 1.0F;
    voicelist_1784[6].x178C = 0;
    voicelist_1784[7].x1784 = 1.0F;
    voicelist_1784[7].x1788 = 1.0F;
    voicelist_1784[7].x178C = 0;
    voicelist_1784[8].x1784 = 1.0F;
    voicelist_1784[8].x1788 = 1.0F;
    voicelist_1784[8].x178C = 0;
    voicelist_1784[9].x1784 = 1.0F;
    voicelist_1784[9].x1788 = 1.0F;
    voicelist_1784[9].x178C = 0;
    voicelist_1784[10].x1784 = 1.0F;
    voicelist_1784[10].x1788 = 1.0F;
    voicelist_1784[10].x178C = 0;
    voicelist_1784[11].x1784 = 1.0F;
    voicelist_1784[11].x1788 = 1.0F;
    voicelist_1784[11].x178C = 0;
    voicelist_1784[12].x1784 = 1.0F;
    voicelist_1784[12].x1788 = 1.0F;
    voicelist_1784[12].x178C = 0;
    voicelist_1784[13].x1784 = 1.0F;
    voicelist_1784[13].x1788 = 1.0F;
    voicelist_1784[13].x178C = 0;
    voicelist_1784[14].x1784 = 1.0F;
    voicelist_1784[14].x1788 = 1.0F;
    voicelist_1784[14].x178C = 0;
    voicelist_1784[15].x1784 = 1.0F;
    voicelist_1784[15].x1788 = 1.0F;
    voicelist_1784[15].x178C = 0;
    hsd_SynthSFXBankAREnd = hsd_SynthSFXBankHead[0] + bank_size;
    HSD_Synth_804D7780 = ARAlloc(0x30000);
    HSD_Synth_804D7754 = OSGetSoundMode();
}

/// @remarks Nothing in the DOL references this; it is recovered from the tail
/// of this TU's `.data`.
static u8 HSD_Synth_804080FC[0x44] = { 0 };
