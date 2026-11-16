# No shield

A rule: L, R and the analog triggers do nothing, so nobody shields, rolls, spot dodges or air
dodges. Z still grabs.

```text
manifest.json      the mod's id, name and version
scripts/sim.luau   the rule: the buttons a fighter acts on, changed in fighter_input
.luaurc            types the editor checks against (build/tgg.luau)
```

`fighter_input` hands you the fighter's sticks, buttons and trigger before the game acts on
them. Change them and the game works the rest out from yours, as it would from a controller.
It changes how the game plays, so everyone in a netplay match needs it.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

## Where to look next

The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md`.
