/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The Gekko's reciprocal square root estimate, which the game's sqrtf
 * (host/compat/melee_math.h) and its own Newton loops start from. frsqrte
 * reads a table; aurora's frsqrte reproduces it bit for bit.
 */
#include <dolphin/ppc_math.h>

double melee_frsqrte(double x)
{
    return frsqrte(x);
}
