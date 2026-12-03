/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host screens, Mods page, menus, and 2D drawing helpers (screen.c, mods_page.c, menu.c, draw.c). */
#ifndef TGG_HOST_UI_SUBSYS_H
#define TGG_HOST_UI_SUBSYS_H

struct tgg_image;
struct tgg_screen;

/* screen.c */
void host_screens_frame(void);
void host_screen_stop(void);
const struct tgg_screen* host_screen_by_id(const char* id);
int host_screens_leave_to(int mode);
void host_screens_draw(void);
void host_screen_leave_to_menu(void);
int host_screen_drawing_mod(void);
int host_screens_count(void);
const struct tgg_screen* host_screens_get(int index, int* mod_out);

/* mods_page.c */
const struct tgg_screen* host_mods_screen(void);

/* menu.c */
void host_menu_frame(void);

/* draw.c */
int host_glyph(int c, float* left, float* advance);
const struct tgg_image* host_image_asset(int mod, const char* name);
int host_draw_shapes_left(void);

#endif
