# L-cancel trainer

Logs whether each aerial landing was L-canceled. It shows:

- an after hook: `TGG_AFTER(ftCo_LandingAir_IASA, ...)` runs after the game's own function,
  with the same argument, every frame of an aerial landing
- reading fighter state and the controller from the game's own structs
- `TGG_INIT`, which runs once before the game starts

It only reads, but like every mod with code it counts toward the mod-set id.

## Build and run

With `tgg` set up ([getting started](https://textures.gg/docs/mods/latest/native/quickstart)), copy
the example out of the SDK and run it:

```sh
tgg mod new lcancel-trainer --example lcancel-trainer --id me.lcancel-trainer
cd lcancel-trainer
tgg mod dev
```

`tgg mod dev` builds it and runs the game with it loaded, and takes it out again when the
game closes.
## What to look for

`me.lcancel-trainer: online` at startup. Then go to Training mode and land some aerials:

```text
me.lcancel-trainer: P1 aerial landing, frame 1.37: missed
me.lcancel-trainer: P1 aerial landing, frame 1.37: L-cancel
```

The frame is fractional because the landing animation doesn't play at speed 1. The mod
only logs on the landing's first frames, so you get about one line per landing.
