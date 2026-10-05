# Making mods for tgg-melee

tgg-melee has a mod loader built in. Mods are C code written against the game's own
source, plus game files if they need them, and they load when the game starts. Start with
[getting started](getting-started.md): it gets a mod of your own running in the game.

- [Getting started](getting-started.md): build the port, run it, build and install a mod
- [Writing mods](writing-mods.md): events, hooks and state, and when to use which
- [Events](events.md): every event, when it runs, and what you can change
- [Hooks](hooks.md): before, after and replace; statics; what can't be hooked
- [State and rollback](state-and-rollback.md): `TGG_STATE`, the rules for simulation code, synctest
- [Files and assets](files-and-assets.md): replacing the game's files, adding new ones, DAT conversion
- [Manifest and packaging](manifest.md): ids, versions, dependencies, what counts for netplay
- [Debugging](debugging.md): the log, refused mods, gdb, test controls
- [Package format](package-format.md): the bytes behind it all, for tools

The [examples](../mods/examples) are small mods to read and copy, and `template` is the
one to start from. The API itself is in [`mods/include/tgg`](../mods/include/tgg):
`mod.h` and `events.h`.
