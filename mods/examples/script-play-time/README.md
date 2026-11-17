# Play time

Adds up the time you spend in matches and shows it in the corner, carried over from one
session to the next. It shows:

- the data folder: `tgg.data.read` when the script loads, `tgg.data.write` when a match ends
  and when the game closes (`tgg.on.quit`)
- a view script's own variables: plain locals, since `view.luau` never runs twice for a frame
- a `"local": true` setting, the player's own, read with `tgg.settings.show`

It's a display script, so it doesn't count for netplay.

## Run it

With `tgg` set up ([getting started](https://textures.gg/docs/mods/latest/scripts-getting-started)),
copy the example out of the SDK and run it:

```sh
tgg mod new play-time --example script-play-time --id me.play-time
cd play-time
tgg mod dev
```

The total is in `mod-data/me.play-time/seconds.txt` in the game's data folder
(`~/.local/share/tgg-melee` on Linux).

## Try

- Keep a total for each character: `tgg.fighter.at(0).character` names who player 1 is.
- Show it on the character select screen with `tgg.on.character_select_panel_draw`.
