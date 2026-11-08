# Examples

Each folder is laid out the way a mod's own repository would be, with a README on how to
build and run it.

| Example | Shows |
|---|---|
| [template](template) | the smallest useful mod: `TGG_INIT` and one event. `tgg mod new` starts from it |
| [damage-log](damage-log) | events, and state that rolls back with `TGG_STATE` |
| [lcancel-trainer](lcancel-trainer) | an after hook on a game function, reading fighter and controller state |
| [landing-lag-x2](landing-lag-x2) | replacing a game function and calling the original |
| [multi-file](multi-file) | a mod split across source files |

The modules built into the port ([`mods/builtin`](../builtin)) are written the same way:
`unlocks.c` is one after hook. For a bigger example, the `tgg.ucf` mod (UCF, in its own
repository) uses three events, two replacements and per-controller state.

Every example has code, so every example counts toward the mod-set id.

The port's build checks that every example builds against its SDK
(`ctest --test-dir build -R example`).
