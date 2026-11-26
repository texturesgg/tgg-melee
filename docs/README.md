# Making mods for tgg-melee

tgg-melee has a mod loader built in. Start with a **Luau script mod**: no compiler, hot reload while the game runs, and the same files work on Windows, macOS, and Linux. Write a **C mod** only when you need game hooks, game-tier headers, sockets, or files outside the mod's data folder ([tiers](tiers.md)).

Start with [Getting started with scripts](scripts-getting-started.md) to install `tgg` and `tgg-melee` and run your first mod.

## Start here

- [Getting started with scripts](scripts-getting-started.md): install `tgg` and `tgg-melee`, create a Luau mod, hot reload, draw, and pack it
- [Script mods](scripts.md): `sim.luau` and `view.luau`, `state`, classes, settings, drawing, screens, data files, faults, and budgets
- [The curated layer](curated.md): every read, write, event, and constant in the API (Luau and C names side by side)

## Guides

- [Tiers](tiers.md): stable mods that keep loading across updates vs. game-tier mods that see the game's own code
- [Manifest and packaging](manifest.md): ids, versions, dependencies, store metadata, and what counts for netplay
- [Settings](settings.md): player-configurable options shown on the in-game Mods page
- [Drawing](drawing.md): shapes, text, images, world-space overlays, fighter tint, and sounds
- [Screens](screens.md): custom menus, the Mods page, starting matches, and shared online modes
- [The viewer's input](input.md): local controller, menu, and keyboard input for overlays and screens
- [The player's files](files.md): listing folders, Slippi replays, and adding costumes
- [Files and assets](files-and-assets.md): replacing disc files, adding new assets, and DAT conversion
- [Debugging](debugging.md): logs, refused mods, gdb, and scripted test runs

## C and native

- [Getting started with C mods](getting-started.md): set up the C SDK, build a native mod, and run it
- [Writing mods](writing-mods.md): events, hooks, and state, and when to use each
- [Events](events.md): every event, when it runs, and what you can change
- [Hooks](hooks.md): before, after, and replace hooks; statics; limits
- [State and rollback](state-and-rollback.md): `TGG_STATE`, simulation rules, and synctest
- [Rollback](rollback.md): rolling frames back and re-running them for netplay
- [Game control](game-control.md): booting straight into a match or mode; pause, step, and speed
- [Restarting into a replay's mods](restart.md): launch a replay with the exact mods it used
- [Networking](networking.md): UDP sockets, TCP connections, DNS, local addresses, and TLS
- [The player's account](account.md): service tickets without asking for the player's sign-in
- [Package format](package-format.md): archive layout and metadata for tools

## Building the port

- [Building the port](building-the-port.md): for working on tgg-melee itself, not for making mods

## Online docs and examples

Online, these pages live at `https://textures.gg/docs/mods/<version>/<page>`, where `<version>` is the release major.minor (`0.1`) or `latest` on dev builds, and `<page>` is the filename without `.md`.

The [examples](../mods/examples) are small mods to read and copy: `script-rule`, `script-hud`, `script-screen`, `script-damage-log`, `script-mirror`, `script-play-time`, and `script-first-to-3` for Luau, plus `template` and the C examples. The C headers live in [`mods/include/tgg`](../mods/include/tgg) and the Luau type declarations in `mods/api/tgg.luau`.
