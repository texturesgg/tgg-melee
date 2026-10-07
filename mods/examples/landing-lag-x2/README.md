# Landing lag x2

A plain landing can't be acted out of until twice the fighter's normal landing lag has
passed. It shows:

- a replacement: `TGG_REPLACE(ftCo_Landing_IASA, ...)` runs instead of the game's function
- keeping the game's logic with `TGG_ORIGINAL`: it returns early while the landing should
  still lock the fighter, then calls the game's own function

It changes how matches play, and like every mod with code it's part of the mod-set id.
Only one mod can replace a function, so another mod replacing `ftCo_Landing_IASA` would be refused
while this one is installed.

## Build and run

With `tgg` set up ([getting started](https://textures.gg/docs/mods/0.1/getting-started)), copy
the example out of the SDK and run it:

```sh
tgg mod new landing-lag-x2 --example landing-lag-x2 --id tgg.landing-lag-x2
cd landing-lag-x2
tgg mod dev
```

`tgg mod dev` builds it and runs the game with it loaded, and takes it out again when the
game closes.
## What to look for

The log lists the mod as counted, shows the replacement, and gives a mod-set id:

```text
mods: tgg.landing-lag-x2 0.1.0 (counted: code)
mods: ftCo_Landing_IASA: 0 before, 0 after, replaced by tgg.landing-lag-x2
mods: mod-set id 735545810c553b64, from tgg.ucf, tgg.unlocks, tgg.landing-lag-x2 and 0 counted files
```

In game, jump straight up and land without attacking. You can't jump or move again for a
moment longer than usual.
