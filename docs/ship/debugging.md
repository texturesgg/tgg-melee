---
title: Debugging
description: Read logs, diagnose refused mods, and drive headless scripted test runs.
---

# Debugging

## The log

Everything the game prints goes to the terminal you started it from, whether that was
`tgg mod dev` or `tgg port run`. To keep a copy:

```sh
tgg mod dev 2>&1 | tee game.log
```

At startup the loader says what it did:

```text
mods: loading from /home/you/.local/share/tgg-melee/mods
mods: my-mod: refused, conflicts with tgg.ucf: both replace ftCo_80099794 (see https://textures.gg/docs/mods/latest/native/hooks#before-after-replace)
mods: me.lcancel-trainer 0.2.0 (counted: code)
mods: tgg.ucf 0.84.0 (counted: code)
mods: ftCo_8009980C: 0 before, 0 after, replaced by tgg.ucf
mods: ftCo_80099794: 0 before, 0 after, replaced by tgg.ucf
mods: gmMainLib_8015FA34: 0 before, 1 after
mods: gmMainLib_8015F600: 0 before, 1 after
mods: ftCo_LandingAir_IASA: 0 before, 1 after
mods: 3 of 4 loaded, 0 files in use (0 with archives), 0 left out, 0.00 s
me.lcancel-trainer: online
mods: mod-set id cf45eac75ea15782, from me.lcancel-trainer, tgg.ucf and 0 counted files
```

- One line per refused mod, saying why.
- One line per loaded mod, in load order, with its version and its class: whether it counts
  toward the mod-set id, and why (`counted: code`, `counted: files that can affect play`,
  `counted: costume changes <file>'s <what>`, `counted: a dependency of <id>`,
  `free: costume looks only`, or `free: data only`).
- One line per hooked function: how many before and after hooks, and who replaces it.
- A count of mods and files, then each mod's `TGG_INIT` output, then the mod-set id.

After that, every `tgg_log` line starts with the mod's id. Lines logged while frames are
re-run are dropped, so you see each one once.

## Refused mods

A refused mod's code never runs and its files aren't used. The rest of the game, and every
other mod, carries on. Each message ends with `(see <url>)`, a link to the page
that explains it (this one, or the page for what went wrong). What the messages mean:

| The log says | What to do |
|---|---|
| `built for game layout X, this game is Y; rebuild it` | The game you're running isn't the one the mod was built for. `tgg mod build` and `tgg mod dev` use the SDK of the game in use (`tgg port list` shows which), so rebuild. If you build with CMake, point `-DTGG_SDK` at `$(tgg sdk path)` again. |
| `it needs tgg-melee API X, and you have Y. Update tgg-melee` | The mod, C or script, uses parts of the API that are newer than your tgg-melee. Update tgg-melee. |
| `it's for tgg-melee API X, and you have Y. It needs a version of the mod made for API Z` | The mod was made for another major version of the API. Get a version of the mod made for yours. |
| `it uses experimental parts of tgg-melee API X, which changed in Y. Rebuild it` | Experimental parts can change in any version ([tiers](../native/tiers.md#experimental-parts)). Rebuild the mod against the current SDK. |
| `its library wasn't built against this game's SDK` | Build with `tgg_add_mod` from the SDK, or include `tgg/mod.h` in at least one source file. |
| `<path>/mod.so: undefined symbol: X` | The mod calls something the game doesn't have, like a GameCube SDK function (`VIGetRetraceCount`, `OSReport`). Mods can use the game's own functions and variables, and the C library. `tgg_add_mod` catches this when it builds the mod. |
| `can't find X: it is not a symbol of the game` | The mod was built against a game that had `X` and this one doesn't: rebuild against the current SDK. |
| `can't hook X: it is not a symbol of the game` | A misspelled `_NAMED` string, or a function the port doesn't build. Check `symbols.txt`. |
| `can't hook X: it is static in more than one file; name it file.c:symbol` | Use `"file.c:X"`. |
| `can't hook X: it has no entry pad (it isn't game code, or isn't a function)` | Only the game's own functions can be hooked ([hooks](../native/hooks.md#what-cant-be-hooked)). |
| `can't hook X: it has a copy the compiler made (...) that some callers use instead` | Hook its callers instead. |
| `can't hook X with TGG_BEFORE: it returns a struct through a hidden pointer, ...` | The same for `TGG_AFTER`. Use `TGG_REPLACE` for this function ([hooks](../native/hooks.md#what-cant-be-hooked)). |
| `can't hook X: it has no out-of-line body: the compiler inlined all N of its call sites` | Nothing is left to hook. Hook its callers. |
| `conflicts with X: both replace F` | Only one mod can replace a function. Turn one off. |
| `depends on X, which isn't installed` | Install X, or fix the id in `depends`. |
| `depends on X ^1.0, and 2.1.0 is installed` | Install a version in range, or change the range. |
| `depends on X, which was refused` | Fix X first. |
| `imports X without depending on Y` | Add Y to `depends`. |
| `its assets/script-api.json ... (F)` | The table of what the mod offers scripts is wrong at function F: a type that isn't plain, more than 4 parameters, or an `export` the library doesn't have ([scripts](../concepts/sim-and-view.md#calling-a-native-mod)). |
| `subscribes to X, which isn't an event of this game` | Built against another SDK. Rebuild. |
| `the folder must be named by the mod's id, "X"` | Rename the folder, or fix the `id`. |
| `an id is 1 to 64 of a-z, 0-9, '.', '-' and '_'` | Fix the `id` in `manifest.json`. |
| `its manifest.json is not valid JSON` | Check for a trailing comma. |
| `its manifest needs a version, such as "1.0.0"` | Add `"version"`. |
| `its manifest has a "netplay" field, which this game no longer reads` | Remove the field. The game works out what counts toward the mod-set id itself ([manifest](../reference/manifest.md#what-counts-for-netplay)). |
| `X/files/Y didn't convert: ...` | A file that can affect play (anything but a menu or trophy file, so a costume too, even a recolor), or an archive in `assets/`, isn't a valid archive ([files and assets](../guides/skins-and-files.md#what-gets-refused)). |

A folder without a `manifest.json` is skipped (`no manifest.json; skipped`), and a folder
whose name starts with a dot is skipped silently.

## A hook that doesn't fire

- Check the hook lines in the log. If your function isn't listed, the mod didn't load, or
  the hook is in a source file that wasn't built.
- The game may not call that function where you think it does. Read the caller in
  the game's source (the SDK's `game/` folder) and hook further up.
- The compiler may have inlined the call ([hooks](../native/hooks.md#what-cant-be-hooked)). The log
  says `warning, X has N call sites the compiler inlined` when it did, and `symbols.txt`
  marks the function `inlined`.
- A plain `_NAMED` string can mean a different function than you expect. Use `file.c:name`.

## A comparison that's never true

If a mod checks a function pointer the game stored and the check never matches, look at the
build output for a line like this:

```text
warning: src/mod.c (in on_frame): uses ftCo_Wait_Anim as a value; inside a mod that's a local trampoline, so comparing it with a pointer the game stored won't match. Use TGG_GAME_FN(ftCo_Wait_Anim) (calling it, or passing it to the game as a callback, is fine) (see https://textures.gg/docs/mods/latest/native/hooks#a-game-functions-address)
```

A game function's name in your mod is a small jump to the real function, so `==` against the
game's pointer is false. Swap the function for `TGG_GAME_FN(f)` in the comparison and the
warning goes away ([hooks](../native/hooks.md#a-game-functions-address)). If you're only calling it or
passing it to the game as a callback, the warning is harmless, and `TGG_GAME_FN(f)` quiets it
anyway. The build prints one line per place, with the file and function from the object's
symbols (the section when there are none). It only prints when the mod's objects are rebuilt.

## gdb

Install the game's debug info once (`tgg port install <version> --debug`), and run the
game under gdb with your mod built for it:

```sh
tgg mod dev --gdb
```

`tgg mod dev` already builds with `-O0 -g`, so you get your mod's source lines too. You
need gdb itself (`tgg doctor` says if it's missing). It starts gdb with the game and your
disc image loaded and waits at the prompt.

The game loads your mod itself once it's running, so gdb doesn't know its functions yet when
you set a breakpoint. Turn on pending breakpoints:

```text
(gdb) set breakpoint pending on
(gdb) break on_damaged
(gdb) run
```

Backtraces show your mod's frames and the game's together, with source lines for both.
If you build with CMake, `-DTGG_MOD_DEBUG=ON` is the same `-O0 -g` build, and
`tgg mod build --debug` does it for a package.

## Running on NixOS

The released game finds X11, Wayland and Vulkan with `dlopen`, so nothing complains until it
starts and says `No available video device`. On most distros a desktop has these libraries.
On NixOS they aren't on the loader's path, so put them there, in your mod's dev shell for
instance:

```nix
LD_LIBRARY_PATH = pkgs.lib.makeLibraryPath (with pkgs; [
  vulkan-loader libX11 libXext libXcursor libXi libXrandr libxkbcommon
]);
```

Use the same nixpkgs as `tgg doctor` names (it's the revision the game was built with), so
the libraries and the game agree on glibc.

With no GPU, or on a headless machine, a software Vulkan driver works. Point the loader at
Mesa's lavapipe, and tell the game it's allowed to use it:

```sh
export VK_ICD_FILENAMES=$(nix build --no-link --print-out-paths nixpkgs#mesa)/share/vulkan/icd.d/lvp_icd.x86_64.json
export TGG_CPU_GPU=1
```

`TGG_CPU_GPU=1` is what lets the game use a software Vulkan device like lavapipe on any
machine. Without it the game skips it and tries OpenGL ES instead. `LP_NUM_THREADS=2` keeps
lavapipe from taking every core.

## Running without a controller

These are mostly for testing: scripted runs, off-screen checks, synctest.

| Variable | Does |
|---|---|
| `TGG_SKIP_INTRO=1` | skips the opening movie, and on a home with no save makes one, so nobody has to press A at the memory card prompts |
| `TGG_BOOT_MATCH=<p1>,<p2>,<stage>` | starts a VS match without any menus ([below](#starting-a-match-without-the-menus)) |
| `TGG_INPUT_SCRIPT=<file>` | plays controller input from a file (below) |
| `TGG_EXIT_FRAME=<n>` | exits when the game reaches displayed frame n, printing the synctest report |
| `TGG_SYNC_DISC=1` | finishes disc reads on the next frame, so scripts land on the same frames on a busy machine |
| `TGG_FORCE_STAGE=<n>` | skips the stage select with stage n, a `StKind` (`melee/gr/forward.h`: 8 is Yoshi's Story) |
| `TGG_VS_MODE`, `TGG_VS_STOCKS`, `TGG_VS_TIME`, `TGG_VS_ITEMS`, `TGG_VS_TEAMS=1` | VS rules without the menus |
| `TGG_RNG_SEED=<n>` | starts the game's RNG from n, so runs repeat |
| `TGG_CLONE_SWAP=<slots>` | players in the listed slots (`0` to `5`, as in `012345`) play the first added character based on theirs, so a replay or synctest runs a mod's characters in vanilla matches |
| `TGG_UNLOCK_CHARS=<hex>`, `TGG_UNLOCK_STAGES=<hex>` | the save's unlocked characters and stages, as bit masks |
| `TGG_CONTENT_SAVES=<file>` | keeps added fighters' records (what the memory card keeps for the game's own) in this file instead of `content-saves.json` in the data folder |
| `TGG_CARD_REGIONS=1` | each time the memory card is written, logs a hash of each character's records on it, to check that playing added fighters leaves them alone |
| `TGG_SYNCTEST=1` | re-runs every frame of a match to check rollback ([state and rollback](../native/state-and-rollback.md#checking-a-mod-with-synctest)) |
| `TGG_ROLLBACK_TEST=<n>` | rolls back n frames before every frame of a match and compares the re-runs ([rollback](../native/rollback.md#testing)) |
| `TGG_POISON_ALLOC=1` | every object the game allocates starts as `0xA5` bytes instead of whatever the heap last held, so a field read before the game sets it is the same bad value every run; stops the game when a fighter is left with a damage source the game never set |
| `TGG_ROLLBACK_KEEP=<n>`, `TGG_ROLLBACK_SUMS=<file>` | rollback on without a mod; each confirmed frame's checksum to a file, every frame's with rollback off ([rollback](../native/rollback.md#testing)) |
| `TGG_JITTER=<seed>` | now and then, picked from the seed, makes a frame take as long as a slow one would and delays the GPU thread, so two runs' timing differ on purpose; a match must come out the same with any seed ([rollback](../native/rollback.md)). `TGG_JITTER_SITES=<mask>` picks which: 1 the slow frames, 2 the GPU delays (default 3) |
| `TGG_FRAME_TRACE=1` | prints the frame count every 300 frames |
| `TGG_DRAW_TRACE=<file>` | writes every draw call in `hud_draw` to the file, a line each with its floats exact, each shown frame's after a `--`: to check two versions of a mod draw the same |
| `TGG_CPU_GPU=1` | allows a software Vulkan driver (like lavapipe), for machines with no GPU |
| `TGG_HEADLESS=1` | no window, no display server and no GPU (below) |
| `TGG_UNPACED=1` | runs frames as fast as they go instead of at 60 a second; outside a replay check, add `TGG_SYNC_DISC=1`, or the game's own clock still waits on real time |
| `TGG_BACKEND=<name>` | the graphics backend: `vulkan`, `d3d12`, `d3d11`, `metal`, `opengles`, or `null` (Dawn's no-GPU backend: opens a window and draws nothing in it) |
| `SDL_AUDIODRIVER=dummy` | no sound |
| `TGG_AUDIO_LATENCY=1` | logs once a second how much sound waits to be played, and the output's speed and drops ([rollback](../native/rollback.md)) |

An input script is one line per change:

```text
# frame  [port]  buttons and sticks
120 START
130
2000 SX=127
2000 P2 B
2004 P2
2030 A SX=127
2034
```

Each line sets a controller's state from that frame (displayed frames since startup) until
the next line for the same controller: port 1 unless `P2` to `P4` is given. The lines can be in
any order: they are sorted by frame when the file is read, and lines for one frame keep their
order in the file. Buttons are
`A B X Y Z L R START UP DOWN LEFT RIGHT`, and `SX`, `SY`, `CX`, `CY` set the sticks
(-128 to 127). A line with no buttons lets go of everything, and `#` starts a comment.

A few things to know:

- A controller's first input only connects it (the CSS shows its cursor). A button held from
  that frame does nothing, so give the controller a line a few frames earlier, like `120 P2`.
- A fresh data folder has no save. With `TGG_SKIP_INTRO=1` the game makes one without a
  button press; without it, the game stops at "Create Game Data?" and waits for A.

The game reads these variables from the environment, so `tgg mod dev` and `tgg port run`
pass them on: `TGG_SKIP_INTRO=1 tgg mod dev`. `SDL_AUDIODRIVER=dummy` mutes
the game.

### Running headless

`TGG_HEADLESS=1` runs the game with no window: it needs no display server (no `DISPLAY` or
`WAYLAND_DISPLAY`, no Xvfb) and no GPU or graphics driver. The game
runs exactly as it does on screen, drawing included, since its drawing writes state the next
frame reads (the camera, whether a fighter is on screen); the drawing goes to Dawn's null
backend, which throws it away. It makes no sound unless `SDL_AUDIODRIVER` names a device. With
`TGG_UNPACED=1` it is the fastest way to run scripted input, synctest and replay checks:

```sh
TGG_HEADLESS=1 TGG_UNPACED=1 TGG_REPLAY=game.slp "$(tgg port path)/tgg-melee" ~/melee.iso
```

### Starting a match without the menus

`TGG_BOOT_MATCH` goes from the boot straight into a VS match: no title screen, no character
or stage select. It takes the two fighters and the stage, as `TGG_FORCE_STAGE` names stages:

```sh
TGG_BOOT_MATCH=fox,marth,31 tgg mod dev
```

A fighter is a character name (`fox`, `falco`, `marth`, `puff`, `doc`, `ganon`, `popo` and
the rest), its `CharacterKind` number (`melee/ft/forward.h`), or the content id of a
character a mod adds (`tgg.heavy-mario/heavy-mario`). It is a human on the
controller of its number, or a CPU with `:cpu` after it (`fox:cpu`) and a level from 1 to 9
(`fox:cpu5`, level 9 otherwise). `:c<n>` picks costume n, 0 to 5 in the order the character
select has them (`puff:c2`, `puff:cpu:c3`); past the character's last costume it's costume 0.
A third and fourth fighter can follow the stage:
`fox,marth,31,falco,peach`. The rules are a new save's, whatever the save in use says: a
two-minute time match with items. The `TGG_VS_*` rules above apply on top, so
`TGG_VS_MODE=1 TGG_VS_STOCKS=1` is a one-stock match. A fresh home works too: it makes its
save without a button press.

It's the same as a mod calling [`tgg_boot_match`](../native/game-control.md#starting-a-match) with that
match, and it wins over a mod that does.

This is a vanilla match when no mods are installed, so it tells you whether something that
goes wrong under synctest is your mod or the game. Run the game itself, with no mods folder:

```sh
TGG_MODS_DIR=/nonexistent TGG_BOOT_MATCH=fox:cpu,marth:cpu,31 TGG_SYNCTEST=1 TGG_EXIT_FRAME=3000 \
  "$(tgg port path)/tgg-melee" ~/melee.iso
```

To leave a run that is still going, send it SIGTERM or press Ctrl-C (on Windows, Ctrl-C or
close the console). The game leaves at its next frame, or within three seconds if it is
stuck somewhere that never gets there.


## Crashes

There's no sandbox: a mod is native code, and a crash in it takes the game down. Run under
gdb, or let the crash leave a core and read it with `coredumpctl debug`.
