---
title: "Data and files"
label: "data"
description: "Read, write, list, and remove files in your mod's data folder, plus C file utilities."
---

Files outside the game: folders on this machine, the mod's data folder, and adding or replacing the game's own files.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.data.read`](#read) | `view.luau` | A file from the mod's data folder (`mod-data/<id>` in the port's data folder), or nil when there's none. |
| [`tgg.data.write`](#write) | `view.luau` | Writes a file to the mod's data folder, whole, replacing it: false when it can't. Up to 1 MB. |
| [`tgg.data.list`](#list) | `view.luau` | The names of the files in the mod's data folder, sorted. |
| [`tgg.data.remove`](#remove) | `view.luau` | Removes a file from the mod's data folder: false when there was none. |
| [`tgg.files.hotload`](#fileshotload) | `view.luau` | Offline only: converts `data_file` from the mod's data folder as `disc_path` (for example "PlFxNr.dat" or "GrPs.dat"), maps its archives... |
| [`tgg.files.hotload_clear`](#fileshotload_clear) | `view.luau` | Clears one offline hotload override for `disc_path`, or all of them when nil, refreshing matching live fighters in-place. |
| [`tgg.files.has_suffix`](#fileshas_suffix) | `view.luau` | True when `name` ends with `suffix`, letter case aside (".slp"). |

## Mod data

### read

```luau
tgg.data.read(name: string): string?
```

`view.luau` · since `1.0`

A file from the mod's data folder (`mod-data/<id>` in the port's data folder), or nil when there's none. Names are a-z, 0-9, '.', '-' and '_', up to 64 characters.

### write

```luau
tgg.data.write(name: string, text: string): boolean
```

`view.luau` · since `1.0`

Writes a file to the mod's data folder, whole, replacing it: false when it can't. Up to 1 MB.

### list

```luau
tgg.data.list(): { string }
```

`view.luau` · since `1.0`

The names of the files in the mod's data folder, sorted.

### remove

```luau
tgg.data.remove(name: string): boolean
```

`view.luau` · since `1.0`

Removes a file from the mod's data folder: false when there was none.

## Files

### files.hotload

```luau
tgg.files.hotload(disc_path: string, data_file: string): (boolean, boolean, string?, boolean)
```

`view.luau` · since `1.1`

Offline only: converts `data_file` from the mod's data folder as `disc_path` (for example "PlFxNr.dat" or "GrPs.dat"), maps its archives, routes future offline loads of `disc_path` to it, and swaps matching live fighters in-place without restarting the match. Returns ok, looks_only, any reason or error, and whether a live fighter was swapped in-place.

### files.hotload_clear

```luau
tgg.files.hotload_clear(disc_path: string?): boolean
```

`view.luau` · since `1.1`

Clears one offline hotload override for `disc_path`, or all of them when nil, refreshing matching live fighters in-place. Returns true if any live fighter was swapped.

### files.has_suffix

```luau
tgg.files.has_suffix(name: string, suffix: string): boolean
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_has_suffix(const char* name, const char* suffix)`

True when `name` ends with `suffix`, letter case aside (".slp").

## C only

These functions are part of the C API and are not exposed to Luau scripts. See [Getting started with C mods](../native/quickstart.md) and [Using the curated API in C](../native/writing.md).

### tgg_dir_list

```c
int tgg_dir_list(const char* path, void (*fn)(const tgg_dir_entry* entry, void* user), void* user);
```

`read` · `present` · since `1.0` · header [`tgg/files.h`](../../mods/include/tgg/files.h)

Calls `fn` for each entry of the folder `path`, in no set order, skipping "." and ".." and names starting with a dot. Returns the number of entries, or -1 when the folder can't be read. `fn` may be NULL, to count them or check that the folder can be read.

### tgg_slippi_folders

```c
int tgg_slippi_folders(const char** out, int max);
```

`read` · `present` · since `1.0` · header [`tgg/files.h`](../../mods/include/tgg/files.h)

The folders Slippi saves replays in by default on this system, most likely first: the Slippi folder in Documents on Windows and macOS, and ~/Slippi then ~/Documents/Slippi on Linux. Writes up to `max` paths to `out` (each valid for the rest of the run) and returns how many; a folder that doesn't exist is still listed, so check it with tgg_dir_list.

### tgg_data_dir

```c
const char* tgg_data_dir(void);
```

`read` · `present` · since `1.0` · header [`tgg/files.h`](../../mods/include/tgg/files.h)

The port's data folder (saves, settings.json, mods), without a trailing '/'.

### tgg_files_add

```c
int tgg_files_add(const char* host_path, const char* like, char* out, int cap);
```

`write` · `present` · since `1.0` · header [`tgg/files.h`](../../mods/include/tgg/files.h)

Add the file at `host_path`, anywhere on this machine, to the game's disc as a new file, and write its disc path to `out` (`cap` bytes; 64 is enough): "/added/<16 hex digits>.dat", named by its contents, so adding a file twice gives the same path. Archives convert as a mod's own files do, with the same cache. `like` is the disc file it stands in for ("PlFxOr.dat"), or NULL: a costume, stage, effect or HUD file is compared with that one to find out whether it only changes looks (tgg_file_looks_only). Only from TGG_INIT. Returns 0, or -1 when the file can't be read or doesn't convert (the log says why). Files added this way aren't part of the mod-set id: what they change is decided where the game loads them (the costume_file event).

### tgg_costume_add_

```c
int tgg_costume_add_(const void* self, const tgg_costume* costume);
```

`write` · `present` · since `1.0` · header [`tgg/files.h`](../../mods/include/tgg/files.h)



### tgg_files_replace

```c
int tgg_files_replace(const char* disc_path, const char* host_path);
```

`write` · `present` · `changes a match` · since `1.0` · header [`tgg/files.h`](../../mods/include/tgg/files.h)

Load the file at `host_path` in place of the disc's `disc_path`. For the menus and the trophy gallery (`MnSlChr.usd`, `TyMario.dat`), which never affect a match, always. For a stage, effect or HUD file (`GrNBa.dat`, `EfCoData.dat`, `IfAll.usd`), wherever it can't change play: the file is checked against the disc's (tgg_file_looks_only), and one that changes more than looks loads as the disc's while rollback is on, and the log says so. A later call or mod wins, as with `files/`. Only from TGG_INIT. Returns 0, or -1 for another path or a file that can't be read or doesn't convert.

### tgg_file_looks_only

```c
int tgg_file_looks_only(const char* disc_path);
```

`read` · `present` · since `1.0` · header [`tgg/files.h`](../../mods/include/tgg/files.h)

Whether the disc file `disc_path` changes nothing but looks: 1 for the disc's own files, menu and trophy files, costumes whose joint tree matches the disc's, and stage, effect and HUD files from tgg_files_replace that differ from the disc's only in models, textures and colors (see files-and-assets#files-and-netplay in the docs); 0 for anything else the game knows; -1 for a path it doesn't.
