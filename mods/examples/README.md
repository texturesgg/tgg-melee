# Examples

Each folder is laid out the way a mod's own repository would be, with a README on how to
build and run it.

| Example | Shows |
|---|---|
| [script-rule](script-rule) | a rule as a script: every hit does half again as much damage. `tgg mod new --template rule` |
| [script-hud](script-hud) | a script that counts landings in the simulation and draws them. `tgg mod new --template hud` |
| [script-screen](script-screen) | a script's menu entry and screen. `tgg mod new --template screen` |
| [script-damage-log](script-damage-log) | state that rolls back, and a module both files require |
| [script-mirror](script-mirror) | a rule that changes an event's struct, with a setting that counts for netplay |
| [script-play-time](script-play-time) | the data folder: a total kept between sessions |
| [script-one-stock](script-one-stock) | a screen that picks a match and starts it again and again: the match as a table |
| [script-first-to-3](script-first-to-3) | a mode that plays online: a shared screen in sim.luau, rounds and a score in state |
| [script-no-shield](script-no-shield) | a rule about buttons: L, R and the triggers do nothing |
| [script-moon](script-moon) | a rule about falling and launches: fighter attributes and knockback |
| [script-hit-marks](script-hit-marks) | drawing over fighters with your own picture and a shape, and the game's sounds |
| [script-blast-zones](script-blast-zones) | the stage's blast zones and camera bounds, drawn over the stage and as a map with shapes |
| [script-slow-fall](script-slow-fall) | a rule for one fighter: Game & Watch falls slowly after his up special, set each frame from his state |
| [template](template) | the smallest useful C mod: `TGG_INIT` and one event. `tgg mod new --native` starts from it |
| [damage-log](damage-log) | events, and state that rolls back with `TGG_STATE` |
| [lcancel-trainer](lcancel-trainer) | an after hook on a game function, reading fighter and controller state |
| [landing-lag-x2](landing-lag-x2) | replacing a game function and calling the original |
| [multi-file](multi-file) | a mod split across source files |

For a bigger example, the `tgg.ucf` mod (UCF, in its own
repository) uses three events, two replacements and per-controller state.

Every C example has code, so it counts toward the mod-set id; the script examples count only when they change the game (script-rule, script-mirror, script-first-to-3, script-no-shield, script-moon, script-slow-fall).

The port's build checks that every example builds against its SDK
(`ctest --test-dir build -R example`).
