/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The start of the game's data and bss: linked just before the game's
 * objects (CMakeLists.txt), as game_end.c is just after, so the linker
 * places every game object's .data and .bss between the two. Rollback saves
 * and restores those ranges whole (host_state_game_ranges, state.c).
 */
char tgg_game_data_begin[16] = { 1 };
char tgg_game_bss_begin[16];

#ifdef __APPLE__
/* GCC on macOS puts a file's zero-initialized globals in __common, as the
 * marker above, and its zero-initialized statics in __bss: this marks
 * the game's start there */
static char static_bss_begin[16];

char* tgg_game_static_bss_begin(void)
{
    return static_bss_begin;
}
#endif
