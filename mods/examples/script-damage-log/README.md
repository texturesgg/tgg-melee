# Damage log

Shows the last five hits in the corner of the screen: who hit whom, and for how much. It
shows:

- a sim script reading an event's arguments (`tgg.on.fighter_damaged`)
- state that rolls back: the log is in `state`, so a hit that's rolled back and played again
  is in it once
- a module both files require (`log.luau`), so `sim.luau` and `view.luau` give `tgg.state`
  the same defaults and the editor types both the same

It only reads the game, so it's a display script: it doesn't count for netplay, and it
works in any match whatever the other player has.

## Run it

With `tgg` set up ([getting started](https://textures.gg/docs/mods/latest/scripts-getting-started)),
copy the example out of the SDK and run it:

```sh
tgg mod new damage-log --example script-damage-log --id me.damage-log
cd damage-log
tgg mod dev
```

Play a VS match and hit someone. The log says what the game made of it:

```text
mods: me.damage-log: display
```

## Try

- Make `log.SIZE` bigger, save, and the next hit shows more lines.
- Log the hit's `source_kind` too, to tell an item from the stage.
