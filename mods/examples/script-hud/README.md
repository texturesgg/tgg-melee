# My mod

A starting point for a tgg-melee script mod. It counts each player's landings in a match
and shows the count above their percent.

```text
manifest.json      the mod's id, name and version
scripts/sim.luau   the simulation: runs each logic frame, keeps what it knows in state
scripts/view.luau  what's drawn: reads sim.luau's state
.luaurc            types the editor checks against (build/tgg.luau)
```

## Make it yours

Give the mod its own id in `manifest.json`. It can be 1 to 64 characters of `a-z`,
`0-9`, `.`, `-` and `_`, like `yourname.my-mod`. The id names the installed folder and is how the
log and other mods refer to it.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

Save a script while the game runs and the next frame runs the new code. A mod with only a
view can drop sim.luau, and one with only a simulation can drop view.luau.

## Where to look next

- The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md`.
- Editors with luau-lsp (Zed with the Luau extension, VS Code with Luau Language Server)
  complete and check `tgg` after `tgg mod dev` writes `build/tgg.luau`.
