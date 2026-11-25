# Drawing

A mod can draw over the game: rectangles and other shapes, text in the game's own font,
pictures from the game's files or its own, and it can play the game's sound effects. It draws
in the [`hud_draw`](events.md#hud_draw) event, or in a [screen](screens.md)'s `draw` function.
The functions are in [`tgg/draw.h`](../mods/include/tgg/draw.h).

```c
#include "tgg/draw.h"
#include "tgg/events.h"

static void on_hud(void)
{
    tgg_draw_rect(20, 20, 220, 40, TGG_RGBA(0, 0, 0, 160));
    tgg_draw_text(32, 26, 28, TGG_RGBA(255, 255, 255, 255), TGG_ALIGN_LEFT, "Hello");
}
TGG_ON(hud_draw, on_hud);
```

Drawing comes after the scene is drawn and before it's shown, every displayed frame, in every
scene: menus, matches, a paused game. What a mod draws lasts one frame, so it draws again
each frame for as long as it wants something on screen.

Drawing never touches the game's state, so it's free for rollback and netplay. It's
presentation code: decide what to draw from anything, but nothing it reads that the other
side doesn't have (the viewer's input, a file) may reach the simulation.

## Screen coordinates

Everything is in the game's screen: 640 by 480, with (0, 0) at the top left, whatever the
window's size. A window wider than 4:3 shows more on both sides, and `tgg_draw_bounds()` says
how much: `(0, 0, 640, 480)` in a 4:3 window, and something like `(-107, 0, 853, 480)` in a
16:9 one. Keep what must be seen inside 0 to 640, and use the bounds to put something at
the window's edge:

```c
const tgg_rect b = tgg_draw_bounds();
tgg_draw_text(b.x + b.w - 16, 16, 20, white, TGG_ALIGN_RIGHT, "top right, any window");
```

## Rectangles

`tgg_draw_rect(x, y, w, h, color)` fills a rectangle. Colors are `TGG_RGBA(r, g, b, a)`, 0 to
255; an alpha below 255 blends with what's under it. Later calls draw over earlier ones, and
a later mod draws over an earlier one in load order.

## Shapes

| Function | Draws |
|---|---|
| `tgg_draw_line(x0, y0, x1, y1, width, color)` | a straight line, `width` across |
| `tgg_draw_triangle(x0, y0, x1, y1, x2, y2, color)` | a filled triangle |
| `tgg_draw_polygon(points, count, color)` | a filled convex polygon: `points` holds `count` corners as x, y pairs, 3 to `TGG_DRAW_MAX_POINTS` (64) |
| `tgg_draw_circle(x, y, radius, color)` | a filled circle |
| `tgg_draw_rect_outline(x, y, w, h, width, color)` | a rectangle's outline, inside the rectangle |
| `tgg_draw_polygon_outline(points, count, width, color)` | a polygon's outline, centered on its edges; any shape, convex or not |
| `tgg_draw_circle_outline(x, y, radius, width, color)` | a circle's outline, centered on the circle |

```c
static const float arrow[] = { 300, 200, 340, 240, 300, 280 };
tgg_draw_polygon(arrow, 3, TGG_RGBA(255, 200, 0, 255));
tgg_draw_circle_outline(320, 240, 60, 3, TGG_RGBA(255, 255, 255, 180));
```

A polygon that isn't convex comes out wrong when filled (it's filled as triangles from its
first corner); its outline is fine. A width, a radius or a size of 0 or less draws nothing, and
so does a shape with a NaN or infinite number in it.

A mod draws `TGG_DRAW_MAX_SHAPES` (2000) shapes a frame at most, rectangles included. Past
that, the rest of the frame's shapes aren't drawn and the log says so once; in a script, the
call is an error at its line. Shapes are drawn together after your drawing code runs, so a few
hundred a frame cost little.

## Text

`tgg_draw_text(x, y, size, color, align, text)` draws one line in the font the game's menus
and HUD use. `size` is the line's height in screen units: the menus' text is about 20 to 30.
`y` is the line's top, and `align` (`TGG_ALIGN_LEFT`, `TGG_ALIGN_CENTER`, `TGG_ALIGN_RIGHT`)
says which side of the text `x` is. It returns the width it drew.

The font has the letters, digits and the usual punctuation; it draws punctuation the way the
game's own text does, with the full-width forms (`/` and `-` come out wide). A character
the font doesn't have is left out.

- `tgg_draw_text_width(size, text)` is the width without drawing it.
- `tgg_draw_text_fit(out, cap, size, width, text)` cuts text to fit a width, with `...` at the end.
- `tgg_draw_text_fit_end(...)` keeps the end and cuts the start, for paths:
  `.../Slippi/2026-08`.

Those three work anywhere, not only while drawing.

## Pictures from the game

The port reads these from the disc the first time a mod asks for one, into memory of its
own, and keeps them. The functions work anywhere; drawing them works where drawing does.

| Function | Picture |
|---|---|
| `tgg_image_stock_icon(character, costume)` | a fighter's stock icon, as the HUD shows it (`character` a content id such as `"melee/fox"`, `costume` 0 to 5) |
| `tgg_image_stage(stage)` | a stage's icon from the stage select, 64 by 56 (`stage` a content id such as `"melee/battlefield"`) |
| `tgg_image_stage_name(stage)` | the stage's name plate from the stage select, white letters, 224 by 56 |

Each returns `NULL` when the game has no such picture. `tgg_draw_image(image, x, y, w, h,
tint)` stretches one over a rectangle and multiplies its colors by `tint`:
`TGG_RGBA(255, 255, 255, 255)` leaves them, a lower alpha fades the picture, and a color
tints white letters (the name plates) that color. `tgg_image_size` gives its size in pixels.

## Your own pictures

`tgg_image_asset("icons/star.png")` loads a PNG from your mod's `assets/` folder, by its path
there, and keeps it. You get `NULL` when it won't load: it's missing, it isn't a PNG, it's
over 1024 pixels on a side, or the name leaves the folder (`..`, a leading `/`). The log says
which. All mods together can keep 256 images and 64 MB of them. Ask for one from your
`hud_draw` subscriber or your screen's `draw`, where the port knows which mod is asking.

## Over a fighter

`tgg_draw_world_to_screen(x, y, &sx, &sy)` turns a point in the stage (a fighter's x and y)
into screen coordinates, the same ones drawing uses. It returns 1 when the camera shows the
point and 0 when it's off screen, or when there's no match and so no stage camera:

```c
float x, y;
if (tgg_draw_world_to_screen(tgg_fighter_x(f), tgg_fighter_y(f) + 20, &x, &y)) {
    tgg_draw_text(x, y - 24, 20, white, TGG_ALIGN_CENTER, "here");
}
```

`tgg_draw_world_line(x0, y0, x1, y1, width, color)` and `tgg_draw_world_box(x0, y0, x1, y1,
width, color)` take stage points directly: a line between two, and the outline of a box from
one corner to the other. The width is on the screen. They draw nothing outside a match. With
the stage's own numbers from `tgg/stage.h`, the blast zones are one call:

```c
tgg_draw_world_box(tgg_stage_blast_zone_left(), tgg_stage_blast_zone_bottom(),
                   tgg_stage_blast_zone_right(), tgg_stage_blast_zone_top(), 3,
                   TGG_RGBA(255, 70, 60, 230));
```

`tgg_draw_fighter_tint(fighter, color)` blends `color` over a fighter's 3D model on the next
scene drawn, using the game's own material flash pass (alpha 0 leaves the model alone). It
never touches the simulation, so display mods can flash a fighter white or red online. Call it
each displayed frame from `hud_draw` or `frame` for as long as the flash lasts.

## Sounds

`tgg_sound_play(id, volume, pan)` plays one of the game's sound effects by its number
(bank * 10000 + index). `volume` goes from 0 to 1, `pan` from -1 (left) to 1 (right). You
only hear sounds whose bank is loaded: the menu and common sounds anywhere, and in a match
the fighters' and the stage's. A number that isn't there plays nothing.

The sound is only heard. It plays beside the game's own sounds but never becomes part of the
match, so rollback, replays and netplay don't see it. Up to 16 play at once (a new one
replaces the oldest), each for 10 seconds at most, and they stop when their bank is unloaded.
`tgg_sound_menu` plays the menus' own four sounds outside a match.

## Clipping

`tgg_draw_clip(&rect)` limits what follows to a rectangle, for a list that scrolls under a
header, say. `tgg_draw_clip(NULL)` lifts it. A clip lasts until the frame's drawing ends,
so set it back when done.

## Outside hud_draw

A draw call anywhere else (the `frame` event, a hook) does nothing, and the log says so once.
Draw from `hud_draw` or a screen's `draw`, and decide what to draw wherever is convenient.
