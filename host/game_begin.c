/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The start of the game's data and bss: linked just before the game's
 * objects (CMakeLists.txt), as game_end.c is just after, so the linker
 * places every game object's .data and .bss between the two. Rollback saves
 * and restores that range whole (synctest.c).
 */
char tgg_game_data_begin[16] = { 1 };
char tgg_game_bss_begin[16];
