/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The math functions the game defines itself, under C library names: the
 * game's own (powf, expf, acosf, asinf, atan2f, atanf in lb/lbtrigf.c) and
 * the console's MSL (sinf, cosf, tanf, logf, frexp in MSL/). On PC they're
 * renamed melee_*, so the executable never exports a C library name for
 * the system libraries it loads to bind to, and so the game computes with
 * the same functions, and the same bits, on every platform. sqrtf is the
 * console's too (an estimate refined by Newton steps, which isn't always the
 * correctly rounded root; host/compat/melee_sqrt.c). fmodf is the
 * console's too. The C library keeps only what IEEE arithmetic makes exact
 * everywhere: sqrt. host/compat/math.h, first on the game's include path and on mods',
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
double melee_frsqrte(double x);

/* The console's sqrtf (MSL/math_ppc.h), inlined as it is there: frsqrte's
 * estimate refined by Newton steps in double precision, each
 * (0.5 * g) * (3.0 - x * (g * g)) with the subtraction fused (fnmsub). */
static inline float melee_sqrtf_steps(float x, int steps)
{
    if (!(x > 0.0f)) {
        return x;
    }
    const double xd = x;
    double g = melee_frsqrte(xd);
    /* Written out, as the console has them */
    g = (0.5 * g) * -__builtin_fma(xd, g * g, -3.0);
    g = (0.5 * g) * -__builtin_fma(xd, g * g, -3.0);
    g = (0.5 * g) * -__builtin_fma(xd, g * g, -3.0);
    if (steps > 3) {
        g = (0.5 * g) * -__builtin_fma(xd, g * g, -3.0);
    }
    return (float) (xd * g);
}

static inline float melee_sqrtf(float x)
{
    return melee_sqrtf_steps(x, 3);
}

/* MSL/math_ppc.h's sqrtf_accurate: one more step */
static inline float melee_sqrtf_accurate(float x)
{
    return melee_sqrtf_steps(x, 4);
}

#define sqrtf melee_sqrtf

/* The console's fmodf (MSL/math.h), which isn't the exact remainder:
 * a - b * (s64) (a / b), the multiply and subtract fused (fnmsubs). */
static inline float melee_fmodf(float a, float b)
{
    if (__builtin_fabsf(b) > __builtin_fabsf(a)) {
        return a;
    }
    const long long quotient = (long long) (a / b);
    return -__builtin_fmaf(b, (float) quotient, -a);
}

#define fmodf melee_fmodf

#endif
