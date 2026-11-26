---
title: Menus and screens
label: Menus and screens
description: Build custom full-screen menus, register on the Mods page, and start matches.
---

# Screens

A screen is a full-screen custom menu for a mod (a replay browser, lobby, training picker, or custom game mode). It draws over Melee's main menu background using [drawing](hud.md), reads [viewer input](input.md), and can launch VS matches and regain control when they finish.

In Luau (`view.luau`):

```lua
--!strict
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }
local selected = 0

tgg.screen.add("training", {
	title = "Training",
	frame = function()
		local input = tgg.input.menu()
		if bit32.btest(input, tgg.menu.DOWN) then
			selected = (selected + 1) % 3
			tgg.sound.menu(tgg.sound.MOVE)
		end
		if bit32.btest(input, tgg.menu.BACK) then
			tgg.sound.menu(tgg.sound.BACK)
			tgg.screen.close()
		end
	end,
	draw = function()
		tgg.draw.text(320, 40, 36, WHITE, tgg.align.CENTER, "Training")
	end,
})
```

In C ([`tgg/screen.h`](../../mods/include/tgg/screen.h)):

```c
#include "tgg/draw.h"
#include "tgg/input.h"
#include "tgg/screen.h"

static int selected;

static void frame(void)
{
    const uint32_t in = tgg_menu_input();
    if (in & TGG_MENU_DOWN) {
        selected = (selected + 1) % 3;
        tgg_sound_menu(TGG_SOUND_MOVE);
    }
    if (in & TGG_MENU_BACK) {
        tgg_sound_menu(TGG_SOUND_BACK);
        tgg_screen_close();
    }
}

static void draw(void)
{
    tgg_draw_text(320, 40, 36, TGG_RGBA(255, 255, 255, 255), TGG_ALIGN_CENTER, "Training");
}

static const tgg_screen training = { .title = "Training", .frame = frame, .draw = draw };
TGG_SCREEN("training", training);
```

## Getting there: the Mods page

Press `Y` on the main menu (or choose `Options > Mods`) to open the Mods page. It lists loaded mods with screens or [settings](settings.md), with Gameplay/Display/Offline badges, `Z` category filters, `L`/`R` paging, and `X`/`Y` setting resets. Each titled screen is a row opened with `A`; calling `tgg.screen.close()` (`tgg_screen_close()`) returns to the previous menu.

You can also open a screen directly with `tgg.screen.open(screen)` (`tgg_screen_open(&screen)`) or bind it to a custom menu entry with `tgg.menu.add(...)`. A screen without a `title` is only reachable from code or a menu entry.

## A screen's functions

Declare screens at load time (`tgg.screen.add(id, spec)` in Luau; `TGG_SCREEN(id, var)` in C). Every callback is optional:

| Callback | When it runs |
|---|---|
| `enter(from_match)` | when shown: opened fresh (`false`/`0`), or returned after a match it started (`true`/nonzero) |
| `frame()` | once per displayed frame while shown, before the `frame` event |
| `draw()` | once per displayed frame while shown, during `hud_draw` |
| `leave()` | when closed, replaced by another screen, or launching a match |

Local screen callbacks are presentation code: no game logic runs in the screen scene, so you can read files, clocks, and viewer input freely. Screen transitions (`open`, `close`, `play`) take effect at the end of the displayed frame after `frame` finishes.

## Playing a match

`tgg.match.play(match)` (C: `tgg_screen_play_match(&match)`) leaves the screen for a VS match configured by `match` (the same structure [`tgg_boot_match`](../native/game-control.md#starting-a-match) takes). When the match ends (GAME!, time, quit, or `tgg_match_finish`), the screen returns directly without a results screen and `enter` receives `from_match = true`:

```lua
enter = function(from_match)
	if not from_match then
		selected = 0
	end
end
```

Matches launched from a screen fire all normal match events (`match_setup`, `match_start`, `pad_read`, etc.) and work with rollback, synctest, and hooks. In C, `tgg_match_finish()` ends a local match immediately from presentation code (useful for a replay viewer's back button).

## Choosing a match

`tgg.match.choose(how, done)` (C: `tgg_match_choose(&how, done)`) opens the game's own character select, followed by stage select unless `how.stage` fixes a stage id (such as `"melee/final-destination"`). `how.start` provides starting rules/picks (or `nil`/`NULL` for VS defaults). When players finish, the screen returns and `done` receives the chosen match, or `nil`/`NULL` if they backed out:

```lua
tgg.match.choose({}, function(match)
	if match then
		tgg.match.play(match)
	end
end)
```

In a netplay session, every peer picks on its own character select, the host picks the stage, and every peer receives the same match.

## Shared screens

A shared screen runs in lockstep across every peer in an online session (for custom modes like First to 3, drafts, or party boards).

- **In Luau:** call `tgg.screen.add(id, { title = ..., enter = ..., frame = ... })` in `sim.luau`, and register the matching `id` with `draw` in `view.luau` (see [modes that play online](../concepts/sim-and-view.md#modes-that-play-online)).
- **In C:** set `.shared = 1` on `tgg_screen` and use [`tgg/session.h`](../../mods/include/tgg/session.h):

```c
static void party_frame(void)
{
    for (int p = 0; p < tgg_session_players(); p++) {
        if (tgg_session_menu_input(p) & TGG_MENU_ACCEPT) {
            picked[p] = 1;
        }
    }
    if (everyone_picked()) {
        tgg_match match = make_match(tgg_session_random() % 6);
        tgg_match_play(&match);
    }
}

static const tgg_screen party = { .title = "Party", .frame = party_frame, .draw = party_draw, .shared = 1 };
TGG_SCREEN("party", party);
```

Rules for shared screens:

- `frame` runs in lockstep online once every peer's menu input arrives, and every displayed frame offline with player 0 as the local player.
- Read inputs with `tgg.session.menu_input(player)` (`tgg_session_menu_input(player)`) and randomness with `tgg.session.random(n)` (`tgg_session_random()`).
- Check `tgg.session.players()` (`tgg_session_players()`) for peer count (1 offline, up to 4 online), and `tgg.session.me()` (`tgg_session_me()`) in presentation/draw code only.
- Call `tgg.match.play(match)` (`tgg_match_play(&match)`) from shared code to start a match on every peer simultaneously.
- Keep shared state in `state` (Luau) or `TGG_STATE` (C); keep drawing in `draw`.

Your mod does not need to depend on `tgg.netplay`. Lobby mods discover shared screens automatically via their titles and `"<mod id>/<screen id>"` ids.

## Layout

Screens use the 640x480 coordinate space ([screen coordinates](hud.md#screen-coordinates)). Matching the Mods page palette keeps custom screens cohesive: dark top header band, dark blue row panels, gold highlight with dark text for the selected row, gold values, and a control hint bar along the bottom.
