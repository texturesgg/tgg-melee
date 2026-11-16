# Moon

A rule: everyone falls half as fast and hits launch a quarter further.

```text
manifest.json      the mod's id, name and version
scripts/sim.luau   the rule: attributes set as a fighter first appears, knockback changed in fighter_damage
.luaurc            types the editor checks against (build/tgg.luau)
```

`fighter:set_attribute` changes a fighter's weight, gravity or speeds for the rest of the match.
`fighter_damage` hands you each hit before it lands, and changing `knockback` changes how far it
launches. It changes how the game plays, so everyone in a netplay match needs it.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

## Where to look next

The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md`.
