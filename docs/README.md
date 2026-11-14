# Making mods for tgg-melee

tgg-melee has a mod loader built in. Mods are Luau scripts the game runs in a sandbox, or C
code written against its API or the game's own source ([tiers](tiers.md)), plus game files if
they need them, and they load when the game starts. Start with
[getting started](getting-started.md): it installs the game with `tgg`. Then
[getting started with scripts](scripts-getting-started.md) gets a script mod of your own
running, or the rest of getting started a C one.

- [Getting started](getting-started.md): install the game and the SDK, make a C mod, run it, change it
- [Getting started with scripts](scripts-getting-started.md): a script mod from nothing, hot reload, drawing, the package
- [Script mods](scripts.md): Luau mods, `state`, their class, settings, drawing, screens, the data folder, faults and budgets
- [Writing mods](writing-mods.md): events, hooks and state, and when to use which
- [Tiers](tiers.md): stable mods that keep loading as the game updates, and game-tier mods that see the game itself
- [Events](events.md): every event, when it runs, and what you can change
- [The curated layer](curated.md): the game's state under the API's own names (fighters, mode, stage, players, the save), made from one table
- [Hooks](hooks.md): before, after and replace; statics; what can't be hooked
- [Game control](game-control.md): starting straight into a match or a game mode; pause, step and speed
- [State and rollback](state-and-rollback.md): `TGG_STATE`, the rules for simulation code, synctest
- [Rollback](rollback.md): rolling the game back and running frames again, for netplay
- [Screens](screens.md): menus of a mod's own, the Mods page, starting a match from a menu
- [Drawing](drawing.md): rectangles, text in the game's font and its pictures, over any scene
- [The viewer's input](input.md): the controllers and keyboard of the person playing, for menus and controls
- [Settings](settings.md): values the player picks, saved and shown on the Mods page
- [The player's files](files.md): listing folders, where Slippi keeps replays, adding files from outside the mod
- [Restarting into a replay's mods](restart.md): play a replay with the exact mods it was played with
- [Networking](networking.md): UDP sockets, TCP connections, looking up addresses, this machine's addresses, what TLS needs
- [The player's account](account.md): a ticket for a textures.gg service, without the player's sign-in
- [Files and assets](files-and-assets.md): replacing the game's files, adding new ones, DAT conversion
- [Manifest and packaging](manifest.md): ids, versions, dependencies, what counts for netplay
- [Debugging](debugging.md): the log, refused mods, gdb, test controls
- [Package format](package-format.md): the bytes behind it all, for tools
- [Building the port](building-the-port.md): for people working on the port itself, not for making mods

Online, these pages are at `https://textures.gg/docs/mods/<version>/<page>`, where
`<version>` is a release's major.minor (`0.1`) and `<page>` is a file here without `.md`
(`hooks`, `writing-mods`), with `#anchor`s from the headings. The headers, the loader's
messages and the build's messages link there, and a dev build says `latest`. The SDK's
headers (`tgg/docs.h` has `TGG_DOCS_URL`) carry the version of the release they came from.

The [examples](../mods/examples) are small mods to read and copy: `script-rule`,
`script-hud` and `script-screen` are what `tgg mod new` starts a script from, and `template` a
C mod. The API itself is in [`mods/include/tgg`](../mods/include/tgg):
`mod.h`, `events.h`, `control.h`, `rollback.h`, `screen.h`, `draw.h`, `input.h`,
`settings.h`, `files.h`, `net.h`, `restart.h`, `fighter.h`, `match.h` and `content.h`, and the game
tier's `tgg/game/` (`hooks.h`, `bridge.h`, `events.h`, `fighters.h`, `stages.h`).
