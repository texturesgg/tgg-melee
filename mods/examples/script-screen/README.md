# My mod

A starting point for a tgg-melee menu entry and screen: "My mod" on the main menu opens a
screen that counts presses of A. B goes back.

```text
manifest.json       the mod's id, name and version
scripts/view.luau   the menu entry and the screen
.luaurc             types the editor checks against (build/tgg.luau)
```

## Make it yours

Give the mod its own id in `manifest.json`. It can be 1 to 64 characters of `a-z`,
`0-9`, `.`, `-` and `_`, like `yourname.my-mod`.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

Save a script while the game runs and the next frame runs the new code.

## Where to look next

The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md`.
