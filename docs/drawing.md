# Drawing

Mods draw shapes, text, and images over any scene, tint fighter models, and play local sound effects. Draw from `hud_draw` or a [screen](screens.md)'s `draw` callback.

In Luau (`view.luau`):

```lua
--!strict
local tgg = require("@tgg")

local BG = { r = 0, g = 0, b = 0, a = 160 }
local WHITE = { r = 255, g = 255, b = 255 }

tgg.on.hud_draw(function()
	tgg.draw.rect(20, 20, 220, 40, BG)
	tgg.draw.text(32, 26, 28, WHITE, tgg.align.LEFT, "Hello")
end)
```

In C ([`tgg/draw.h`](../mods/include/tgg/draw.h)):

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

Drawing runs once per displayed frame after the scene renders, in every scene (menus, matches, pause). Calls are immediate-mode and last one frame. Because drawing is presentation-only and never touches simulation state, it is safe for rollback and netplay.

## Screen coordinates

Coordinates use the game's 640x480 space with `(0, 0)` at the top-left, regardless of window size. Wider aspect ratios expose extra space on both sides; `tgg.draw.bounds()` (`tgg_draw_bounds()`) returns the visible rect (`{ x = 0, y = 0, w = 640, h = 480 }` at 4:3, around `x = -107, w = 853` at 16:9). Keep essential UI within `0..640` and use bounds to anchor to window edges:

```lua
local b = tgg.draw.bounds()
tgg.draw.text(b.x + b.w - 16, 16, 20, WHITE, tgg.align.RIGHT, "top right")
```

## Rectangles

`tgg.draw.rect(x, y, w, h, color)` (`tgg_draw_rect`) fills a rectangle. Colors take 0..255 channels (`{ r, g, b, a? }` in Luau, defaulting `a` to 255; `TGG_RGBA(r, g, b, a)` in C). Alpha below 255 blends over existing pixels. Later calls and later-loaded mods draw on top.

## Shapes

| Luau (`tgg.draw.*`) | C (`tgg_draw_*`) | Draws |
|---|---|---|
| `line(x0, y0, x1, y1, width, color)` | `tgg_draw_line` | straight line of `width` |
| `triangle(x0, y0, x1, y1, x2, y2, color)` | `tgg_draw_triangle` | filled triangle |
| `polygon(points, color)` | `tgg_draw_polygon(pts, count, color)` | filled convex polygon (3 to 64 vertices as `{x0, y0, ...}`) |
| `circle(x, y, radius, color)` | `tgg_draw_circle` | filled circle |
| `rect_outline(x, y, w, h, width, color)` | `tgg_draw_rect_outline` | rectangle outline inside the rect |
| `polygon_outline(points, width, color)` | `tgg_draw_polygon_outline` | closed outline (convex or concave), centered on edges |
| `circle_outline(x, y, radius, width, color)` | `tgg_draw_circle_outline` | circle outline centered on radius |

Filled polygons must be convex (they fan from vertex 0); outlines work for any shape. Zero/negative sizes and NaN/infinite values draw nothing.

Each mod may draw up to `tgg.draw.MAX_SHAPES` (`TGG_DRAW_MAX_SHAPES`, 2000) shapes per frame, rectangles included. Exceeding the cap stops drawing for the frame (and raises an error in Luau).

## Text

`tgg.draw.text(x, y, size, color, align, text)` (`tgg_draw_text`) draws one line in Melee's menu/HUD font and returns the drawn width. `size` is line height in screen units (menus use ~20..30), `y` is the top edge, and `align` is `LEFT`, `CENTER`, or `RIGHT`. Missing glyphs are skipped; punctuation uses the font's full-width forms.

Measurement helpers work anywhere, not only during drawing:

- `tgg.draw.text_width(size, text)` (`tgg_draw_text_width`) returns width without drawing.
- `tgg.draw.text_fit(size, width, text)` (`tgg_draw_text_fit`) truncates the end with `...` to fit `width`.
- `tgg.draw.text_fit_end(size, width, text)` (`tgg_draw_text_fit_end`) keeps the end and trims the start (useful for paths like `.../Slippi/2026-08`).

## Pictures from the game

These load lazily from the disc and stay cached. Lookup works anywhere; drawing works in `hud_draw` or a screen's `draw`:

| Luau (`tgg.image.*`) | C (`tgg_image_*`) | Picture |
|---|---|---|
| `stock_icon(character, costume)` | `tgg_image_stock_icon` | fighter stock icon (`"melee/fox"`, costume 0..5) |
| `stage(stage)` | `tgg_image_stage` | 64x56 stage select icon (`"melee/battlefield"`) |
| `stage_name(stage)` | `tgg_image_stage_name` | 224x56 white stage name plate |

Each returns `nil` (`NULL`) if unavailable. Draw with `tgg.draw.image(img, x, y, w, h, tint)` (`tgg_draw_image`), where `tint` multiplies the image color (white leaves colors unchanged, alpha fades, and colors tint white name plates). `tgg_image_size` returns pixel dimensions in C.

## Your own pictures

`tgg.image.asset("icons/star.png")` (`tgg_image_asset`) loads and caches a PNG from your mod's `assets/` folder. It returns `nil`/`NULL` if missing, not a PNG, larger than 1024px on a side, or outside `assets/` (`..` or leading `/`). All mods share a budget of 256 images / 64 MB. Call from `hud_draw` or a screen's `draw`.

## Over a fighter

`tgg.draw.world_to_screen(x, y)` (`tgg_draw_world_to_screen`) converts stage coordinates to screen coordinates and reports whether the point is on screen (returns `sx, sy, visible` in Luau; returns `1`/`0` in C):

```lua
local sx, sy, visible = tgg.draw.world_to_screen(fighter.x, fighter.y + 20)
if visible then
	tgg.draw.text(sx, sy - 24, 20, WHITE, tgg.align.CENTER, "here")
end
```

`tgg.draw.world_line(x0, y0, x1, y1, width, color)` and `tgg.draw.world_box(x0, y0, x1, y1, width, color)` (`tgg_draw_world_line`, `tgg_draw_world_box`) draw directly in stage units with screen-space line width (for example, drawing blast zones from `tgg.stage.blast_zone_*()`). They do nothing outside a match.

`tgg.draw.fighter_tint(fighter, color)` (`tgg_draw_fighter_tint`) applies a material flash color to a fighter's 3D model on the next rendered frame (alpha 0 leaves it unchanged) without affecting simulation state, so display mods can flash fighters safely online.

## Sounds

`tgg.sound.play(id, volume, pan)` (`tgg_sound_play`) plays a game SFX (`bank * 10000 + index`) with `volume` `0..1` and `pan` `-1..1`. Only currently loaded banks play (menu/common everywhere; fighters and stage during a match). Sounds are local presentation only, capped at 16 concurrent sounds (up to 10s each). `tgg.sound.menu(kind)` (`tgg_sound_menu`) plays the four menu sounds (`MOVE`, `ACCEPT`, `BACK`, `ERROR`) outside a match.

## Clipping

`tgg.draw.clip(rect)` (`tgg_draw_clip(&rect)`) restricts subsequent draw calls to a rectangle (such as a scrolling list). Pass `nil` (`NULL`) to lift the clip. Clips reset at the end of the frame.

## Outside hud_draw

Draw calls outside `hud_draw` or a screen's `draw` do nothing (logged once in C; refused/errored in Luau). Compute state wherever convenient, and issue draw calls inside the draw callback.
