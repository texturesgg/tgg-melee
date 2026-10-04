#ifndef GALE01_219530
#define GALE01_219530

#include <Runtime/platform.h>

#include <melee/gr/forward.h>
#include <sysdolphin/baselib/forward.h>

/// The coin-spawning parameters: the item kind grFigureGet_802196F0 starts
/// from and the random extra it adds, and grFigureGet_80219898's spawn
/// limit, x range and the y offset it spawns above the camera bounds.
typedef struct grFigureGet_Data {
    s32 x0;
    s32 x4;
    s32 x8;
    f32 xC;
    f32 x10;
    f32 x14;
} grFigureGet_Params;

/* 219C34 */ void grFigureGet_80219C34(HSD_GObj*);
/* 219C50 */ bool grFigureGet_80219C50(HSD_GObj*);
/* 3E7D34 */ extern StageData grFigureGet_StageData;

#endif
