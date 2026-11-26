---
title: Writing C mods
label: Writing mods
description: Structure a C mod with events, hooks, state, settings, and cross-mod APIs.
---

# Writing mods

A mod is C code built into a library (`mod.so`) that the game loads at startup, plus
optional game files. The code is written against the game itself: the port is the
[doldecomp/melee](https://github.com/doldecomp/melee) decompilation compiled for PC, and the
functions and structs in its source are what a mod calls, reads and changes. The SDK
carries that source in its `game/` folder (`$(tgg sdk path)/game`; in this repository it's [`game/src`](../../game/src)),
exactly as the build you're modding has it.

## The three tools

| Tool | Use it for | Declared with |
|---|---|---|
| [Events](../reference/events.md) | reacting to something the game does, or adjusting it: a hit, a match starting, a fighter's input | `TGG_ON(event, fn)` |
| [Hooks](hooks.md) | changing any game function no event covers | `TGG_BEFORE`, `TGG_AFTER`, `TGG_REPLACE` |
| [State](state-and-rollback.md) | anything your mod remembers from one frame to the next | `TGG_STATE(var)` |

Reach for an event first. Events are points the port added on purpose, with a fixed
signature and a struct you're allowed to change, so a mod built on them doesn't care which
decomp function does the work, and two mods using the same event both work. Hooks work on
any of the game's functions, which makes them the way to do anything no event covers yet.
They tie a mod to a function's name and its exact place in the game's logic, and only one
mod can replace a given function.

State isn't a third way to change the game. It's how your mod keeps values that survive a
rollback: if any of your code that runs during a match keeps a variable from frame to
frame, declare it.

[Files and assets](../guides/skins-and-files.md) cover the other half of modding: replacing the
game's files (costumes, stages, music) and shipping new ones. A mod can be files only, with
no code at all.

## What a mod looks like

```c
#include "tgg/events.h"           /* events; it includes tgg/mod.h, which has everything else */

static int g_hits;                 /* read across frames by simulation code */
TGG_STATE(g_hits);

static void on_damaged(tgg_fighter fighter, const tgg_damage* dmg)
{
    g_hits++;
    tgg_log("P%d took %.1f%%", tgg_fighter_port(fighter) + 1, (double) dmg->amount);
}
TGG_ON(fighter_damaged, on_damaged);

static void init(void)             /* optional: runs once, before the game starts */
{
    tgg_log("hello");
}
TGG_INIT(init);
```

Every `TGG_*` line is a declaration, not a call. Each one becomes a small record in the
library, and the game reads all of them from the file before loading it. That's how it
knows what a mod hooks, subscribes to and keeps, and can refuse a mod that wouldn't work
without running any of its code. It also means there's no registering at runtime: what a
mod does is fixed when it's built.

The checks happen at compile time where they can. `TGG_ON` checks your function against
the event's signature, `TGG_REPLACE` against the function it replaces, and a hook on a name
no header declares doesn't compile.

- `tgg_log(fmt, ...)` writes a line to the log, after your mod's id. It's `printf`-style.
- `TGG_INIT(fn)` names a `void fn(void)` that runs once, after every mod's hooks are in
  place and before the game starts. At most one per mod.
- `tgg_in_match()` is nonzero from `match_start` to `match_end`.

That example uses only `tgg/`, the stable tier: built once, it keeps loading as the game is
updated. Including the game's own headers or `tgg/game/` (hooks, the game's structs) makes it
a game-tier mod, built for one game layout. The build says which and why. See
[tiers](tiers.md).

## Finding your way around the game

The decomp is the documentation, and the SDK's `game/` folder is where to read it. All of
it is the game tier ([tiers](tiers.md)). A few places to start:

- `game/melee/ft/types.h`: `Fighter`, the struct behind every fighter. `GET_FIGHTER(gobj)`
  (from `melee/ft/inlines.h`) gets it from the `Fighter_GObj*` hooks hand you; for an event's
  `tgg_fighter`, `tgg_fighter_gobj(fighter)` (`tgg/game/bridge.h`) gives the `Fighter_GObj*`.
- `game/melee/ft/kinds/ftCommon/`: the states every fighter shares, one file each
  (`ftCo_Landing.c`, `ftCo_Damage.c`, `ftCo_Guard.c`, ...). Each state has `_Anim`,
  `_IASA` (what can interrupt it), `_Phys` and `_Coll` functions, all hookable.
- `game/melee/ft/kinds/ftFox/`, `ftMario/` and so on: each character's own code.
- `game/melee/gm/`: scenes and game modes. `mn/`: menus. `gr/`: stages. `it/`: items.
- Matches: `game/melee/mn/types.h` has `StartMeleeData`, a match's rules and players, which
  `tgg_match_to_game` and `tgg_match_from_game` (`tgg/game/bridge.h`) convert a `tgg_match` to
  and from.
  `gm_SetupRulesDefaults` and `gm_SetupAllPlayerDefaults` (`melee/gm/gm_1601.h`) fill one in
  as the game starts from. `game/melee/gm/gmvs.c` sets a match up (`fn_8016E730`, where the
  `match_setup` and `match_start` events are) and runs it; `gmscene.c` is the scene loop that
  reads the controllers and runs each logic frame, and `gm_GetDbPauseFlag(1)` there is
  nonzero while a match is on its pause screen.
- Controllers: `game/sysdolphin/baselib/controller.c` turns each controller report into
  `HSD_PadMasterStatus` and copies it to `HSD_PadGameStatus` for the frame. The
  [`pad_read`](../reference/events.md#pad_read) event is where a mod replaces it.
- `symbols.txt`, beside `game/`: every function and variable a mod can name.

Many functions still have address names like `ftCo_80099794`. They work the same as named
ones.

To ask which fighter a fighter is, use `FT_CODE(fp->kind) == Ft_Kind_Zelda` from
`tgg/game/fighters.h`, `switch (FT_CODE(fp->kind))`, or `tgg_fighter_behaves_as` by handle. Mods can add fighters, and a clone of
Zelda has its own `fp->kind` and plays as Zelda, so `fp->kind == Ft_Kind_Zelda` is false for
it. The build warns on that line and names the fix. `fp->kind` is still the fighter's own
number: keep it to store, and to index the game's per-fighter tables.

A match holds numbers: each player's character number and costume. The numbers of
fighters mods add depend on which mods load, so anything that outlives the run (a
replay's metadata, a file, a message to another game) keeps the content id instead.
`tgg_match_character` and `tgg_match_stage` read a `tgg_match`'s as content ids, and the rest is in
`tgg/content.h`: `tgg_content_character_id(ckind)` is `"melee/mario"` or
`"tgg.heavy-mario/heavy-mario"`, and `tgg_content_character_number(id)` turns it back into this game's
number, or -1 if it doesn't have that fighter. `tgg_content_costume(player)` is the added
costume a player picked, `tgg_content_costume_pick(player, id)` puts a player on one for the next
match, and two games with the same `tgg_content_hash()` number the same fighters the same
way.

Stages work the same way: `tgg_content_stage_id(stkind)` is `"melee/final-destination"` or
`"tgg.pink-fd/pink-fd"`, and `tgg_content_stage_number(id)` turns it back. A stage a mod adds plays
as its base, so to ask which stage a match is on, use `ST_CODE(stkind)` (or
`GR_CODE(grkind)` for a ground kind) from `melee/kind_table.h`, which is the base's number
for an added stage. To give an added stage code of its own, see `tgg/game/stages.h`.

## Netplay

Every mod with code counts toward the mod-set id, which players compare before they play
each other, so they have to run the same code mods. That goes for a mod that only displays
things too: it can still give one player information the other doesn't have, like an
opponent's missed L-cancels. You don't declare anything, and a manifest with a `netplay`
field is refused. The log says how each mod counted. [Manifest and
packaging](../reference/manifest.md#what-counts-for-netplay) has the details, and [synctest's per-mod
check](state-and-rollback.md#checking-a-mod-with-synctest) tells you which of your mods
changes the game.

## Building

`tgg mod build` and `tgg mod dev` build a mod against the SDK of the game you have installed
(`tgg sdk install`, then `tgg sdk path` prints its folder), with no build file of your own.
If you drive CMake yourself, the template's `CMakeLists.txt` does the same:

```cmake
set(TGG_SDK "" CACHE PATH "tgg-melee's mod SDK")
include("${TGG_SDK}/TggMod.cmake")
tgg_use_sdk("${TGG_SDK}")
tgg_add_mod(my-mod)
```

Configure it with `-DTGG_SDK=$(tgg sdk path)`. `tgg_add_mod` compiles every `src/**/*.c` with
the game's include path, definitions and options, and puts the mod, its manifest and its
`files/`, `assets/` and `include/` folders in `mods/<id>/` of the build folder, ready to
install. The SDK folder can be copied anywhere. Other build
tools can read its `tgg-game-sdk.json` ([package format](package-format.md#sdk)).

The build also checks the mod: one that calls something the game doesn't have (like a
GameCube SDK function such as `OSReport`), or needs a newer glibc than the game runs on,
fails to build and says why, instead of being refused when the game starts.

The Windows build of the port has its own SDK, written by its build (`x86_64-windows-gnu` in
the layout id). A mod for it is built with MinGW-w64 GCC, the compiler the port uses there, and
comes out as `mod.dll` instead of `mod.so`. The code is the same C; only the build differs. A
Windows build isn't released yet. The macOS build (Apple silicon) is the same again: its SDK
is for `aarch64-apple-darwin`, and a mod for it is built with Homebrew's GCC, through the
port's `cmake/toolchains/macos.cmake` (`-DCMAKE_TOOLCHAIN_FILE=...`), as `mod.so`.

For your editor, the build writes `build/compile_commands.json`, and the template's
`.clangd` points clangd at it, so completion and go-to-definition reach into the game's
source in the SDK. The SDK's own `compile_flags.txt` does the same for the game's files
when you open them there.

Two things about the language:

- C is `gnu17`, and `bool` is a 4-byte `int`, as it is in the game. Game structs have
  `bool` fields, and a 1-byte `bool` would shift everything after them. `tgg/mod.h` stops
  the build if `bool` isn't 4 bytes, so C23 (where `bool` is a keyword) can't be used.
- A mod fits only the builds of the port with the layout it was built against. A change to
  a game header's code (not its comments) or a new mod API version changes the game's
  layout id, and mods have to be rebuilt. The game refuses a mod built for another layout
  and says so in the log.

## A full-size example

For a full-size mod, read the `tgg.ucf` mod (UCF, in its own repository): three events
(`fighter_input`, `fighter_turn`, `fighter_check`), two replacements, and per-controller
state in `TGG_STATE`.

## Mods that build on each other

A mod can offer functions to other mods. The provider declares them once, in a header it
ships in an `include/` folder:

```c
/* include/combo_core.h, shipped by the mod "me.combo-core" */
#define COMBO_CORE TGG_PROVIDER(me_combo_core, "me.combo-core", 1)
TGG_API(COMBO_CORE, int, combo_count, (int player));
```

In `me.combo-core` itself, that's the function's prototype: define `combo_count` as usual
and the compiler checks it against the header. The build puts a mod's own `include/` on its
include path, and any number of its source files may include the header.

In any other mod it's a function pointer the game fills before `TGG_INIT` runs, so callers
just write `combo_count(0)`. A mod using it copies the header into its own sources (or adds
the provider's `include/` to its include path) and lists the provider in its manifest's
`depends`:

```json
"depends": { "me.combo-core": "^1.0" }
```

It then loads after the provider, and doesn't load if the provider is missing, refused, or
outside that version range. The first argument of `TGG_PROVIDER` is the provider's id with
every character that can't be in a C name turned into `_`. The last is the API's major
version: change it when a function's signature changes, and mods built against the old one
are refused instead of calling it wrong.

A mod that doesn't need another but does better with it (or tells the player to install it)
asks `tgg_mod_loaded("me.combo-core")`, from `TGG_INIT` on: the mod's version when it's
loaded, else `NULL`. To call its API when it's there, without listing it in `depends`, ask for
the function by its record's name, `"name@major"`, and cast it to the type the provider's header
gives:

```c
int (*count)(int port) = (int (*)(int)) tgg_mod_export("me.combo-core", "combo_count@1");
if (count != NULL) {
    tgg_log("combo %d", count(0));
}
```
