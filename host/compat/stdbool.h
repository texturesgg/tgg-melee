/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The game's bool, first on its include path: an int, as in MSL's
 * stdbool.h. A C compiler's own makes bool a one-byte _Bool that stores
 * every nonzero value as 1, which moves the fields after it and changes
 * what code that stores small numbers in a bool reads back.
 */
#ifndef TGG_COMPAT_STDBOOL_H
#define TGG_COMPAT_STDBOOL_H

#undef bool
#define bool int
#define true 1
#define false 0
#define __bool_true_false_are_defined 1

#endif
