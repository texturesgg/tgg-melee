# One stock

A screen that starts matches: pick your fighters and stage once, then play one-stock,
two-minute matches with no items. A plays again, Y picks again, B goes back.

```text
manifest.json       the mod's id, name and version
scripts/view.luau   the menu entry, the screen and the matches it starts
.luaurc             types the editor checks against (build/tgg.luau)
```

A match is a plain table (`tgg.Match`): change its fields and hand it to `tgg.play_match`.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

## Where to look next

The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md`.
