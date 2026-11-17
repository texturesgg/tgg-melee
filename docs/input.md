# The viewer's input

`pad_read` and `HSD_PadGameStatus` are the input a frame runs on. During a replay that's the
replay's, and in netplay it's partly the other player's. A mod that wants the person at this
machine (to pause a replay, move through a menu, toggle an overlay) reads their controllers
and keyboard with [`tgg/input.h`](../mods/include/tgg/input.h).

```c
#include "tgg/events.h"
#include "tgg/input.h"

static void on_frame(void)
{
    if (tgg_key_pressed(TGG_KEY_F1)) {
        show_overlay = !show_overlay;
    }
}
TGG_ON(frame, on_frame);
```

The port reads them once per displayed frame, before the `frame` event, so they work while
the game is paused (`tgg_pause`) and in every scene. Read them from presentation code: the
`frame` event, `hud_draw`, a [screen](screens.md)'s functions. They aren't part of the
simulation, so nothing decided from them may reach it: in netplay the other side doesn't
have them, and a rollback doesn't replay them. In simulation code (hooks, sim events)
they read as nothing, and the log says so once.

## Menus

`tgg_menu_input()` is what a menu needs, from every controller and the keyboard together, as
`TGG_MENU_*` bits:

| Bit | Controller | Keyboard |
|---|---|---|
| `TGG_MENU_UP`, `_DOWN`, `_LEFT`, `_RIGHT` | control stick or D-pad | arrow keys |
| `TGG_MENU_ACCEPT` | A | Enter |
| `TGG_MENU_BACK` | B | Escape, Backspace |
| `TGG_MENU_START` | Start | space |
| `TGG_MENU_X`, `_Y`, `_Z`, `_L`, `_R` | those buttons | |

A button counts on the displayed frame it goes down. A direction counts when it goes down,
then repeats while it's held, at the pace the game's own menus repeat at, so a list scrolls
like the game's.

```c
const uint32_t in = tgg_menu_input();
if (in & TGG_MENU_DOWN) {
    selected = (selected + 1) % count;
}
if (in & TGG_MENU_ACCEPT) {
    open(selected);
}
```

## Controllers

`tgg_input_controller(port, &pad)` fills a `tgg_controller_state` for port `port` (0 is port 1) and
returns whether a controller is there:

- `held`, `pressed` and `released`: `TGG_BUTTON_*` bits (the controller's own, as `PADStatus`
  has them), held now, gone down since the last displayed frame, and come up since then.
- `stick_x`, `stick_y`, `cstick_x`, `cstick_y`: -1 to 1, up positive.
- `trigger_l`, `trigger_r`: 0 to 1.

Scripted input (`TGG_INPUT_SCRIPT`, see [debugging](debugging.md#running-without-a-controller))
shows here as it does to the game, so a screen can be tested off-screen.

## Keyboard

`tgg_key_down(key)` is nonzero while a key is held, and `tgg_key_pressed(key)` when it went
down since the last displayed frame. Keys are numbered by where they are, not by what's printed
on them (USB HID usage ids, as SDL numbers its scancodes), and `tgg/input.h` names the usual
ones: `TGG_KEY_A` to `TGG_KEY_A + 25`, the digits, `TGG_KEY_SPACE`, `TGG_KEY_ESCAPE`, the
arrows, `TGG_KEY_F1` to `TGG_KEY_F1 + 11`. The keyboard reads only while the game's window has
focus.
