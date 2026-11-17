# Screens

A screen is a menu of a mod's own: a replay browser, a lobby, a training menu, a settings
page. It's shown full screen over the background of the game's main menu, it draws itself
with [`tgg/draw.h`](drawing.md) and reads the viewer with [`tgg/input.h`](input.md), and it
can start a VS match and get the player back after. The API is in
[`tgg/screen.h`](../mods/include/tgg/screen.h).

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
    /* ... */
}

static const tgg_screen training = {
    .title = "Training",
    .frame = frame,
    .draw = draw,
};
TGG_SCREEN("training", training);
```

## Getting there: the Mods page

Y on the main menu opens the Mods page, and the main menu says so in its corner. The page
lists the loaded mods that have screens or [settings](settings.md): each screen with a title
is a row that A opens, and each setting is a row that left and right change. B goes back to
the main menu, and from a screen, B (if the screen calls `tgg_screen_close`) goes back to the
page.

A mod can also open one of its screens itself with `tgg_screen_open(&screen)`, from the main
menu, the Mods page or another screen. A screen with no `title` is only reachable that way.

## A screen's functions

`TGG_SCREEN(id, var)` declares a screen: `id` is a string unique within the mod (the
characters of a mod id), and `var` a `static const tgg_screen`. It's a record, like `TGG_ON`,
so the port knows a mod's screens before running it. Every function may be `NULL`:

| Function | When |
|---|---|
| `enter(int from_match)` | it's shown: opened, or back after a match it started (`from_match` nonzero) |
| `frame()` | each displayed frame while it's shown, before the `frame` event: read input, decide |
| `draw()` | each displayed frame while it's shown, in `hud_draw`, before the mods' subscribers |
| `leave()` | it stops being shown: closed, another screen opened, or a match it started is starting |

They're all presentation code. The screen scene runs no game logic of its own, so there's
nothing in a screen to roll back, and a screen can read files, the clock or the viewer's
input freely. `tgg_screen_shown()` is the screen shown now, or `NULL`.

`tgg_sound_menu(TGG_SOUND_MOVE)` plays the game's own menu sounds: `TGG_SOUND_MOVE`,
`TGG_SOUND_ACCEPT`, `TGG_SOUND_BACK` and `TGG_SOUND_ERROR`. It does nothing during a match.

Switching happens at the end of the displayed frame: `tgg_screen_open`, `tgg_screen_close`
and `tgg_screen_play_match` return at once, and the current screen's `frame` finishes first.

## Playing a match

`tgg_screen_play_match(&match)` leaves the screen for a VS match set up as `match` says, the
same `tgg_match` that [`tgg_boot_match`](game-control.md#starting-a-match) takes: its
rules, stage and players are used as given. The port loads the fighters and the stage as the
character and stage selects would, and plays the match. When the match ends (GAME!, time, a
quit, or `tgg_match_finish`), the screen is shown again with no results screen in between, and
its `enter` gets `from_match` nonzero, so it can keep its place:

```c
static void enter(int from_match)
{
    if (!from_match) {
        selected = 0;
    }
}
```

Everything the match does goes through the usual events: `match_setup` (where a replay sets
its seed), `match_start`, `pad_read` and the rest. The match is an ordinary match for
rollback, synctest and hooks.

`tgg_match_finish()` (in `tgg/screen.h`) ends the match that's running from presentation code, as
if it had reached its end: a replay viewer's "back" key, say. The game leaves the match at
the end of the displayed frame and goes on to whatever follows it. It's for one player's
game; nothing sends it to another player.

## Choosing a match

`tgg_match_choose(&how, done)` lets the players choose a match on the game's own screens: the
character select, then the stage select unless `how.stage` fixes the stage (a content id
such as `"melee/final-destination"`, or NULL to pick one). `how.start` gives the rules and the picks the select starts from, or NULL
for VS mode's own. When they're done the screen comes back and `done` is called once, with
the match they chose, or NULL if they backed out:

```c
static void chosen(const tgg_match* match)
{
    if (match != NULL) {
        party.fighters[0] = tgg_match_character(match, 0); /* a content id */
        tgg_screen_play_match(match); /* or keep the picks for the mode's own game */
    }
}

static void frame(void)
{
    if (tgg_menu_input() & TGG_MENU_ACCEPT) {
        const tgg_match_choose_how how = { NULL, NULL }; /* the saved rules, the stage select */
        tgg_match_choose(&how, chosen);
    }
}
```

In a netplay session every game calls it from the shared screen. Each player picks on their
own character select, as online VS mode does, the host picks the stage, and every game gets
the same match.

## Shared screens

A screen can be played by everyone in a netplay session at once: a party mode's board, a
vote, character picks. Mark it shared and write its `frame` as code every game runs the same
way (`tgg/session.h`):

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

- In a session, a shared screen's `frame` runs in lockstep: once every player's menu input
  for the tick has arrived, the same inputs on every game (`tgg_session_menu_input(player)`).
  Offline it runs every displayed frame, with this machine's input as player 0.
- `tgg_session_players()` is how many games play (1 offline, up to 4), `tgg_session_me()`
  this game's place (0 is the host).
- `tgg_session_random()` gives the same random numbers on every game, as long as only shared
  code draws from it.
- `tgg_match_play(&data)` starts the match on every game, offline or online. Every game calls
  it with the same `data`, which shared code makes sure of. The screen's `frame` stops
  there until the match ends and the screen comes back, on every game at the same tick.
- Keep what `frame` decides in `TGG_STATE` or in variables only shared code writes, and
  draw in `draw`, which isn't shared.

The session itself comes from a netplay mod (`tgg.netplay`): your mod doesn't depend on it.
A connect mod's lobby (`tgg.direct-connect`) offers every shared screen the games have, by
title, and opens the one the host picks on every game. `tgg_screen_at(i, &id)` lists the
declared screens for that, with ids (`"<mod id>/<screen id>"`) that are the same on every
game.

## Layout

The screen is the game's 640 by 480 (see [screen coordinates](drawing.md#screen-coordinates)).
The Mods page and the example browser use the menus' look, which is worth matching: the
title in a dark band across the top, rows on dark blue panels, the selected row gold with
dark text, gold for values, and the buttons' help in a band at the bottom.
