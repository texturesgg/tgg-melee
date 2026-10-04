#ifndef MELEE_DB_DBINIT_H
#define MELEE_DB_DBINIT_H

#include <dat_macros.h>

/// A NUL-terminated name.
typedef char* db_Name DAT_TERMINATED(0);

struct db_Setup_commonData {
    /// One per bonus: `fn_80228E54` loops `bonus < 0xD7`.
    db_Name* bonus_names DAT_COUNT(0xD7);
    /// One per motion state shown: `fn_UpdateAnimationInfo` indexes it by
    /// `Fighter::motion_id` below 0x155.
    db_Name* motionstate_names DAT_COUNT(0x155);
    /// One per animation shown: `fn_UpdateAnimationInfo` indexes it by
    /// `Fighter::anim_id` below 0x127.
    db_Name* submotion_names DAT_COUNT(0x127);
};

#endif
