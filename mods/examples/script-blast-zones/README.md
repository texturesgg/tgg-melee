# Blast Zones

Shows the stage's blast zones (red) and how far the camera goes (blue). They're drawn over
the match where the camera shows them, and as a small map in the top right corner with a dot
for each fighter.

```text
manifest.json      the mod's id, name and version
scripts/view.luau  the drawing: world boxes over the stage, and the map in screen shapes
.luaurc            types the editor checks against (build/tgg.luau)
```

`tgg.stage.blast_zone_left()` and the others give the blast zones in stage units, the same
units as `fighter.x` and `fighter.y`; `tgg.stage.camera_left()` and the others give the
camera's bounds the same way. `tgg.draw.world_box` draws a box given in stage units, and
`tgg.draw.rect_outline`, `line` and `circle` draw on the screen. Drawing doesn't change the
match, so this mod is fine to use in netplay whether the other player has it or not.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

## Where to look next

The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md` and `drawing.md`.
