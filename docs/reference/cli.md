---
title: CLI reference
label: CLI
description: Reference for every tgg subcommand, flag, and environment variable.
---

`tgg` is the textures.gg command line for installing tgg-melee, managing sets and skins, and creating, running, building, and publishing mods.

## Global options and environment

| Option / Variable | Default | Meaning |
| --- | --- | --- |
| `--api <url>` / `TGG_API` | `https://api.textures.gg` | textures.gg API endpoint |
| `TGG_MELEE_ISO` | `tgg config get iso` | Path to Melee NTSC 1.02 disc image (overrides saved config) |
| `TGG_GAME_SDK` | SDK of active port | Path to an SDK folder or `tgg-game-sdk.json` |
| `TGG_GAME` | installed active port | Path to a local port build folder (with `tgg-melee` and `tgg-melee-sdk`) |
| `TGG_PORT` | installed active port | Path to a `tgg-melee` executable for compatibility checks |
| `CC` | `gcc` (`gcc-15` on macOS) | C compiler for native mods (GCC 12+) |
| `TGG_BACKTRACE=1` | unset | Print Rust backtraces on errors |

## Account

### `tgg login`

Sign in to textures.gg by confirming a device code in your browser (shared with the desktop app).

- `--no-browser`: print the sign-in link instead of opening a browser.

### `tgg logout`

End the saved session on textures.gg and remove the local token.

### `tgg account ticket <service>`

Request a short-lived service ticket (for example, `meet`).

- `--machine`: print newline-delimited JSON events (`signin`, `ticket`, `error`) for `tgg-melee`'s `tgg/account.h`.

## `tgg mod`

Create, run, build, publish, and manage mods.

### `tgg mod new [dir]`

Create a new mod in `dir` (default `.`), initialize git, and generate `build/tgg.luau` (for scripts) or `build/compile_commands.json` (for C).

| Flag | Meaning |
| --- | --- |
| `--id <id>` | Mod id (`1..64` of `a-z`, `0-9`, `.`, `-`, `_`; default: folder name) |
| `--name <name>` | Display name (default: folder name) |
| `--template <kind>` | Starter template: `rule`, `hud`, `screen`, `mode`, or `native` (interactive prompt if omitted on a terminal; `rule` otherwise) |
| `--native` | Shorthand for `--template native` |
| `--example <name>` | Copy a named SDK example (for example, `script-blast-zones` or `lcancel-trainer`) |
| `--sdk <path>` | SDK folder or `tgg-game-sdk.json` |
| `--cc <path>` | C compiler override (native mods) |

### `tgg mod dev [dir]`

Run the game with your mod linked into the mods folder, removing the link on exit. For script mods, sets `TGG_SCRIPT_DEV=<id>` so edits hot reload on the next frame and refreshes `build/tgg.luau`.

| Flag | Meaning |
| --- | --- |
| `--watch` | Rebuild and restart the game when files change (C mods) |
| `--gdb` | Launch under `gdb` (requires `tgg port install --debug`; incompatible with `--watch`) |
| `--port <version>` | Installed `tgg-melee` version to run |
| `--game <dir>` | Local port build folder instead of an installed release |
| `--keep` | Leave the dev link in the mods folder after exit |
| `--cc <path>` | C compiler override (native mods) |
| `-- <args>...` | Extra arguments passed to `tgg-melee` |

### `tgg mod build [dir]`

Check and pack a mod into `build/<id>-<version>.zip`. Script mods run `tgg-script pack`; C mods compile with the SDK's CMake and check symbols.

| Flag | Meaning |
| --- | --- |
| `-o, --output <path>` | Output `.zip` path (default: `dir/build/<id>-<version>.zip`) |
| `--debug` | Build C mods with `-O0 -g` instead of `-O2` |
| `--json` | Print package path, SHA-256, size, manifest, hooks, and netplay class as JSON |
| `--sdk <path>` | SDK folder or `tgg-game-sdk.json` |
| `--cc <path>` | C compiler override |

### `tgg mod publish [dir]`

Verify clean git status, build locally, create the mod on textures.gg if new, tag `v<version>`, and push `main` and the tag. See [Publish a mod](../start/publish.md).

| Flag | Meaning |
| --- | --- |
| `--skip-build` | Push without running a local build first (textures.gg still builds it) |
| `--sdk <path>` | SDK folder for local check build |
| `--cc <path>` | C compiler override |

### `tgg mod register [dir]`

Create the mod on textures.gg from `manifest.json` under your account without pushing a release tag.

### `tgg mod fix [dir]`

Apply the SDK's rename maps to update a mod's source to a newer API or decomp layout.

- `--check`: print renames without editing files.
- `--sdk <path>`, `--cc <path>`: SDK and compiler overrides.

### Managing installed mods

| Command | Meaning |
| --- | --- |
| `tgg mod list [--json]` | List installed mods and sets (works offline) |
| `tgg mod sets` | List sets available on textures.gg |
| `tgg mod install [ID[@RANGE]\|ZIP]... [--set <name>] [-y] [--port <exe>]` | Install mods from textures.gg, a set, or local `.zip` packages |
| `tgg mod update [--set <name>] [-y]` | Update installed sets and mods from textures.gg |
| `tgg mod on [ids...]` (alias `enable`) | Enable installed mods |
| `tgg mod off [ids...]` (alias `disable`) | Disable installed mods so the game skips them |
| `tgg mod remove [ids...] [--set <name>]` | Uninstall mods or a set |

## `tgg port`

Install and run versions of `tgg-melee`.

| Command | Meaning |
| --- | --- |
| `tgg port install [version] [--debug]` | Download and install a port release (default `latest`); `--debug` adds debug info for `gdb` |
| `tgg port list` | List installed port versions |
| `tgg port use [version]` | Switch the default port version |
| `tgg port remove <version>` | Delete an installed port version |
| `tgg port path [version]` | Print an installed port's folder |
| `tgg port run [--version <v> \| --profile <file>] [-v] [-- <args>...]` | Launch `tgg-melee` with your configured ISO (or a replay/profile) |

## `tgg sdk`

Manage the SDK used to check scripts and build C mods.

| Command | Meaning |
| --- | --- |
| `tgg sdk install [version \| --port <exe>]` | Install the SDK for the active port or a specific version/executable |
| `tgg sdk list` | List installed SDKs |
| `tgg sdk path [version \| --port <exe>]` | Print the SDK folder path (installing it if missing) |

## `tgg set`

Manage named lists of mods (sets) without editing your base mods folder.

| Command | Meaning |
| --- | --- |
| `tgg set list` | List your sets (`*` marks the active one) |
| `tgg set get <name>` | Add a published set from textures.gg (such as `competitive`) |
| `tgg set new <name> [--on <set>... \| --empty]` | Create a new set (builds on Online play by default) |
| `tgg set save <name>` | Save currently enabled mods as a new set |
| `tgg set show [set]` | Show a set's mods, sources, and netplay queue behavior |
| `tgg set add <set> (<mod> [--version <range>] \| --on <set>)` | Add a mod or parent set to a set |
| `tgg set drop <set> <line>` | Remove a mod or parent set from a set |
| `tgg set on <set> <mod>` / `tgg set off <set> <mod>` | Enable or disable a mod inside a set |
| `tgg set copy <set> [name]` / `rename <set> <name>` / `remove <set>` | Duplicate, rename, or delete a set |
| `tgg set use <set>` | Set the default set for `tgg port run` |
| `tgg set run [set] [-y] [-v]` | Launch the game with a set |

## `tgg replay` and `tgg profile`

| Command | Meaning |
| --- | --- |
| `tgg replay <file.slp> [-y] [-v]` | Watch a replay with the exact port version and mods it was played with |
| `tgg profile show <source> [--json]` | Inspect what port version and mods a `.slp` replay or `.json` profile requires |
| `tgg profile prepare <source> [--machine] [--trust <publisher>...] [--remember]` | Download and stage the port and mods for a replay or profile |

## `tgg skin`

Install and check standalone skin files loaded by `tgg.skins`.

| Command | Meaning |
| --- | --- |
| `tgg skin install <file> [--for <game-file>] [--name <name>]` | Install a `.dat` skin file |
| `tgg skin list` | List installed skins |
| `tgg skin remove <game-file>` | Restore the disc file for a slot |
| `tgg skin check <file> [--for <game-file>]` | Check whether a costume `.dat` only changes looks (netplay-safe) |

## `tgg config`, `tgg docs`, and `tgg doctor`

| Command | Meaning |
| --- | --- |
| `tgg config set iso <path>` | Save the path to your Melee NTSC 1.02 ISO |
| `tgg config get iso` / `unset iso` | Print or clear the saved ISO path |
| `tgg docs [page]` | Open mod docs in your browser (or the local SDK copy offline) |
| `tgg doctor [--cc <path>]` | Check runtime dependencies, ISO, git, and native build tools, and print fixes |
