# Settings

A setting is a value the player picks for a mod: a number of turns, a mode, a folder. It's
kept where the port keeps its data, shown on the Mods page (Y on the main menu, see
[screens](screens.md#getting-there-the-mods-page)), and read by the mod as a plain variable.
The macros are in [`tgg/settings.h`](../mods/include/tgg/settings.h).

```c
#include "tgg/settings.h"

static int turns;
TGG_SETTING_INT(turns, "turns", "Turns", 10, 1, 50);

static int items;
TGG_SETTING_BOOL(items, "items", "Items", 1);

static int order;
TGG_SETTING_CHOICE(order, "order", "Order", 0, "Newest first", "Oldest first");

static char folder[512];
TGG_SETTING_TEXT(folder, "folder", "Replay folder", "");
```

Each declares a variable the port fills before the mod's `TGG_INIT` runs: from the player's
saved value, or the default. The arguments are the variable, its key (unique within the mod,
the characters of a mod id), the label the Mods page shows, and the default.

| Macro | Variable | Value |
|---|---|---|
| `TGG_SETTING_BOOL(var, key, label, def)` | `int` | 0 or 1, shown as Off and On |
| `TGG_SETTING_INT(var, key, label, def, min, max)` | `int` | `min` to `max` |
| `TGG_SETTING_CHOICE(var, key, label, def, ...)` | `int` | the index of one of the choices, which follow as strings |
| `TGG_SETTING_TEXT(var, key, label, def)` | `char[N]` | a string such as a path, cut to fit |

The variable is the setting. Read it anywhere, simulation code included: it changes only
between matches, never during one, so a whole match sees one value.

## Where values live

`settings.json` in the port's data folder (`~/.local/share/tgg-melee/settings.json`, or
`$XDG_DATA_HOME/tgg-melee/`), by mod id and key:

```json
{
  "tgg.replay-browser": {
    "sort": "Newest first",
    "folder": "/home/me/Slippi"
  }
}
```

A choice is saved as its text, so reordering the choices doesn't change what the player
picked. A value that's out of range or not one of the choices is replaced by the default, and
the log says so. The settings of a mod that isn't loaded stay in the file as they are.

`TGG_SET` overrides values for one run, without saving them: `<mod id>:<key>=<value>`, several
separated by `;`.

```sh
TGG_SET="tgg.replay-browser:folder=$HOME/Slippi;tgg.replay-browser:sort=Oldest first" tgg mod dev
```

## Changing a setting

On the Mods page, left and right (or A) step a bool, a number or a choice, and the port saves
it at once. A text setting is shown there but changed by its mod, since typing on a
controller isn't something the page does: set the variable and call `tgg_setting_store`,
from presentation code outside a match:

```c
snprintf(folder, sizeof folder, "%s", shown_folder);
tgg_setting_store(folder);
```

It checks the value as the page would and writes it to `settings.json`. During a match it
refuses (-1) and puts the variable back to its saved value.

## Netplay

A setting of a mod that counts toward the [mod-set id](manifest.md#what-counts-for-netplay)
is part of the id: two players with the same mods and different settings have different ids,
since their games could play differently. The id is worked out again when a setting changes.

A setting that is the player's own, such as their input delay, which controller they play
with, or the address they joined last, would keep two players apart for nothing. Declare it
with the `_LOCAL` form of its macro and it stays out of the id:

```c
static int delay;
TGG_SETTING_INT_LOCAL(delay, "delay", "Input delay", 2, 0, 15);

static char last_peer[64];
TGG_SETTING_TEXT_LOCAL(last_peer, "peer", "Last address joined", "");
```

`TGG_SETTING_BOOL_LOCAL`, `TGG_SETTING_INT_LOCAL`, `TGG_SETTING_CHOICE_LOCAL` and
`TGG_SETTING_TEXT_LOCAL` take the same arguments as the others. Only use them for a setting
that never changes how a match plays: the id is how players know their games agree.
