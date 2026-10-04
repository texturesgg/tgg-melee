#ifndef _SOUNDTEST_H_
#define _SOUNDTEST_H_

#include <Runtime/platform.h>

#include <melee/if/forward.h>

#include <dat_macros.h>

#include <melee/if/types.h>

struct SoundTestMenuData {
    /* 0x000 */ struct un_80304138_objalloc_t_x8 entries[11];
    /* 0x160 */ char x160[0xC];
    /* 0x16C */ char x16C[0x18];
};

/* 2FF7DC */ void un_802FF7DC(void);
/* 2FF884 */ bool un_802FF884(char*);
/* 3F9FA4 */ extern struct SoundTestMenuData un_803F9FA4;

/// A NUL-terminated name, one per sound test entry.
typedef char* SoundTestName DAT_TERMINATED(0);

/// Symbol table loaded from SmSt.dat
struct SoundTestLoadData {
    /* 0x00 */ int x0;
    /* 0x04 */ SoundTestName* x4 DAT_COUNT(x0);
    /* 0x08 */ SoundTestName* x8 DAT_EXTENT;
    /* 0x0C */ SoundTestName* xC DAT_COUNT(x10);
    /* 0x10 */ int x10;
    /* 0x14 */ int* x14 DAT_COUNT(x10);
    /* 0x18 */ int* x18 DAT_EXTENT;
    /* 0x1C */ SoundTestName* x1C DAT_EXTENT;
};

#endif
