/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The math functions the game defines itself, under C library names: the
 * game's own (powf, expf, acosf, asinf, atan2f, atanf in lb/lbtrigf.c) and
 * the console's MSL (sinf, cosf, tanf, logf, frexp in MSL/). On PC they're
 * renamed melee_*, so the executable never exports a C library name for
 * the system libraries it loads to bind to, and so the game computes with
 * the same functions, and the same bits, on every platform. sqrtf is the
 * console's too (an estimate refined by Newton steps, which isn't always the
 * correctly rounded root; host/compat/melee_sqrt.c). The C library keeps only
 * what IEEE arithmetic makes exact everywhere: sqrt, fmodf. host/compat/math.h, first on the game's include path and on mods',
 * and MSL/math.h include this.
 */
#ifndef TGG_COMPAT_MELEE_MATH_H
#define TGG_COMPAT_MELEE_MATH_H

#define powf melee_powf
#define expf melee_expf
#define acosf melee_acosf
#define asinf melee_asinf
#define atanf melee_atanf
#define atan2f melee_atan2f
#define sinf melee_sinf
#define cosf melee_cosf
#define tanf melee_tanf
#define logf melee_logf
#define frexp melee_frexp
#define sqrtf melee_sqrtf

float melee_powf(float x, float y);
float melee_expf(float x);
float melee_acosf(float x);
float melee_asinf(float x);
float melee_atanf(float x);
float melee_atan2f(float y, float x);
float melee_sinf(float x);
float melee_cosf(float x);
float melee_tanf(float x);
float melee_logf(float x);
double melee_frexp(double x, int* exponent);
float melee_sqrtf(float x);
float melee_sqrtf_accurate(float x);
double melee_frsqrte(double x);

#endif
