# Damage log

Logs each match, and every hit's damage. It shows:

- events: three `TGG_ON` subscriptions (`match_start`, `fighter_damaged`, `match_end`)
- state that rolls back: a hit count declared with `TGG_STATE`
- why `tgg_log` needs no rollback checks: it drops lines while frames are re-run

It only reads what the events give it, but like every mod with code it counts toward the
mod-set id.

## Build and run

With `tgg` set up ([getting started](https://textures.gg/docs/mods/latest/native/quickstart)), copy
the example out of the SDK and run it:

```sh
tgg mod new damage-log --example damage-log --id tgg.damage-log
cd damage-log
tgg mod dev
```

`tgg mod dev` builds it and runs the game with it loaded, and takes it out again when the
game closes.
## What to look for

Play a VS match. The log shows:

```text
mods: tgg.damage-log 0.2.0 (counted: code)
...
tgg.damage-log: match start
tgg.damage-log: P2 took 7.0%, now at 7.0% (hit 1)
tgg.damage-log: match end after 12 hits
```

Try `TGG_SYNCTEST=1` too ([state and rollback](https://textures.gg/docs/mods/latest/native/state-and-rollback)): every
frame runs twice, the second time with `tgg_log` muted, and you still get each line once.
