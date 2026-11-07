/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The end of the game's data and bss (game_begin.c). */
char tgg_game_data_end[16] = { 1 };
char tgg_game_bss_end[16];

#ifdef __APPLE__
static char static_bss_end[16];

char* tgg_game_static_bss_end(void)
{
    return static_bss_end;
}
#endif
