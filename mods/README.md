# The mod runtime

This directory is tgg-melee's mod loader, its API and its SDK. It's about how the runtime
works, for people changing it. To write mods, start with [docs/](../docs/README.md).

```text
include/tgg/mod.h       the API mods are written against
include/tgg/events.h    the events mods subscribe to
include/tgg/control.h   what mods call to drive the game: boot match, frame control (host/boot.c, host/control.c)
include/tgg/emit.h      how the port's own code emits events (not in the SDK)
include/tgg/check.h     TGG_CHECK, the fighter_check event at a check's call site (not in the SDK)
include/tgg/builtin.h   how a module is built into the executable (not in the SDK)
builtin/                the modules built into the executable (UCF, unlocks)
src/                    the core: loader, hook table, events and symbols, the same on every platform
src/platform.h          what the core needs from a platform
src/linux/              the Linux backend: ELF files, dlopen, mprotect, the System V dispatcher
src/windows/            the Windows backend: PE and COFF files, LoadLibrary, VirtualProtect, the Microsoft x64 dispatcher
src/arch/               what the processor decides: how a function's entry pad becomes a jump
cmake/                  how the port's build marks the game and writes the SDK
tools/tgg_symbols.c     the game's symbol list, the table the loader hands mods, and the mods' header, from its objects
tools/tgg_fnaddr.c      the build's warning for a mod taking a game function's address, from its objects
tests/                  the runtime's tests, against a stand-in game
examples/               example mods, each laid out as its own repository
```

[docs/package-format.md](../docs/package-format.md) specifies the records, the SDK, the
manifest and packages.

## How it works

The game is compiled with an entry pad on every function: five no-op bytes at its start.
Before the game starts, `main` loads the mods (`host/mods.c`, driving `src/tgg_mods.h`):

1. The built-in modules register, from records in the executable, except those turned off.
2. Each mods folder's manifest is read, and its library's records are read from the file
   without loading it. A mod built for another game layout or API, or naming a game
   symbol the game doesn't have, is refused here, before any of its code runs.
3. Each mod's files are converted to the native layout (cached). A mod whose own archive,
   or any file but a menu or trophy one, doesn't convert is refused.
4. The load order is fixed: mods by id, bytewise, except that a mod loads after every mod
   it depends on, and built-in modules come first. A mod whose dependency is missing,
   refused or out of range is refused, and so is one that replaces a function an earlier
   mod replaces or imports something its provider doesn't export.
5. The accepted libraries load (`dlopen`) in that order, their imports and game symbols are
   filled (below), and each hooked function's entry pad becomes a jump to the dispatcher
   (the backend's assembly, `src/linux/sysv_x86_64.S`). Every call reaches the hooks, direct or through a function pointer.
   The function's own code is never touched, so it stays callable as the original.
6. The accepted mods' files are served through aurora's disc overlay; for a path more than
   one replaces, the later mod in load order wins.
7. Each mod's `TGG_INIT` runs, in load order, and the mod-set id is computed from the
   counted mods (every mod with code, and a mod of files alone only when one of its
   files can affect play) and their files.

Refusal is per mod and the log says why. A refused mod's library is never loaded.

## Core and backends

Every rule lives in the core, which has no operating system calls of its own: manifests,
versions, ordering, conflicts, records and their checks, the hook table and what runs around
a hook, events, state, the mod-set id, logging, and how a name becomes a symbol
(`src/loader.c`, `hooks.c`, `events.c`, `symtab.c`). `src/platform.h` is the whole
interface a platform answers:

| Area | What the backend does |
|---|---|
| File formats | copies the records out of a library's file before it is loaded; lists the executable's static symbols with their source files |
| Loading | loads and unloads a library, says where its image starts, says which image holds an address |
| The executable | where it starts, and where its built-in modules' records are |
| Memory | page size, memory within jump range of the game, page protection |
| Directories | lists a folder, tells folders from files |
| The dispatcher | `tgg_dispatch` and `tgg_call` in assembly for the platform's calling convention, and `abi.h` with the register block both fill |

`src/arch/x86_64.c` is the processor's part: it finds the entry pad, writes a stub that loads
the hook into r11 (free at a function's entry in both x86-64 conventions) and jumps to the
dispatcher, and turns the pad into a jump. The Linux backend is `src/linux/`: `elf.c` reads
the records, `os.c` does the rest, `sysv_x86_64.S` is the dispatcher.
The Windows backend is `src/windows/`: `pe.c` reads the records from a DLL's `tggdecls`
section (its virtual size, since the file pads it), `os.c` loads with `LoadLibraryEx` and allocates stubs with `VirtualAlloc` at addresses near the
game, and `win64_x86_64.S` is the dispatcher: four integer and four floating-point argument
registers, the 32 bytes of shadow space, and unwind directives so the crash handler can walk
through it. `CMakeLists.txt` picks the backend directory for the platform.

The built-in modules need to find their records. Linux's linker defines `__start_` and
`__stop_` symbols for a section named by a C identifier. PE has none, so each module brackets
its records with two padding records (magic 0, which readers skip) in `.tggd$<module>$a` and
`$z`, with the records in `$m`: the linker sorts input sections named with a `$` by what
follows it and joins them into one. The list of modules is bracketed the same way in `.tggb`.
Every marker is `aligned(8)`, since the compiler gives larger objects more alignment than
that, which would leave gaps the readers' stride doesn't expect.

The tests (`tests/`) use only `tgg_mods.h`, so they run against whatever backend is built.

## Built-in modules


The port's own features use the same records and the same loader as mods, as modules
compiled into the executable (`builtin/`, one source file each). They're checked, ordered
and loaded like any mod, before the mods folder's mods, so a mod can be refused for
conflicting with one, and a mod folder named by a built-in module's id is refused. A
module is on unless its environment variable is `0`, `off`, `no` or `false`, and one that's
off isn't loaded at all.

| Module | Turn it off | What it does |
|---|---|---|
| `tgg.ucf` 0.84.0 | `TGG_UCF=0` | UCF as Slippi's build of 0.84 has it: the eight codes (UCF Dashback, DBOOC SquatRv Fix, Pad Buffer + 1.0 Cardinals, SDI, Shield Drop, Shield Drop Extended, Shield SDI, Tumble) with their thresholds, frame windows and order against the game's own code. Not the CSS indicator text |
| `tgg.unlocks` 1.0.0 | `TGG_UNLOCK_ALL=0` | a new save starts with every character, stage, unlockable and trophy unlocked |

A module is one source file that defines `TGG_BUILTIN_MODULE` (a C identifier naming its
section of records) before including `tgg/builtin.h`, and has one
`TGG_BUILTIN(id, version, env)` record. Like any mod with code, a module counts toward the
mod-set id, `tgg.unlocks` too: it only writes save data, but nothing proves a save can't
reach a match. The build picks up
every `builtin/*.c`. A module uses only the public API: if one needs something the API
doesn't have, the API gets it.

## Events in the game

Each event in `TGG_EVENT_LIST` (`include/tgg/events.h`) gets a `tgg_emit_<name>` function
(`src/events.c`), which the game calls at the event's point under `TARGET_PC`. An emitter
with no subscribers costs a check of a count. Present events don't run while frames are
re-run. `fighter_check` sites use `TGG_CHECK(gobj, kind, vanilla)` (`include/tgg/check.h`),
which is the vanilla expression off PC, so the console build still matches.

Adding an event: add it to `TGG_EVENT_LIST`, emit it from the game under `TARGET_PC`, and
document it in [docs/events.md](../docs/events.md). A mod subscribing to an event the game
doesn't have is refused.

## How the game is compiled for hooks

`tgg_mod_game` (`cmake/TggGame.cmake`) compiles the game with
`-fpatchable-function-entry=5,0` for the entry pads, `-fPIC` so exported functions aren't
inlined into their callers, and `-fno-ipa-sra -fno-ipa-cp-clone -fno-partial-inlining
-fno-inline-functions-called-once -fno-inline-small-functions` so GCC doesn't make private
copies of statics or inline small functions into their callers. It links the runtime into
the executable with a table of the game's global functions and variables (less the names libc
and libm define), which the loader fills mods' slots from; the executable exports nothing for
mods to link against. It also links a table of the game's statics, "file.c" and name
each (`statics.c`, from `tgg-symbols`). The addresses are known only once the executable is linked,
so `tgg-statics` (`tools/tgg_statics.c`) reads them from the symbol table the link leaves and
writes them into the table in the file; the loader reads the table the first time a mod names
a static, so a release can strip the symbol table.

On Windows (MinGW GCC) there is no interposition, since every global binds to its own
definition, so `-fPIC` does nothing and exported functions could be inlined into their callers.
`-fno-inline-functions -fno-early-inlining` go with the flags above to keep them out of line.
`symbols.txt` still marks what the compiler inlined, from the objects' DWARF, and the
loader still warns about it. `tgg-statics` reads the COFF symbol table the link leaves.

`tgg-symbols` runs on the machine that builds, so a cross build compiles it with the host's
compiler. It reads COFF objects as well as ELF: the symbols come from the COFF symbol table,
and the DWARF goes into an ELF file made in memory with the debug sections (libdw reads ELF
only). It takes `--abi win64` for what returns through a hidden pointer there (a struct that
isn't 1, 2, 4 or 8 bytes).

## How a mod reaches the game

A mod doesn't link against the game, and no operating system loader looks anything up in the
executable: the loader hands over every address, the same way on every platform. Every mod
source is compiled with `game_imports.h` (written by `tgg-symbols` into the SDK, described in
`include/tgg/import.h`) first:

- A game function keeps its name in the source and gets `tgg_fn_<name>` in the object file
  (`#pragma redefine_extname`). The mod's import object defines that as one jump through a
  slot, so calls and function pointers, static initializers included, work as written. The
  cost of a call is that jump.
- A game variable some header declares becomes a pointer in a slot, `tgg_gd_<name>`, with a
  macro that dereferences it where the variable was. Reading, writing, taking the address and
  arrays work as written; a static initializer holding the variable's address doesn't, since
  that address isn't known until load. A name a header also uses as a field or parameter, or
  that no header declares, gets no macro (`tgg-symbols` checks the headers), and a mod
  reaches it with `TGG_GAME_SYMBOL`.

`tgg_add_mod` compiles the sources to objects, reads the undefined `tgg_fn_` and `tgg_gd_`
names from them (`cmake/TggImports.cmake`), writes the import object (one `TGG_IMPORT_FN` or
`TGG_IMPORT_DATA` line each) and links it in. Each line becomes a slot and a kind 7 record,
so the loader's check before loading (every symbol the game has) is the same one it makes for
`TGG_GAME_SYMBOL`, and it fills the slot from the table after loading, before any mod code
runs. The loader finds a symbol by name in that table (a binary search), or in the table of statics.

A function's address in a mod is its jump, not the game's function, so comparing a mod's
`foo` with a function pointer the game stored doesn't match with `==`. Calling it does, and so does
`TGG_GAME_FN(f)` (`tgg/mod.h`), which reads the slot (`tgg_gf_<name>`) for the game's own
address. The build warns where a mod uses the function as a value (`tools/tgg_fnaddr.c`, run
with the import step; `docs/package-format.md` has the rule).

GCC's early inliner still inlines trivial functions, and a call the compiler inlined never
reaches the entry pad. The loader refuses a hook on a static the compiler also copied
(`.constprop`, `.isra`, `.part`), and `symbols.txt` marks those `copied`. `tgg-symbols` also
reads the objects' DWARF (libdw) and marks functions that return a struct through a hidden
pointer `sret`, and functions with inlined call sites `inlined sites=N`. It writes the same
facts into `hookinfo.c`, which the executable links, so the loader can check a hook without
the SDK: it refuses a before or after hook on an `sret` function, and warns about an `inlined`
one (the hook only misses the inlined calls, which is no netplay risk). A function inlined at
every call site has no symbol, and the loader says so instead of "not a symbol of the game".

`tgg_mod_game` also writes the SDK to `<build>/tgg-melee-sdk` on every build, rewriting only
what changed (`cmake/TggSdk.cmake`): the game's headers, the game's source in `game/`, the mod
API, `layout.h`, `game_imports.h`, `tgg-game-sdk.json`, `symbols.txt`, `compile_flags.txt`,
`TggMod.cmake`, `TggImports.cmake` and `TggCheck.cmake`. The layout id hashes every game header the SDK ships and the game's compile options, so any change to one gives a new id
and mods are rebuilt. The port's own headers (`host/`) aren't shipped and don't count.

## Testing

```sh
ctest --test-dir build --output-on-failure
```

The `mods` test loads its mods and two built-in modules into a stand-in game marked by the
same `tgg_mod_game` (`tests/CMakeLists.txt` lists each test mod and what it checks):

- arguments reach hooks and the original unchanged, including stack and floating-point
  arguments, and hooks run in order across mods;
- a replacement works and can call the original;
- a mod loads after the mod it depends on, with its import set before its init;
- static functions and data are found by `file.c:symbol`, and an ambiguous plain name is
  refused;
- conflicting mods, mods built for another layout, mods with a missing import and mods
  depending on a refused mod are refused, and a refused mod's library is never loaded;
- an accepted mod's declared state is listed, and a mod of files alone loads;
- a built-in module loads before every mod, runs its init first, replaces a function, and
  keeps state; one that is off isn't loaded; a mod replacing the same function, or a folder
  with its id, is refused.

The `example-*` tests build each example against the SDK the build wrote.

## Synctest

`TGG_SYNCTEST=1` runs each logic frame of a match twice, from a saved state, and compares
checksums (`host/synctest.c`). It saves the game's `.data` and `.bss` (between
`host/game_begin.c` and `host/game_end.c`), MEM1, the converted archives, the host's sound
voices and every `TGG_STATE` variable. The checksum covers the frame counter, the RNG
seed, each fighter's and item's simulation values and every `TGG_STATE` variable, and
reports which part differs.

A frame runs with GX draw-done callbacks (aurora's FIFO thread) held until it ends, and no
audio mixed. Alarms and disc, ARAM and card completions run, so a frame that waits for a
transfer finishes. A frame in which one was posted or delivered, or an alarm set, cancelled
or fired (aurora's `aurora_async_posts` and the `aurora_*_deliver` return values,
`host_async_activity`), moved state outside the saved regions: it isn't rolled back or
compared. A frame that waits for the display is skipped the same way. The re-run delivers
nothing. Roughly one frame in ten is skipped, mostly fighter and item loads.

The cost is about 5.5 million instructions a frame, mostly copying MEM1 twice
(`TGG_FRAME_STATS` reports it).

## Limits

- Linux and Windows on x86-64. Another platform needs its own backend (above); macOS needs a
  Mach-O reader, `dlopen`, `mach_vm_protect` and `MAP_JIT` or the entitlement for patching text,
  and an AArch64 dispatcher, entry pads and stub writer in `src/arch/`.
- Hooks see at most eight stack arguments, variadic functions included. Long-double
  returns are not carried.
- A function that returns a struct in memory (on Linux larger than 16 bytes, or with a packed
  or long double field; on Windows any struct that isn't 1, 2, 4 or 8 bytes) takes a hidden
  pointer as its first argument, so before and after hooks on it are refused; a replacement
  has the real signature and is unaffected.
- On Windows `long` is 32 bits, so a hook's arguments are laid out as the game's code has them
  there, and a mod's code is MinGW GCC like the game's.
- There's no sandbox: mods are native code.
