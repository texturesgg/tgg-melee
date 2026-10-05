/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The game's math.h, first on its include path and on mods': the C
 * library's, with the functions the game defines itself mapped to the
 * game's (melee_math.h). Mods build with it too, so a mod's sinf is the
 * game's.
 */
#include_next <math.h>

#include "melee_math.h"
