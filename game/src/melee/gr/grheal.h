#ifndef GALE01_21EF38
#define GALE01_21EF38

#include <Runtime/platform.h>

#include <melee/gr/forward.h>

/// Heal's parameters: `x0` bounds the loop stageGObj0_OnInit spawns parts
/// in, and `x4` is the frame interval stageGObj1_OnInit spawns items on.
typedef struct grHeal_UnkData {
    s32 x0;
    s32 x4;
} grHeal_UnkData;

/* 3E84C4 */ extern StageData grHeal_StageData;

#endif
