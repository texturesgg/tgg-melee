---
title: Curated API in C
label: Curated API in C
description: How events, rolled-back state, settings, drawing, screens, menus, and input map from the Luau guides to C macros and functions.
---

Every entry in the [API reference](../reference/tgg.md) lists its C function name and signature beside the Luau entry. This page maps the declarative patterns (`TGG_ON`, `TGG_STATE`, `TGG_SETTING_*`, `TGG_SCREEN`, `TGG_MENU_ADD`) used in C mods, all of which live in the [stable tier](tiers.md).

## Events and lifecycle (`tgg/events.h`)

Subscribe to any event with `TGG_ON(event, fn)`. The compiler checks `fn` against the event's exact typedef (`tgg_event_<event>_fn`). A `const` pointer parameter is read-only; a non-`const` pointer parameter may be edited in place:

```c
#include "tgg/events.h"

static void on_damage(tgg_fighter fighter, tgg_damage* dmg)
{
    (void) fighter;
    dmg->amount *= 1.5f;
}
TGG_ON(fighter_damage, on_damage);

static void init(void)
{
    tgg_log("loaded");
}
TGG_INIT(init);
```

- `TGG_INIT(fn)` runs once before the game starts (at most one per mod).
- Sim events run during logic frames and re-runs (`tgg_resim()` is nonzero during a re-run); present events (`frame`, `advance`, `hud_draw`, `quit`, `snapshot_loaded`) run once per displayed frame and never during a re-run.
- See [Events reference](../reference/events.md) for every event and payload struct.

## Rolled-back state (`tgg/mod.h`)

Declare every mutable file-scope variable read by simulation code with `TGG_STATE(var)`. The port saves and restores its raw bytes alongside Melee's memory and includes them in netplay checksums:

```c
#include "tgg/mod.h"

static struct {
    int landings[TGG_MATCH_PLAYERS];
} state;
TGG_STATE(state);
```

Keep plain values (integers, floats, indices) in `TGG_STATE` rather than addresses of your own variables. See [State and rollback](state-and-rollback.md) for pointer rules, RNG, and math requirements.

## Settings (`tgg/settings.h`)

C mods declare settings with `TGG_SETTING_*` macros instead of `manifest.json`. The port fills each variable from `settings.json` (or `TGG_SET`) before `TGG_INIT` and only updates it between matches:

```c
#include "tgg/settings.h"

static int show_hud;
TGG_SETTING_BOOL_LOCAL(show_hud, "show", "Show HUD", 1);

static int text_size;
TGG_SETTING_INT_LOCAL(text_size, "size", "Text size", 20, 12, 36);

static int mode;
TGG_SETTING_CHOICE(mode, "mode", "Mode", 0, "Normal", "Fast", "Turbo");

static char folder[512];
TGG_SETTING_TEXT_LOCAL(folder, "folder", "Replay folder", "");
```

- Use the `*_LOCAL` variant for presentation-only settings so they stay out of the netplay mod-set id.
- `TGG_SETTING_TEXT` / `TGG_SETTING_TEXT_LOCAL` require a fixed `char[N]` array (C only; not exposed to scripts).
- To persist a value your mod changed from a screen outside a match, update the variable and call `tgg_setting_store(&var)`.

## Drawing and sounds (`tgg/draw.h`)

Issue draw calls from `hud_draw` or a screen's `draw` callback in Melee's 640x480 screen space:

```c
#include "tgg/draw.h"
#include "tgg/events.h"

static void on_hud(void)
{
    if (!tgg_in_match()) {
        return;
    }
    const tgg_rect b = tgg_draw_bounds();
    tgg_draw_rect(b.x + 16, 16, 180, 32, TGG_RGBA(0, 0, 0, 160));
    tgg_draw_text(b.x + 24, 22, 20, TGG_RGBA(255, 255, 255, 255), TGG_ALIGN_LEFT, "Hello");
}
TGG_ON(hud_draw, on_hud);
```

- `tgg_draw_bounds()` gives the visible widescreen rectangle; `tgg_draw_world_to_screen(x, y, &sx, &sy)` projects stage coordinates.
- `tgg_image_asset("icons/star.png")` loads a PNG from `assets/` (up to 1,024 px per side); `tgg_image_character`, `tgg_image_stock`, and `tgg_image_stage` read Melee's own textures.
- `tgg_sound_menu(TGG_SOUND_ACCEPT)` plays menu sounds; `tgg_sound_game(sfx, pan, volume)` plays match SFX.
- See [Draw reference](../reference/draw.md) for all shapes, clipping, and text-fitting helpers.

## Screens and menus (`tgg/screen.h`, `tgg/menu.h`)

Declare screens with `TGG_SCREEN` and menu entries with `TGG_MENU_ADD` or `TGG_MENU_CHANGE`:

```c
#include "tgg/input.h"
#include "tgg/menu.h"
#include "tgg/screen.h"

static int presses;

static void my_frame(void)
{
    const uint32_t m = tgg_menu_input();
    if (m & TGG_MENU_ACCEPT) {
        presses++;
        tgg_sound_menu(TGG_SOUND_ACCEPT);
    } else if (m & TGG_MENU_BACK) {
        tgg_sound_menu(TGG_SOUND_BACK);
        tgg_screen_close();
    }
}

static void my_draw(void)
{
    char buf[64];
    snprintf(buf, sizeof buf, "A pressed %d times", presses);
    tgg_draw_text(320, 220, 24, TGG_RGBA(255, 255, 255, 255), TGG_ALIGN_CENTER, buf);
}

static const tgg_screen my_screen = {
    .title = "My screen",
    .frame = my_frame,
    .draw = my_draw,
};
TGG_SCREEN("my-screen", my_screen);

static const tgg_menu_entry my_entry = {
    .label = "My mod",
    .description = "Opens my custom screen.",
    .after = "main/vs",
    .screen = &my_screen,
};
TGG_MENU_ADD("main/my-mod", my_entry);
```

- Call `tgg_match_choose(&how, on_chosen)` and `tgg_screen_play_match(&match)` (experimental) to launch matches from a screen and return to `enter(1)` when the match finishes.
- Set `.shared = 1` on `tgg_screen` and `.shared = 1` on `tgg_menu_entry` to build a lockstep online screen using `tgg/session.h` (`tgg_session_players`, `tgg_session_menu_input`, `tgg_session_random`, `tgg_session_me`, `tgg_session_name`).
- Use `TGG_MENU_CHANGE("vs/name", change)` to relabel, hide, or redirect a game menu entry (only one mod may change a given entry).

## Viewer input (`tgg/input.h`)

Presentation-only local input functions (refused in simulation code):

- `tgg_menu_input()`: merged `TGG_MENU_*` bitmask across all controllers and keyboard.
- `tgg_controller(port, &out)`: fills a `tgg_controller_state` (`held`, `pressed`, `released`, sticks, triggers) and returns nonzero if connected.
- `tgg_key_down(TGG_KEY_*)` / `tgg_key_pressed(TGG_KEY_*)`: physical keyboard state while the window has focus.

## Exporting C functions to Luau scripts

A non-gameplay (`display` or `offline`) native mod can expose selected `TGG_API` exports to Luau `view.luau` scripts (`tgg.mod("<id>")`) by shipping `assets/script-api.json`:

```json title="assets/script-api.json"
{
  "reset": {
    "export": "practice_reset@1",
    "params": ["bool"],
    "returns": "void"
  }
}
```

Supported parameter and return types are `int`, `bool`, `float`, `string`, and `void` (return only), up to 4 parameters.

## Related

- [API reference](../reference/tgg.md): complete function and event signatures with C names.
- [Writing C mods](writing.md): decomp orientation, builds, and cross-mod C APIs (`TGG_PROVIDER` / `TGG_API`).
- [Tiers](tiers.md): stable vs game tier and experimental APIs.
