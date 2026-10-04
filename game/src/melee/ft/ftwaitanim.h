#ifndef GALE01_08A698
#define GALE01_08A698

#include <melee/ft/forward.h>

#include <dat_macros.h>

/// One weighted wait animation: #ftCo_8008A7A8 adds the weights `y` up to a
/// random value until it reaches one, and plays the animation `x`. The list
/// ends at `x == -1`.
typedef struct WaitStruct {
    union WaitStruct_u {
        /// Only a cast that makes `getAnimID` match; the data are integers.
        struct WaitStruct_u_p {
            int* x;
            int* y;
        } p DAT_IF(0);
        struct WaitStruct_u_i {
            int x;
            int y;
        } i DAT_IF(1);
    } u;
} WaitStruct;

/* 08A698 */ bool ftCo_8008A698(Fighter* fp);
/* 08A6D8 */ void ftCo_8008A6D8(Fighter_GObj* gobj, s32 anim_id);
/* 08A7A8 */ void ftCo_8008A7A8(Fighter_GObj* gobj, WaitStruct* arg1);
/* 3C54A8 */ extern char ftWaitAnim_803C54A8[];
/* 3C54C4 */ extern char ftWaitAnim_803C54C4[];

#endif
