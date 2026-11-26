---
title: The player's files
label: Files
description: Read folders, Slippi replays, and register added files or costumes from C.
---

A mod reads the player's files with the C library, as any program does. Two things it needs
help with are in [`tgg/files.h`](../../mods/include/tgg/files.h): listing a folder on every
system, and knowing where Slippi keeps replays.

```c
#include "tgg/files.h"

static void add(const tgg_dir_entry* e, void* user)
{
    if (e->is_dir || tgg_has_suffix(e->name, ".slp")) {
        /* e->name, e->size, e->mtime */
    }
}

if (tgg_dir_list(folder, add, NULL) < 0) {
    /* the folder can't be read */
}
```

- `tgg_dir_list(path, fn, user)` calls `fn` for each entry of a folder, in no set order,
  skipping names that start with a dot, and returns how many there were, or -1 when the folder
  can't be read. Each entry has its `name`, `is_dir`, `size` in bytes and `mtime` (seconds
  since 1970). `fn` may be `NULL`, to check that a folder can be read.
- `tgg_has_suffix(name, ".slp")` compares the end of a name, letter case aside.
- `tgg_slippi_folders(out, max)` gives the folders Slippi saves replays in by default on this
  system, most likely first: `Documents\Slippi` on Windows, `~/Documents/Slippi` on macOS, and
  `~/Slippi` then `~/Documents/Slippi` on Linux. A folder that doesn't exist is still listed,
  so check with `tgg_dir_list`.
- `tgg_data_dir()` is the port's data folder: saves, `settings.json`, mods.

Paths are UTF-8 on every system. On Windows, `/` and `\` both work between folders.

What's in a folder differs from one machine to the next, so use these from presentation code
(a [screen](../guides/screens.md), the `frame` event) and keep what they find out of the simulation.

## Adding files

A mod's own game files go in its `files/` and `assets/` folders. A mod that loads files the
player keeps somewhere else, like a skin loader reading the player's skin library, adds them
while it starts, in `TGG_INIT`:

```c
#include "tgg/files.h"

static char red[64];

static void start(void)
{
    if (tgg_files_add("/home/me/skins/PlFxOr-red.dat", "PlFxOr.dat", red, sizeof red) == 0) {
        /* red is "/added/<16 hex digits>.dat" */
    }
}
TGG_INIT(start);
```

- `tgg_files_add(host_path, like, out, cap)` puts the file on the game's disc at
  `/added/<16 hex digits><extension>`, named by its contents. Archives convert as a
  mod's own files do, with the same cache. `like` is the disc file it stands in for, or
  `NULL`: a costume is compared with that one, as a costume in `files/` is. Load it in its
  place with the [`costume_file`](../reference/events.md#costume_file) event.
- `tgg_files_replace(disc_path, host_path)` loads a file in place of the disc's. It takes
  menu and trophy files (`MnSlChr.usd`, `TyMario.dat`), which never reach a match, and
  stage, effect and HUD files (`GrNBa.dat`, `EfCoData.dat`, `IfAll.usd`). A later call or
  mod wins. Other paths are refused.
- `tgg_file_looks_only(disc_path)` says whether a file changes nothing but looks: 1 for the
  disc's own files, menu and trophy files, and costumes, stages, effects and HUD files that
  only change looks; 0 for any other; -1 for a path the game doesn't know.

Files added this way aren't part of the mod-set id. What they change is decided where the
game loads them. While rollback is on (netplay), a costume, stage, effect or HUD file that
changes more than looks loads as the disc's, on that player's screen only, and the log says
so:

```text
mods: GrNBa.dat now comes from /home/me/skins/bf-high.dat, except in netplay matches: it changes more than looks (coll_data (Vec2: data at +0x5))
mods: GrNBa.dat is the disc's while rollback is on: /home/me/skins/bf-high.dat changes more than looks (coll_data (Vec2: data at +0x5))
```

[Files and netplay](../guides/skins-and-files.md#files-and-netplay) says what counts as looks.

## Adding costumes

To ship extra costumes bundled in a mod's `assets/`, declare them in `manifest.json` ([Adding extra costumes](../guides/fighters-and-stages.md#adding-extra-costumes)).

From C code in `TGG_INIT`, a native mod can also register extra costumes from any file on the host machine:

```c
tgg_costume c = { .id = "gold", .fighter = "melee/mario", .file = "/home/me/skins/gold.dat",
                  .like = 0, .portrait = NULL, .stock_icon = NULL };
tgg_costume_add(&c);
```

Costumes from code come after every manifest's, in the order they're added. Each stands on its `like` costume index and is checked against it; one that changes more than looks loads as the `like` costume while rollback is on.

To check from outside the game whether a costume only changes looks, run `tgg skin check <file>` (or `tgg-melee --check-costume PlFxOr.dat skin.dat <disc image>`).
