---
title: "Draw, image, and sound"
label: "draw"
description: "Draw shapes, text, and images over the game, tint fighters, and play local sound effects."
---

Drawing over the game: rectangles and other shapes, text in the game's own font, and images from the game's files or the mod's own, in `hud_draw` and a screen's draw function. Also the game's sound effects, heard but never part of a match. Drawing and sounds never touch the game's state.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.draw.bounds`](#bounds) | `view.luau` | The part of the screen the player sees, in the game's 640 by 480 coordinates: (0, 0, 640, 480) in a 4:3 window, and wider on both sides in... |
| [`tgg.draw.rect`](#rect) | `view.luau` | Fills a rectangle; alpha below 255 blends with what's under it. |
| [`tgg.draw.text`](#text) | `view.luau` | Draws one line of text in the game's font (the one its menus and HUD use). |
| [`tgg.draw.text_width`](#text_width) | `view.luau` | The width `text` takes at `size`, without drawing it. Works anywhere. |
| [`tgg.draw.text_fit_end`](#text_fit_end) | `view.luau` | Like tgg.draw.text_fit, but keeps the end of `text` and cuts its start (".../Slippi/2026-08"): for paths. |
| [`tgg.draw.text_fit`](#text_fit) | `view.luau` | Text cut to fit `width`: the longest start of `text` that fits, with "..." when it was cut, written to `out` (`cap` bytes). Works anywhere. |
| [`tgg.draw.clip`](#clip) | `view.luau` | Limits the drawing that follows to a rectangle (a scrolling list, say); nil draws everywhere again. |
| [`tgg.draw.world_to_screen`](#world_to_screen) | `view.luau` | Where a point in the stage's world (a fighter's `fighter.x` and `fighter.y`) is on the screen, in the coordinates drawing uses: its x and... |
| [`tgg.draw.line`](#line) | `view.luau` | Draws a straight line from (x0, y0) to (x1, y1), `width` across. |
| [`tgg.draw.triangle`](#triangle) | `view.luau` | Fills the triangle with corners (x0, y0), (x1, y1) and (x2, y2). |
| [`tgg.draw.polygon`](#polygon) | `view.luau` | Fills a convex polygon. |
| [`tgg.draw.polygon_outline`](#polygon_outline) | `view.luau` | Draws a polygon's outline, `width` across and centered on its edges, the last corner joined back to the first. |
| [`tgg.draw.rect_outline`](#rect_outline) | `view.luau` | Draws a rectangle's outline, `width` across, inside the rectangle. |
| [`tgg.draw.circle`](#circle) | `view.luau` | Fills a circle around (x, y). |
| [`tgg.draw.circle_outline`](#circle_outline) | `view.luau` | Draws a circle's outline, `width` across and centered on the circle. |
| [`tgg.draw.world_line`](#world_line) | `view.luau` | Draws a line between two points in the stage's world (like tgg.draw.world_to_screen's), `width` across on the screen. Draws nothing... |
| [`tgg.draw.world_box`](#world_box) | `view.luau` | Draws the outline of a box in the stage's world, from corner (x0, y0) to corner (x1, y1) (around a fighter, or the blast zones), `width`... |
| [`tgg.draw.fighter_tint`](#fighter_tint) | `view.luau` | Tints a fighter's model on the next frame drawn, as the game's hit and invincibility flashes do: `color`'s alpha blends `color`'s RGB over... |
| [`tgg.draw.image`](#image) | `view.luau` | Draws an image stretched over a rectangle, its colors multiplied by `tint` (TGG_RGBA(255, 255, 255, 255) leaves them as they are). |
| [`tgg.image.stock_icon`](#imagestock_icon) | `view.luau` | The stock icon of a fighter in a costume, as the game's HUD shows it: `character` is its content id ("melee/fox") and `costume` its color... |
| [`tgg.image.stage`](#imagestage) | `view.luau` | A stage's icon from the stage select (the picture on its button, 64 by 56), by its content id ("melee/battlefield"), or nil for a stage... |
| [`tgg.image.stage_name`](#imagestage_name) | `view.luau` | A stage's name as the stage select shows it under the grid, as an image (white letters, 224 by 56), by its content id, or nil. |
| [`tgg.image.asset`](#imageasset) | `view.luau` | A PNG from the mod's own assets/ folder (`name` is its path inside it, "icons/star.png"), or nil when it won't load: it's missing, it... |
| [`tgg.image.size`](#imagesize) | `view.luau` | The image's size in its own pixels. |
| [`tgg.sound.play`](#soundplay) | `view.luau` | Plays one of the game's sound effects by its number, `id` (bank * 10000 + index, as the game's sound tables count them). |
| [`tgg.sound.menu`](#soundmenu) | `view.luau` | Plays one of the game's menu sounds, as its own menus do: moving the cursor, accepting, going back, or a choice that can't be made. |

## Types

### type Color

```luau
type Color = { r: number, g: number, b: number, a: number? }
```

RGBA color with 0-255 channels. `a` defaults to 255 (opaque) when omitted.

| Field | Type | Description |
| --- | --- | --- |
| `r` | `number` | Red channel (0-255). |
| `g` | `number` | Green channel (0-255). |
| `b` | `number` | Blue channel (0-255). |
| `a` | `number?` | Alpha channel (0-255, default 255). |

### type Rect

```luau
type Rect = { x: number, y: number, w: number, h: number }
```

A rectangle in the 640x480 screen coordinate space.

| Field | Type | Description |
| --- | --- | --- |
| `x` | `number` | Left edge in 640x480 coordinates. |
| `y` | `number` | Top edge in 640x480 coordinates. |
| `w` | `number` | Width. |
| `h` | `number` | Height. |

### type Image

```luau
type Image = typeof(newproxy())
```

An opaque handle to an image loaded with `tgg.image.*`.

## Drawing

### bounds

```luau
tgg.draw.bounds(): Rect
```

`view.luau` · `read` · `present` · since `1.0` · C: `tgg_rect tgg_draw_bounds(void)`

The part of the screen the player sees, in the game's 640 by 480 coordinates: (0, 0, 640, 480) in a 4:3 window, and wider on both sides in a wider one (x below 0 and past 640). Lay out against it to use a widescreen window's edges; anything kept inside 0 to 640 is seen in every window.

### rect

```luau
tgg.draw.rect(x: number, y: number, w: number, h: number, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_rect(float x, float y, float w, float h, tgg_color color)`

Fills a rectangle; alpha below 255 blends with what's under it.

### text

```luau
tgg.draw.text(x: number, y: number, size: number, color: Color, align: number, text: string): number
```

`view.luau` · `write` · `present` · since `1.0` · C: `float tgg_draw_text(float x, float y, float size, tgg_color color, int align, const char* text)`

Draws one line of text in the game's font (the one its menus and HUD use). `size` is the line's height in screen units (the menus' text is about 20 to 30); `y` is the line's top. Characters the font has no glyph for are left out. Returns the width drawn.

### text_width

```luau
tgg.draw.text_width(size: number, text: string): number
```

`view.luau` · `read` · `present` · since `1.0` · C: `float tgg_draw_text_width(float size, const char* text)`

The width `text` takes at `size`, without drawing it. Works anywhere.

### text_fit_end

```luau
tgg.draw.text_fit_end(size: number, width: number, text: string): string
```

`view.luau` · `read` · `present` · since `1.0` · C: `void tgg_draw_text_fit_end(char* out, int cap, float size, float width, const char* text)`

Like tgg.draw.text_fit, but keeps the end of `text` and cuts its start (".../Slippi/2026-08"): for paths.

### text_fit

```luau
tgg.draw.text_fit(size: number, width: number, text: string): string
```

`view.luau` · `read` · `present` · since `1.0` · C: `void tgg_draw_text_fit(char* out, int cap, float size, float width, const char* text)`

Text cut to fit `width`: the longest start of `text` that fits, with "..." when it was cut, written to `out` (`cap` bytes). Works anywhere.

### clip

```luau
tgg.draw.clip(rect: Rect?): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_clip(const tgg_rect* rect)`

Limits the drawing that follows to a rectangle (a scrolling list, say); nil draws everywhere again. Set it back to nil when done: a clip lasts until the frame's drawing ends.

### world_to_screen

```luau
tgg.draw.world_to_screen(x: number, y: number): (number, number, boolean)
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_draw_world_to_screen(float x, float y, float* sx, float* sy)`

Where a point in the stage's world (a fighter's `fighter.x` and `fighter.y`) is on the screen, in the coordinates drawing uses: its x and y, and whether it's inside the camera's view. Outside a match there's no stage camera, so it's 0, 0, false.

### line

```luau
tgg.draw.line(x0: number, y0: number, x1: number, y1: number, width: number, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_line(float x0, float y0, float x1, float y1, float width, tgg_color color)`

Draws a straight line from (x0, y0) to (x1, y1), `width` across. Every shape, rectangles included, counts toward the tgg.draw.MAX_SHAPES a mod draws in a frame, and a shape past that is an error.

### triangle

```luau
tgg.draw.triangle(x0: number, y0: number, x1: number, y1: number, x2: number, y2: number, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_triangle(float x0, float y0, float x1, float y1, float x2, float y2, tgg_color color)`

Fills the triangle with corners (x0, y0), (x1, y1) and (x2, y2).

### polygon

```luau
tgg.draw.polygon(points: {number}, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_polygon(const float* points, int count, tgg_color color)`

Fills a convex polygon. `points` holds its corners in order as x, y pairs, `{x0, y0, x1, y1, x2, y2, ...}`: 3 to tgg.draw.MAX_POINTS corners. A polygon that isn't convex comes out wrong (it's filled as triangles from the first corner).

### polygon_outline

```luau
tgg.draw.polygon_outline(points: {number}, width: number, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_polygon_outline(const float* points, int count, float width, tgg_color color)`

Draws a polygon's outline, `width` across and centered on its edges, the last corner joined back to the first. `points` is as tgg.draw.polygon takes it. Any shape works, convex or not.

### rect_outline

```luau
tgg.draw.rect_outline(x: number, y: number, w: number, h: number, width: number, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_rect_outline(float x, float y, float w, float h, float width, tgg_color color)`

Draws a rectangle's outline, `width` across, inside the rectangle.

### circle

```luau
tgg.draw.circle(x: number, y: number, radius: number, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_circle(float x, float y, float radius, tgg_color color)`

Fills a circle around (x, y).

### circle_outline

```luau
tgg.draw.circle_outline(x: number, y: number, radius: number, width: number, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_circle_outline(float x, float y, float radius, float width, tgg_color color)`

Draws a circle's outline, `width` across and centered on the circle.

### world_line

```luau
tgg.draw.world_line(x0: number, y0: number, x1: number, y1: number, width: number, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_world_line(float x0, float y0, float x1, float y1, float width, tgg_color color)`

Draws a line between two points in the stage's world (like tgg.draw.world_to_screen's), `width` across on the screen. Draws nothing outside a match.

### world_box

```luau
tgg.draw.world_box(x0: number, y0: number, x1: number, y1: number, width: number, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_world_box(float x0, float y0, float x1, float y1, float width, tgg_color color)`

Draws the outline of a box in the stage's world, from corner (x0, y0) to corner (x1, y1) (around a fighter, or the blast zones), `width` across on the screen. Draws nothing outside a match.

### fighter_tint

```luau
tgg.draw.fighter_tint(fighter: Fighter, color: Color): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_fighter_tint(tgg_fighter fighter, tgg_color color)`

Tints a fighter's model on the next frame drawn, as the game's hit and invincibility flashes do: `color`'s alpha blends `color`'s RGB over the model (alpha 0 leaves it alone). Does not touch the simulation, so display mods can use it online. Call it from hud_draw or frame while the flash lasts; it clears after the next scene is drawn.

### image

```luau
tgg.draw.image(image: Image, x: number, y: number, w: number, h: number, tint: Color?): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_draw_image(const tgg_image* image, float x, float y, float w, float h, tgg_color tint)`

Draws an image stretched over a rectangle, its colors multiplied by `tint` (TGG_RGBA(255, 255, 255, 255) leaves them as they are). nil draws nothing.

## Images

### image.stock_icon

```luau
tgg.image.stock_icon(character: string, costume: number): Image?
```

`view.luau` · `read` · `present` · since `1.0` · C: `const tgg_image* tgg_image_stock_icon(const char* character, int costume)`

The stock icon of a fighter in a costume, as the game's HUD shows it: `character` is its content id ("melee/fox") and `costume` its color, 0 to 5. nil when the game has none. Works anywhere; the first call for an image reads it from the disc.

### image.stage

```luau
tgg.image.stage(stage: string): Image?
```

`view.luau` · `read` · `present` · since `1.0` · C: `const tgg_image* tgg_image_stage(const char* stage)`

A stage's icon from the stage select (the picture on its button, 64 by 56), by its content id ("melee/battlefield"), or nil for a stage the stage select doesn't show.

### image.stage_name

```luau
tgg.image.stage_name(stage: string): Image?
```

`view.luau` · `read` · `present` · since `1.0` · C: `const tgg_image* tgg_image_stage_name(const char* stage)`

A stage's name as the stage select shows it under the grid, as an image (white letters, 224 by 56), by its content id, or nil.

### image.asset

```luau
tgg.image.asset(name: string): Image?
```

`view.luau` · `read` · `present` · since `1.0` · C: `const tgg_image* tgg_image_asset(const char* name)`

A PNG from the mod's own assets/ folder (`name` is its path inside it, "icons/star.png"), or nil when it won't load: it's missing, it isn't a PNG, or it's over 1024 pixels on a side. The first call reads it and the port keeps it; the log says why one won't load. Mods can have 256 images and 64 MB of them between them. Call it from the mod's event subscribers or its screen's draw function, where the port knows which mod is asking.

### image.size

```luau
tgg.image.size(image: Image): (number, number)
```

`view.luau` · `read` · `present` · since `1.0` · C: `void tgg_image_size(const tgg_image* image, int* width, int* height)`

The image's size in its own pixels.

## Sound

### sound.play

```luau
tgg.sound.play(id: number, volume: number, pan: number): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_sound_play(int id, float volume, float pan)`

Plays one of the game's sound effects by its number, `id` (bank * 10000 + index, as the game's sound tables count them). You only hear a sound whose bank is loaded: the menu and common sounds anywhere, and in a match the fighters' and the stage's. `volume` goes from 0 to 1 and `pan` from -1 (left) to 1 (right). The sound is only heard, it's never part of the match. Up to 16 play at once, each for 10 seconds at most, and they stop when their bank goes. Call it from hud_draw or a screen's draw function.

### sound.menu

```luau
tgg.sound.menu(sound: number): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_sound_menu(int sound)`

Plays one of the game's menu sounds, as its own menus do: moving the cursor, accepting, going back, or a choice that can't be made. Does nothing while a match is running.
