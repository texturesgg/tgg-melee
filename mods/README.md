# Mods

tgg-melee loads native C mods from its mods folder at startup. A mod is a
folder named by its id, holding a `manifest.json` and any of: a library
(`mod.so`) whose code hooks game functions, `files/` that replace disc files,
and `assets/` of new files. Players add or remove mods by adding or removing
folders, with no rebuild. Linux x86-64 only for now.

This directory is the mod runtime and its SDK:

```text
include/tgg/mod.h     the API a mod is written against
include/tgg/events.h  the events mods subscribe to
include/tgg/emit.h    how the port's own code emits them (not in the SDK)
include/tgg/builtin.h how a module is built into the executable (not in the SDK)
builtin/              the modules built into the executable (UCF, unlocks)
src/                  the loader, the hook table and the x86-64 dispatcher
cmake/                how the port's build marks the game and writes the SDK
tools/tgg_symbols.c   the game's symbol list and export list, from its objects
tests/                the runtime's tests, against a stand-in game
examples/             two mods, each laid out as its own repository
docs/package-format.md  records, manifests, the SDK and packages, for tools
```

## How it works

The game is compiled with an entry pad on every function: five no-op bytes at
its start. Before the game starts, `main` loads the mods
(`host/mods.c`, driving `src/tgg_mods.h`):

1. Each folder's manifest is read, and its library's records are read from the
   file without loading it. A mod built for another game layout or API, or
   naming a game symbol the game doesn't have, is refused here, before any of
   its code runs.
2. Each mod's files are converted to the native layout (cached). A mod whose
   gameplay file or own archive doesn't convert is refused.
3. The load order is fixed: mods by id, bytewise, except that a mod loads after
   every mod it depends on. A mod whose dependency is missing, refused or out
   of range is refused, and so is one that replaces a function an earlier mod
   replaces or imports something its provider doesn't export.
4. The accepted libraries load (`dlopen`) in that order, their imports and game
   symbols are filled, and each hooked function's entry pad becomes a jump.
   Every call reaches the hooks, direct or through a function pointer. The
   function's own code is never touched, so it stays callable as the original.
5. The accepted mods' files are served through aurora's disc overlay; for a
   path more than one replaces, the later mod in load order wins.
6. Each mod's `TGG_INIT` runs, in load order.

Refusal is per mod and the log says why. A hooked call runs every before hook
in load order, then the function or its one replacement, then every after
hook. The caller gets the function's return value.

`TGG_MODS_DIR` names the mods folder (default `<data dir>/tgg-melee/mods`).
Folders starting with a dot are skipped, which is how a mod is turned off.

## Built-in modules

The port's own features use the same records and the same loader as mods, as
modules compiled into the executable (`builtin/`, one source file each). They
register first, are checked, ordered and loaded like any mod, and load before
the mods folder's mods, so a mod can be refused for conflicting with one (both
replace a function) as with another mod, and a mod folder named by a built-in
module's id is refused. A module is on unless its environment variable says
otherwise, and one that is off isn't loaded at all, so a mod may replace what it
would have. Until there is a settings page, the variables are the only switch:

| Module | On by default | Turn it off | What it does |
|---|---|---|---|
| `tgg.ucf` 0.84.0 | yes | `TGG_UCF=0` | UCF, as Slippi's build of 0.84 has it: dashback, shield drop (and its extended form), the pad buffer's 1.0 cardinals, SDI and shield SDI, tumble, and the crouch release fix. Gameplay |
| `tgg.unlocks` 1.0.0 | yes | `TGG_UNLOCK_ALL=0` | a new save starts with every character, stage, unlockable and trophy flag unlocked. Cosmetic |

A variable set to `0`, `off`, `no` or `false` (any case) turns its module off.
A gameplay module is part of the mod-set id by its id and version, so peers
with UCF on and off, or on different UCF versions, don't match; a cosmetic one
isn't. The log lists each built-in module as `built in`.

`tgg.ucf` follows the eight codes of Slippi's UCF 0.84 (UCF Dashback, DBOOC SquatRv Fix,
Pad Buffer + 1.0 Cardinals, SDI, Shield Drop, Shield Drop Extended, Shield SDI and
Tumble), with their thresholds, frame windows and order against the game's own
code. Not included: the CSS indicator text. It keeps the raw stick history of each
controller port in `TGG_STATE`, subscribes to `fighter_input`, `fighter_turn` and
`fighter_check`, and replaces the two spot dodge checks (`ftCo_80099794`,
`ftCo_8009980C`), so a mod replacing either is refused while it is on.

A module declares itself with `TGG_BUILTIN_MODULE` (a C identifier naming its
section of records) and one `TGG_BUILTIN(id, version, TGG_GAMEPLAY or
TGG_COSMETIC, env)` record (`include/tgg/builtin.h`).

## Writing a mod

A mod includes `tgg/mod.h`, then the game headers it needs:

```c
#include "tgg/mod.h"

#include <melee/ft/fighter.h>
#include <melee/ft/kinds/ftCommon/ftCo_Landing.h>
#include <melee/ft/types.h>

/* Before and after hooks take the function's parameters and return void. */
static void after_landing(Fighter_GObj* gobj) { /* ... */ }
TGG_AFTER(ftCo_Landing_IASA, after_landing);

/* A replacement has the function's exact type, checked at compile time. */
static void landing(Fighter_GObj* gobj)
{
    if (GET_FIGHTER(gobj)->cur_anim_frame < 8.0f) {
        return;
    }
    TGG_ORIGINAL(ftCo_Landing_IASA)(gobj);
}
TGG_REPLACE(ftCo_Landing_IASA, landing);

/* Optional: runs once, in load order, before the game starts. */
static void init(void) { tgg_log("online"); }
TGG_INIT(init);
```

`tgg_log` writes a line to the game's log after the mod's id. The hooked
function must be declared by the headers the mod includes, so a misspelled
name fails to compile.

### Static functions and data

Much of the game's state is static, such as the character-select icon table,
along with some helper functions. No header declares them. A mod names a
static by string, as `file.c:symbol`:

```c
TGG_AFTER_NAMED("mncharsel.c:css_pal_header", after_pal_header);

static CSSIcon (*icons)[26];
TGG_GAME_SYMBOL(icons, "mncharsel.c:icons");    /* set before TGG_INIT runs */
```

`TGG_BEFORE_NAMED`, `TGG_AFTER_NAMED`, `TGG_REPLACE_NAMED`, and
`TGG_ORIGINAL_NAMED(type, name)` work like their identifier forms, without the
compile-time checks. A plain name also works when only one file has a static
by that name; hundreds of names repeat across files, so an ambiguous plain
name is refused. The SDK's `symbols.txt` lists every name a mod can use. The
executable keeps its symbol table, which the loader reads the first time a mod
names a static.

### Events

An event is a point in the game where it calls into mods (`tgg/events.h`).
A mod subscribes with a record, type-checked against the event:

```c
#include "tgg/events.h"

static void on_damaged(Fighter_GObj* gobj, const tgg_damage* dmg) { /* ... */ }
TGG_ON(fighter_damaged, on_damaged);
```

| Event | Phase | When |
|---|---|---|
| `tick` | sim | each logic frame, before the game's objects run, in every scene |
| `frame` | present | once per displayed frame |
| `match_start` | sim | a match of any mode is set up |
| `match_end` | sim | a match scene is leaving |
| `fighter_spawn` | sim | a fighter appears (match start, after a KO) |
| `fighter_input` | sim | a fighter's input was read and is about to be acted on; adjustable |
| `fighter_update` | sim | after each fighter's update |
| `fighter_turn` | sim | a tilt turn that hasn't turned yet checks its input; adjustable |
| `fighter_check` | sim | the game is about to decide one of its input checks (SDI, tumble, crouch release, platform drop); adjustable |
| `fighter_damage` | sim | before damage is added to a fighter's percent; adjustable |
| `fighter_damaged` | sim | after it was added |

Subscribers run in load order, and the lists are fixed when the mods load. A
`const` pointer is for reading; a pointer to a `tgg_*` struct may be changed,
and each subscriber sees the previous one's change. A mod subscribing to an
event it may change (`fighter_input`, `fighter_turn`, `fighter_check`, `fighter_damage`) counts as gameplay. SIM events run
again when frames are re-run after a rollback; PRESENT events don't. An event
nobody subscribes to costs the game a check of a count. `tgg_in_match()` is
nonzero from `match_start` to `match_end`.

### Mods that build on each other

A core mod declares its API once, in a header it ships under `include/`:

```c
/* ref_core.h */
#define REF_CORE TGG_PROVIDER(ref_core, "ref.core", 1)
TGG_API(REF_CORE, int, register_clone, (int base_kind, const char* name));
```

`ref.core` defines `register_clone` as an ordinary function, and the compiler
checks it against the header. Another mod lists `"ref.core"` in its manifest's
`depends`, includes the header and calls `register_clone(...)`. The build tells
the two apart: it defines `TGG_SELF_ref_core` in `ref.core` only, where
`ref_core` is the id with every character that can't be in a C identifier
turned into `_`. A mod doesn't load if its provider doesn't, or offers another
major version. Bump the major version when a signature changes.

### State and rollback

Rollback saves the game's memory and restores it to re-run frames. Anything a
mod keeps in its own variables across frames is outside that memory, so the
mod declares it:

```c
static struct { int combo; float meter[4]; } state;
TGG_STATE(state);
```

State a mod writes into game memory, such as fighter fields or
`TGG_GAME_SYMBOL` data, needs nothing. Hooks run again while frames are re-run;
`tgg_resim()` tells them so, and `tgg_log` drops lines then on its own.

## Building a mod

Each build of the port writes the SDK to `<build>/tgg-melee-sdk`, a folder that
can move anywhere: the API and game headers, the flags the game is compiled
with, the layout id, `symbols.txt`, and `TggMod.cmake`. A mod lives in its own
repository:

```text
manifest.json
src/            every src/**/*.c is compiled, in sorted order
include/        headers other mods use (providers only)
files/          replacements of disc files, by disc path
assets/         new files, at /mods/<id>/ on the disc
CMakeLists.txt
```

```cmake
cmake_minimum_required(VERSION 3.25)
project(landing-lag-x2 LANGUAGES C)

set(TGG_SDK "" CACHE PATH "tgg-melee's mod SDK")
include("${TGG_SDK}/TggMod.cmake")
tgg_use_sdk("${TGG_SDK}")
tgg_add_mod(landing-lag-x2)
```

```sh
cmake -S . -B build -G Ninja -DTGG_SDK=<tgg-melee build>/tgg-melee-sdk
cmake --build build      # the mod is in build/mods/<id>/
```

`tgg_add_mod` compiles with the game's include path, definitions and options
(gnu17, the port's `stdbool.h` first, so `bool` is the game's 4-byte int) and
`-O2`, so the mod's view of every game struct matches the game's, and stamps in
the layout id and API version. `tgg/mod.h` fails to compile if `bool` isn't 4
bytes. Any other build tool can read the SDK's `tgg-game-sdk.json` instead.

The game computes with its own math: the console's `sinf`, `cosf`, `tanf`,
`logf`, and the game's `atanf`, `atan2f`, `acosf`, `asinf`, `powf`, `expf`. The
SDK's `math.h` (the port's `host/compat/math.h`) maps those names to the
game's functions (`melee_sinf` and so on), so a gameplay mod computes with the
same math as the game, and gets the same bits on every platform. `sqrtf`,
`sqrt` and `fmodf` stay the C library's: IEEE makes them exact everywhere.

A compiled mod fits only the game layout it was built against: any change to a
game header the SDK ships gives a new layout id, and mods are rebuilt for it. The
SDK ships the game's headers and the platform headers they include, not the
port's own (`host/`), so changing those changes no mod's layout.

`examples/` holds three mods:

- `damage-log` is cosmetic. It logs each match and every hit's damage, from
  three events, with a hit count in `TGG_STATE`.

- `lcancel-trainer` is cosmetic. It logs whether each aerial landing was
  L-canceled.
- `landing-lag-x2` is gameplay. It replaces the plain-landing check and calls
  the original, so a plain landing can be acted out of after twice the
  fighter's landing lag.

## How the game is compiled for hooks

`tgg_mod_game` (`cmake/TggGame.cmake`) compiles the game with
`-fpatchable-function-entry=5,0` for the entry pads, `-fPIC` so exported
functions aren't inlined into their callers, and `-fno-ipa-sra
-fno-ipa-cp-clone -fno-partial-inlining -fno-inline-functions-called-once
-fno-inline-small-functions` so GCC doesn't make private copies of statics or
inline small functions into their callers. It links the runtime into the
executable and exports the game's global functions and variables (less the
names libc and libm define), which mods link against.

GCC's early inliner still inlines trivial functions, and a call the compiler
inlined never reaches the entry pad. The loader refuses a hook on a static the
compiler also copied (`.constprop`, `.isra`, `.part`), and `symbols.txt` marks
those `copied`. Functions with inlined call sites aren't flagged yet.

## Testing

```sh
ctest --test-dir build --output-on-failure
```

The `mods` test loads its mods and two built-in modules into a stand-in game marked by the same
`tgg_mod_game` and checks:

- arguments reach hooks and the original unchanged, including stack and
  floating-point arguments, and hooks run in order across mods;
- a replacement works and can call the original;
- a mod loads after the mod it depends on, with its import set before its
  init;
- static functions and data are found by `file.c:symbol`, and an ambiguous
  plain name is refused;
- conflicting mods, mods built for another layout, mods with a missing
  import and mods depending on a refused mod are refused, and a refused mod's
  library is never loaded;
- an accepted mod's declared state is listed, and a mod of files alone loads;
- a built-in module loads before every mod, runs its init first, replaces a
  function, and keeps state; one that is off isn't loaded; a mod replacing the
  same function, or a folder with its id, is refused.

The `example-*` tests build each example against the SDK the build wrote.

## Synctest

`TGG_SYNCTEST=1` runs each logic frame of a match twice, from a saved state,
and compares checksums (`host/synctest.c`). It saves the game's `.data` and
`.bss` (between `host/game_begin.c` and `host/game_end.c`), MEM1, the
converted archives, the host's sound voices and every `TGG_STATE` variable.
The checksum covers the frame counter, the RNG seed, each fighter's and
item's simulation values and every `TGG_STATE` variable, and reports which
part differs.

A frame runs with GX draw-done callbacks (aurora's FIFO thread) held until it
ends, and no audio mixed. Alarms and disc, ARAM and card completions run, so a
frame that waits for a transfer finishes. A frame in which one was posted or
delivered, or an alarm set, cancelled or fired (aurora's `aurora_async_posts`
and the `aurora_*_deliver` return values, `host_async_activity`), moved state
outside the saved regions: it isn't rolled back or compared. A frame that
waits for the display is skipped the same way. The re-run delivers nothing.
Roughly one frame in ten is skipped, mostly fighter and item loads.

The cost is about 5.5 million instructions a frame, mostly copying MEM1 twice
(`TGG_FRAME_STATS` reports it).

## Limits

- Linux x86-64 only. Windows and macOS need their own loader and dispatcher.
- Hooks see at most eight stack arguments, variadic functions included.
  Long-double returns are not carried.
- A function that returns a struct larger than 16 bytes takes a hidden pointer
  as its first argument. Its before and after hooks see that pointer first and
  every argument one place later; a replacement has the real signature and is
  unaffected.
- There's no sandbox: mods are native code.
