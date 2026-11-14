# My mod

A starting point for a tgg-melee rule: every hit does half again as much damage.

```text
manifest.json      the mod's id, name and version
scripts/sim.luau   the rule: runs each logic frame, the same on every machine
.luaurc            types the editor checks against (build/tgg.luau)
```

## Make it yours

Give the mod an id of its own in `manifest.json`: 1 to 64 characters of `a-z`, `0-9`,
`.`, `-` and `_`, like `yourname.my-mod`.

A script that changes the game counts for netplay: both players need it to play together.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

Save a script while the game runs and the next frame runs the new code.

## Where to look next

The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md`.
