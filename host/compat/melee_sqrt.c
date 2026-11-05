/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The console's square roots, bit for bit (host/compat/melee_math.h maps the
 * game's names to these).
 *
 * The Gekko's frsqrte estimates 1/sqrt(x) from a table; aurora's frsqrte
 * reproduces it exactly. The game's sqrtf (MSL/math_ppc.h, inlined everywhere
 * it is called) refines that estimate with three Newton steps in double
 * precision, as the console compiles them:
 *
 *     gg = g * g;  h = 0.5 * g;  g = h * (3.0 - x * gg)
 *
 * with 3.0 - x * gg one fnmsub, rounded once, and returns (float) (x * g).
 * That isn't always the correctly rounded square root, so the C library's
 * sqrtf can differ from the console's in the last bit.
 */
#include <dolphin/ppc_math.h>

#include <math.h>

double melee_frsqrte(double x)
{
    return frsqrte(x);
}

static float refine(float x, int steps)
{
    if (!(x > 0.0f)) {
        return x;
    }
    const double xd = x;
    double g = frsqrte(xd);
    for (int i = 0; i < steps; i++) {
        const double gg = g * g;
        const double h = 0.5 * g;
        g = h * fma(-xd, gg, 3.0);
    }
    return (float) (xd * g);
}

float melee_sqrtf(float x)
{
    return refine(x, 3);
}

/* MSL/math_ppc.h's sqrtf_accurate: one more step */
float melee_sqrtf_accurate(float x)
{
    return refine(x, 4);
}
