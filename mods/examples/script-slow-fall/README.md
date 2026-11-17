# Slow Fall

A rule: Game & Watch falls at half speed in the special fall after his up special. An air
dodge's special fall stays as it is.

```text
manifest.json      the mod's id, name and version
scripts/sim.luau   the rule: each fighter's fall speed noted when they appear, and set each frame
.luaurc            types the editor checks against (build/tgg.luau)
```

When a fighter first appears in a match, the mod notes their top fall speed. Then every frame,
after his update, it looks at what Game & Watch is doing: in special fall that came from his up
special, his top fall speed is half of that; anything else, it's his own.

## Why there's nothing to reset

The mod doesn't watch for the ways special fall ends (landing, getting hit, grabbing the
ledge, a KO). It sets the fall speed every frame from the state he's in that frame, so by the
next time he moves after leaving special fall, whatever ended it, he has his own speed again.

It reads the fall speed only the first time a fighter appears in a match: after a KO the
number it set could still be there. It checks `fighter.behaves_as`, so a fighter added as a
Game & Watch clone falls slowly too. It changes how the game plays, so everyone in a netplay
match needs it.

## Run it

```sh
tgg mod dev    # put it in the game's mods folder and run the game
```

## Where to look next

The docs came with the SDK: `$(tgg sdk path)/docs`. Start with `scripts.md`.
