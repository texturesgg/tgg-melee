#ifndef MELEE_FT_DOBJLIST_H
#define MELEE_FT_DOBJLIST_H

#include <Runtime/platform.h>

#include <dat_macros.h>

#include <melee/ft/forward.h>
#include <sysdolphin/baselib/forward.h>

#include <dat_macros.h>

/**
 * @todo This was split out of ft/types.h to break a circular dependency with
 * fighter-specific types.h headers. Figure out a better place for it.
 */

struct DObjList {
    u32 count;
    HSD_DObj** data;
};

struct CostumeTObjList {
    /*  fp+5CC */ u32 n_costume_tobjs;
    /*  fp+5D0 */ u16* x5D0;
    /*  fp+5D4 */ HSD_TObj* costume_tobjs[5];
};

/// One group of DObj indices that #ftParts_80074B6C sets at once.
struct TempS {
    /// How many indices x4 has.
    int x0;
    u8* x4 DAT_COUNT(x0);
};

/// How #ftParts_80074B6C shows each model's parts: one per model.
struct FtPartsVisLookup {
    /// How many #TempS groups x4 has.
    int x0;
    TempS* x4 DAT_COUNT(x0);
};

struct FtPartsVis {
    /* fp+5AC */ u32 model_num;
    /* fp+5B0 */ u8 cleared[5];
    /* fp+5B8 */ FtPartsVisLookup* xC[5];
#ifdef TARGET_PC
    /// How many models `xC[4]` has lookups for: `model_num`, except for Kirby
    /// wearing Game & Watch's hat, whose lookup has the hat's one. The
    /// console read past it into the data behind; a 64-bit build can't.
    u32 xC4_model_num;
#endif
};

#endif
