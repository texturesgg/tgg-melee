#ifndef GALE01_23749C
#define GALE01_23749C

#include <sysdolphin/baselib/forward.h>

#include <stdbool.h>

#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>

typedef struct MnName_GObj {
    /* +00 */ HSD_GObj gobj;
    /* +38 */ void* x38;
    /* +3C */ HSD_Text* text;
    /* +40 */ HSD_Text* text2;
} MnName_GObj;

/**
 * The name menu keeps 13 JObj pointers in its scratch block at +8, aliasing
 * the fake HSD_GObj's pointer fields on the console. Reach them through a
 * byte offset from the block, so the PC's wider pointers keep their own
 * slots.
 */
#define MNNAME_JOBJ_SLOTS 13
#define MNNAME_SLOT_OFF(index) (8 + (index) * sizeof(HSD_JObj*))
#define MNNAME_SLOT(gobj, index)                                              \
    (*(HSD_JObj**) ((u8*) (gobj) + MNNAME_SLOT_OFF(index)))
#define MNNAME_SLOT_ADDR(gobj, index)                                         \
    ((HSD_JObj**) ((u8*) (gobj) + MNNAME_SLOT_OFF(index)))
#define MNNAME_SCRATCH_SIZE                                                   \
    (MNNAME_SLOT_OFF(MNNAME_JOBJ_SLOTS) + 2 * sizeof(HSD_Text*))

#ifdef TARGET_PC
#define MNNAME_TEXT(g_)                                                       \
    (*(HSD_Text**) ((u8*) (g_) + MNNAME_SLOT_OFF(MNNAME_JOBJ_SLOTS)))
#define MNNAME_TEXT2(g_)                                                      \
    (*(HSD_Text**) ((u8*) (g_) +                                              \
                    MNNAME_SLOT_OFF(MNNAME_JOBJ_SLOTS) + sizeof(HSD_Text*)))
#define MNNAME_GOBJ_NEXT_GX(g_) MNNAME_SLOT(g_, 2)
#define MNNAME_GOBJ_PREV_GX(g_) MNNAME_SLOT(g_, 3)
#define MNNAME_GOBJ_PROC(g_) MNNAME_SLOT(g_, 4)
#define MNNAME_GOBJ_RENDER_CB(g_) MNNAME_SLOT(g_, 5)
#define MNNAME_GOBJ_HSD_OBJ(g_) MNNAME_SLOT(g_, 8)
#define MNNAME_GOBJ_USER_DATA(g_) MNNAME_SLOT(g_, 9)
#define MNNAME_GOBJ_REMOVE_FUNC(g_) MNNAME_SLOT(g_, 10)
#define MNNAME_GOBJ_X34(g_) MNNAME_SLOT(g_, 11)
#define MNNAME_GOBJ_X38(g_) MNNAME_SLOT(g_, 12)
#else
#define MNNAME_TEXT(g_) ((g_)->text)
#define MNNAME_TEXT2(g_) ((g_)->text2)
#define MNNAME_GOBJ_NEXT_GX(g_) ((g_)->gobj.next_gx)
#define MNNAME_GOBJ_PREV_GX(g_) ((g_)->gobj.prev_gx)
#define MNNAME_GOBJ_PROC(g_) ((g_)->gobj.proc)
#define MNNAME_GOBJ_RENDER_CB(g_) ((g_)->gobj.render_cb)
#define MNNAME_GOBJ_HSD_OBJ(g_) ((g_)->gobj.hsd_obj)
#define MNNAME_GOBJ_USER_DATA(g_) ((g_)->gobj.user_data)
#define MNNAME_GOBJ_REMOVE_FUNC(g_) ((g_)->gobj.user_data_remove_func)
#define MNNAME_GOBJ_X34(g_) ((g_)->gobj.x34_unk)
#define MNNAME_GOBJ_X38(g_) ((g_)->x38)
#endif

/* 23749C */ char* mnName_8023749C(int slot);
/* 23754C */ char* GetNameText(int slot);
/* 237594 */ int GetNameCount(void);
/* 2375EC */ bool IsNameListFull(void);
/* 237654 */ s32 CompareNameStrings(char* str, char* slot);
/* 2377A8 */ bool IsNameUnique(char* name);
/* 237834 */ void DeleteName(u8);
/* 2379BC */ bool IsNameValid(int slot);
/* 237A04 */ void CreateNameAtIndex(s32 slot);
/* 237A68 */ void mnName_SortNames(HSD_GObj*);
/* 237D94 */ u8 mnName_80237D94(s32, u8);
/* 237F78 */ void mnName_ConfirmNameDeleteInput(HSD_GObj*);
/* 23817C */ void mnName_MainInput(HSD_GObj*);
/* 238540 */ void fn_80238540(HSD_GObj* gobj);
/* 2385A0 */ void mnName_802385A0(HSD_GObj* gobj);
/* 2385D4 */ s32 mnName_GetPageCount(void);
/* 238698 */ s32 mnName_GetColumnCount(void);
/* 238754 */ void mnName_80238754(HSD_GObj* gobj);
/* 2388D4 */ HSD_JObj* mnName_802388D4(HSD_GObj* gobj, u8 index);
/* 238964 */ f32 mnName_80238964(u8 index, u8 target, u8 flag);
/* 238A04 */ void mnName_80238A04(HSD_GObj* gobj, u8 target, u8 flag);
/* 238AE0 */ void mnName_80238AE0(HSD_GObj* gobj, u8 index, u8 arg2);
/* 238C34 */ void mnName_80238C34(HSD_GObj*, u8, u8);
/* 239574 */ void fn_80239574(HSD_GObj*);
/* 239878 */ void mnName_80239878(u8, HSD_GObj*);
/* 239A24 */ void mnName_80239A24(HSD_GObj* gobj);
/* 239EBC */ void mnName_80239EBC(HSD_JObj* jobj, f32 y);
/* 239F5C */ void mnName_80239F5C(HSD_JObj* jobj, f32 x);
/* 239FFC */ void mnName_80239FFC(HSD_GObj* gobj);
/* 23A058 */ void mnName_8023A058(HSD_GObj* gobj);
/* 23A0BC */ void fn_8023A0BC(HSD_GObj*);
/* 23A290 */ void mnName_8023A290(void);
/* 23A59C */ HSD_GObj* mnName_8023A59C(u8);
/* 23A9B4 */ void mnName_8023A9B4(u8);
/* 23AC40 */ HSD_GObjProc* mnName_8023AC40(void);
/* 23B084 */ bool IsNameNotAllowed(char* name_idx);

#endif
