/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The game's math.h, first on its include path and on mods': the C
 * library's, with the functions the game defines itself renamed. Under their
 * own names the executable would export them, and the system libraries it
 * loads (SDL, Mesa, aurora's) would bind to the game's versions. Mods build
 * with this header too, so a mod's powf is the game's.
 */
#include_next <math.h>

#ifndef TGG_COMPAT_MATH_H
#define TGG_COMPAT_MATH_H

#define powf melee_powf
#define expf melee_expf
#define acosf melee_acosf
#define asinf melee_asinf
#define atan2f melee_atan2f

float melee_powf(float x, float y);
float melee_expf(float x);
float melee_acosf(float x);
float melee_asinf(float x);
float melee_atan2f(float y, float x);

#endif
