# Mirror

Left is right and right is left: the control stick and C-stick are swapped before the
fighter acts on them, for everyone or only player 1. It shows:

- a rule that changes an event's struct (`tgg.change.fighter_input`)
- a setting that changes how a match plays: it isn't `"local"`, so its value counts for
  netplay along with the script

Because it changes the game, it's a gameplay script: both players need it, with the same
setting, to play together.

## Run it

With `tgg` set up ([getting started](https://textures.gg/docs/mods/latest/scripts-getting-started)),
copy the example out of the SDK and run it:

```sh
tgg mod new mirror --example script-mirror --id me.mirror
cd mirror
tgg mod dev
```

The log says why it's a gameplay script:

```text
mods: me.mirror: gameplay (changes fighter_input, sim.luau:7)
```

Pick who's mirrored on the Mods page.

## Try

- Swap up and down too (`input.stick_y`), and see how long you last.
- Add a `"local": true` setting and read it in `view.luau`: a local setting is the player's
  own and never counts.
