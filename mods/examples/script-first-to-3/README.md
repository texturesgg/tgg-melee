# First to 3

A mode that plays online: everyone picks a character once, then one-stock rounds on random
stages until someone has three wins.

```text
manifest.json         the mod's id, name and version
scripts/sim.luau      the shared screen: picks, rounds and the score
scripts/view.luau     the menu entry and what the screen shows
scripts/defaults.luau what the mode keeps between rounds
.luaurc               types the editor checks against (build/tgg.luau)
```

The sim file decides and the view file draws. A screen `sim.luau` adds is shared, so in an
online session it runs in step on every game, from everyone's buttons
(`tgg.session.menu_input`) and the session's random numbers (`tgg.session.random`). Offline
it plays the same with the controllers plugged in. There's no netplay code in it.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

Online, the host picks First to 3 on the main menu and it opens on every game.

## Where to look next

The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md`.
