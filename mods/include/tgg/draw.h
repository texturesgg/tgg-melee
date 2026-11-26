/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Drawing over the game: rectangles and other shapes, text in the game's own font, and
 * images from the game's own files, on top of every scene.
 *
 *     static void on_hud(void)
 *     {
 *         tgg_draw_rect(20, 20, 200, 40, TGG_RGBA(0, 0, 0, 160));
 *         tgg_draw_text(30, 26, 28, TGG_RGBA(255, 255, 255, 255), TGG_ALIGN_LEFT, "Hello");
 *     }
 *     TGG_ON(hud_draw, on_hud);
 *
 * Coordinates are the game's screen, 640 by 480 with (0, 0) at the top left,
 * in every window size. A window wider than 4:3 shows more on both sides:
 * tgg_draw_bounds says how much. Draw calls work only inside the hud_draw
 * event and a screen's draw function (tgg/screen.h); anywhere else they do
 * nothing and the log says so once. Drawing never touches the game's state,
 * so it is free for rollback and netplay.
 *
 * Docs: https://textures.gg/docs/mods/latest/guides/hud
 */
#ifndef TGG_DRAW_H
#define TGG_DRAW_H

#include "tgg/gen/handles.h"
#include "tgg/mod.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** A color, 0 to 255 per channel; alpha 255 is opaque. GXColor's layout. */
typedef struct tgg_color {
    uint8_t r, g, b, a;
} tgg_color;

#define TGG_RGBA(r, g, b, a) ((tgg_color) { (uint8_t) (r), (uint8_t) (g), (uint8_t) (b), (uint8_t) (a) })

/** A rectangle in screen coordinates. */
typedef struct tgg_rect {
    float x, y, w, h;
} tgg_rect;

/** Where text goes relative to its x. */
enum {
    TGG_ALIGN_LEFT = 0,
    TGG_ALIGN_CENTER = 1,
    TGG_ALIGN_RIGHT = 2,
};

/**
 * The part of the screen the player sees, in the game's 640 by 480
 * coordinates: (0, 0, 640, 480) in a 4:3 window, and wider on both sides in a
 * wider one (x below 0 and past 640). Lay out against it to use a widescreen
 * window's edges; anything kept inside 0 to 640 is seen in every window.
 * See https://textures.gg/docs/mods/latest/guides/hud#screen-coordinates
 */
tgg_rect tgg_draw_bounds(void);

/** Fills a rectangle; alpha below 255 blends with what's under it. */
void tgg_draw_rect(float x, float y, float w, float h, tgg_color color);

/**
 * Draws one line of text in the game's font (the one its menus and HUD use).
 * `size` is the line's height in screen units (the menus' text is about 20 to
 * 30); `y` is the line's top. Characters the font has no glyph for are left
 * out. Returns the width drawn.
 * See https://textures.gg/docs/mods/latest/guides/hud#text
 */
float tgg_draw_text(float x, float y, float size, tgg_color color, int align, const char* text);

/** The width `text` takes at `size`, without drawing it. Works anywhere. */
float tgg_draw_text_width(float size, const char* text);

/** Like tgg_draw_text_fit, but keeps the end of `text` and cuts its start (".../Slippi/2026-08"): for paths. */
void tgg_draw_text_fit_end(char* out, int cap, float size, float width, const char* text);

/**
 * Text cut to fit `width`: the longest start of `text` that fits, with "..."
 * when it was cut, written to `out` (`cap` bytes). Works anywhere.
 */
void tgg_draw_text_fit(char* out, int cap, float size, float width, const char* text);

/**
 * Limits the drawing that follows to a rectangle (a scrolling list, say);
 * NULL draws everywhere again. Set it back to NULL when done: a clip lasts
 * until the frame's drawing ends.
 */
void tgg_draw_clip(const tgg_rect* rect);

/**
 * Where a point in the stage's world (a fighter's `tgg_fighter_x` and
 * `tgg_fighter_y`) is on the screen, in the coordinates drawing uses: `sx` and `sy` get it, and
 * the result is nonzero when it's inside the camera's view. Outside a match
 * there's no stage camera: both get 0 and the result is 0.
 */
int tgg_draw_world_to_screen(float x, float y, float* sx, float* sy);

/** The limits on shapes: how many a mod draws in a frame, and a polygon's points. */
enum {
    TGG_DRAW_MAX_SHAPES = 2000,
    TGG_DRAW_MAX_POINTS = 64,
};

/**
 * Draws a straight line from (x0, y0) to (x1, y1), `width` across. Every
 * shape, rectangles included, counts toward the TGG_DRAW_MAX_SHAPES a mod
 * draws in a frame; past that the rest aren't drawn and the log says so once.
 * See https://textures.gg/docs/mods/latest/guides/hud#shapes
 */
void tgg_draw_line(float x0, float y0, float x1, float y1, float width, tgg_color color);

/** Fills the triangle with corners (x0, y0), (x1, y1) and (x2, y2). */
void tgg_draw_triangle(float x0, float y0, float x1, float y1, float x2, float y2, tgg_color color);

/**
 * Fills a convex polygon. `points` holds its corners in order as x, y pairs,
 * and `count` says how many corners: 3 to TGG_DRAW_MAX_POINTS. A polygon that
 * isn't convex comes out wrong (it's filled as triangles from the first corner).
 */
void tgg_draw_polygon(const float* points, int count, tgg_color color);

/**
 * Draws a polygon's outline, `width` across and centered on its edges, the
 * last corner joined back to the first. Any shape works, convex or not.
 */
void tgg_draw_polygon_outline(const float* points, int count, float width, tgg_color color);

/** Draws a rectangle's outline, `width` across, inside the rectangle. */
void tgg_draw_rect_outline(float x, float y, float w, float h, float width, tgg_color color);

/** Fills a circle around (x, y). */
void tgg_draw_circle(float x, float y, float radius, tgg_color color);

/** Draws a circle's outline, `width` across and centered on the circle. */
void tgg_draw_circle_outline(float x, float y, float radius, float width, tgg_color color);

/**
 * Draws a line between two points in the stage's world (like
 * tgg_draw_world_to_screen's), `width` across on the screen. Draws nothing
 * outside a match.
 */
void tgg_draw_world_line(float x0, float y0, float x1, float y1, float width, tgg_color color);

/**
 * Draws the outline of a box in the stage's world, from corner (x0, y0) to
 * corner (x1, y1) (around a fighter, or the blast zones), `width` across on
 * the screen. Draws nothing outside a match.
 */
void tgg_draw_world_box(float x0, float y0, float x1, float y1, float width, tgg_color color);

/**
 * Tints a fighter's model on the next frame drawn, as the game's hit and
 * invincibility flashes do: `color`'s alpha blends `color`'s RGB over the
 * model (alpha 0 leaves it alone). Does not touch the simulation, so display
 * mods can use it online. Call it from hud_draw or frame while the flash
 * lasts; it clears after the next scene is drawn.
 */
void tgg_draw_fighter_tint(tgg_fighter fighter, tgg_color color);

/** An image from the game's files, which the port loads and keeps. */
typedef struct tgg_image tgg_image;

/**
 * The stock icon of a fighter in a costume, as the game's HUD shows it:
 * `character` is its content id ("melee/fox") and `costume` its color, 0 to
 * 5. NULL when the game has none.
 * Works anywhere; the first call for an image reads it from the disc.
 */
const tgg_image* tgg_image_stock_icon(const char* character, int costume);

/**
 * A stage's icon from the stage select (the picture on its button, 64 by
 * 56), by its content id ("melee/battlefield"), or NULL for a stage the stage
 * select doesn't show.
 */
const tgg_image* tgg_image_stage(const char* stage);

/**
 * A stage's name as the stage select shows it under the grid, as an image
 * (white letters, 224 by 56), by its content id, or NULL.
 */
const tgg_image* tgg_image_stage_name(const char* stage);

/**
 * A PNG from the mod's own assets/ folder (`name` is its path inside it,
 * "icons/star.png"), or NULL when it won't load: it's missing, it isn't a PNG,
 * or it's over 1024 pixels on a side. The first call reads it and the port
 * keeps it; the log says why one won't load. Mods can have 256 images and 64
 * MB of them between them. Call it from the mod's event subscribers or its
 * screen's draw function, where the port knows which mod is asking.
 */
const tgg_image* tgg_image_asset(const char* name);

/** The image's size in its own pixels. */
void tgg_image_size(const tgg_image* image, int* width, int* height);

/**
 * Draws an image stretched over a rectangle, its colors multiplied by
 * `tint` (TGG_RGBA(255, 255, 255, 255) leaves them as they are). NULL draws
 * nothing.
 */
void tgg_draw_image(const tgg_image* image, float x, float y, float w, float h, tgg_color tint);

/**
 * Plays one of the game's sound effects by its number, `id` (bank * 10000 +
 * index, as the game's sound tables count them). You only hear a sound
 * whose bank is loaded: the menu and common sounds anywhere, and in a match
 * the fighters' and the stage's. `volume` goes from 0 to 1 and `pan` from -1
 * (left) to 1 (right). The sound is only heard, it's never part of the
 * match. Up to 16 play at once, each for 10 seconds at most, and they stop
 * when their bank goes. Call it from hud_draw or a screen's draw function.
 */
void tgg_sound_play(int id, float volume, float pan);

/** The game's menu sounds, for tgg_sound_menu. */
enum {
    TGG_SOUND_BACK = 0,
    TGG_SOUND_ACCEPT = 1,
    TGG_SOUND_MOVE = 2,
    TGG_SOUND_ERROR = 3,
};

/**
 * Plays one of the game's menu sounds, as its own menus do: moving the
 * cursor, accepting, going back, or a choice that can't be made. Does
 * nothing while a match is running.
 */
void tgg_sound_menu(int sound);

#ifdef __cplusplus
}
#endif

#endif
