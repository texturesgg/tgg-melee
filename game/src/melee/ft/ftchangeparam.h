#ifndef GALE01_0CF138
#define GALE01_0CF138

#include <melee/ft/forward.h>

#include <melee/ft/types.h>

/* 0CF138 */ float ftCo_CalcYScaledKnockback(float, float, float);
/* 0CF6E8 */ void ftCo_800CF6E8(ftCo_DatAttrs*, f32);
/* 0D0CBC */ void ftCo_800D0CBC(Fighter_GObj* gobj);
/* 0D0EC8 */ float ftCo_800D0EC8(Fighter* fp);
/* 0D0FA0 */ void ftCo_800D0FA0(Fighter_GObj* gobj);
/* 0D105C */ void ftCo_800D105C(Fighter_GObj* gobj);

#ifdef TARGET_PC
/* The attributes scripts may change (TGG_ATTRIBUTE_ in mods/api/curated.json,
 * in the same order): the fighter's own value, before a metal box, a bunny
 * hood or a size change, and setting it for the rest of the match. Values are
 * held to 0 to 1000; false for an attribute that isn't one of them. */
#define PC_ATTRIBUTES 13
/* Where TGG_ATTRIBUTE_ `attr` is in ftCo_DatAttrs (a float), or -1 */
int pc_attribute_offset_of(int attr);
bool pc_attribute_get(Fighter* fp, int attr, float* value);
bool pc_attribute_set(Fighter_GObj* gobj, int attr, float value);
/* A fighter made for a match starts with the data's attributes (Fighter_Create) */
void pc_attributes_clear(Fighter* fp);
#endif

#endif
