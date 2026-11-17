# Hit Marks

A mark and a growing ring where each hit lands, bigger and orange when the hit launches, with
a sound from the side of the screen it's on.

```text
manifest.json       the mod's id, name and version
scripts/sim.luau    notes where each hit lands, in state
scripts/view.luau   draws the marks over the fighters and plays the sound
scripts/marks.luau  the marks' shape, required by both
assets/mark.png     the mark, your own picture
.luaurc             types the editor checks against (build/tgg.luau)
```

`tgg.draw.world_to_screen` turns a point in the stage into screen coordinates, so you can draw
over a fighter, and `tgg.draw.circle_outline` draws the ring there. `tgg.image.asset` loads a
PNG from your `assets/` folder. `tgg.sound.play` plays one of the game's sound effects by its number: you hear it, but the
match never does, so it's fine in netplay. Nothing here changes the game, so anyone can use it
without the other players having it.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

## Where to look next

The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md`, then
`drawing.md`.
