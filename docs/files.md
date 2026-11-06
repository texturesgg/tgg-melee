# The player's files

A mod reads the player's files with the C library, as any program does. Two things it needs
help with are in [`tgg/files.h`](../mods/include/tgg/files.h): listing a folder on every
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
(a [screen](screens.md), the `frame` event) and keep what they find out of the simulation.
