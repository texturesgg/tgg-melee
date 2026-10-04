#ifndef MELEE_FT_CHARA_FTSANDBAG_TYPES_H
#define MELEE_FT_CHARA_FTSANDBAG_TYPES_H

#include <melee/ft/forward.h>

/// The sandbag's own attributes, the block #ftSb_Init_OnLoad pushes.
typedef struct _ftSandbagAttributes {
    u32 x0_pair[2];
} ftSandbagAttributes;

struct ftSandbag_FighterVars {
    char filler0[FIGHTERVARS_SIZE];
};

#endif
