---
title: Package format (tgg-melee/1)
label: Package format
description: Archive layout, manifest fields, and SDK metadata for tools and registries.
---

# Package format (tgg-melee/1)

What tools, installers and registries read from a mod and from a tgg-melee
build. Every value here except the author's manifest fields comes from the
compiled code, so tools can compute conflicts and compatibility without
trusting a manifest.

## Records

A mod's library carries one record per declaration in a section named
`tggdecls`. The macros in `tgg/mod.h` emit them; every source file also emits
the target and API version, and a game-tier one the layout id ([tiers](tiers.md)): a
library without a layout record is stable-tier. Records are 136 bytes, little-endian
and 8-byte aligned. An entry whose magic is 0 is padding a linker may insert;
readers skip it. The section's bounds come from the file's section headers (an
ELF section's size; a PE section's virtual size, since the file pads it), which is
how the loader reads the records before loading the library, and where the loaded copy is
found after. The library is a shared object on Linux and a DLL on Windows.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `0x31474754` ("TGG1") |
| 4 | 4 | kind, below |
| 8 | 120 | NUL-terminated string |
| 128 | 8 | pointer, relocated at load time; tools ignore it |

| Kind | Declares | String | Pointer |
|---|---|---|---|
| 1-3 | before, after, replace hook | the hooked game symbol | the hook or replacement |
| 4 | game layout | the layout id | none |
| 5 | export | `name@major` (`TGG_API`), or a name without `/` | the exported function |
| 6 | import | `provider-id/name@major`, the name as exported | the pointer the loader fills |
| 7 | game symbol | a game symbol | the pointer the loader fills with its address; the import object's records for the game functions and variables a mod uses are this kind too |
| 8 | target | the target triple, as in the SDK | none |
| 9 | state | the variable's name, at most 111 bytes; see below | the variable |
| 10 | event subscription | the event's name, from `tgg/events.h` | the subscriber |
| 11 | content | `<kind>:<id>`, such as `screen:browser` (`TGG_SCREEN`, `tgg/screen.h`) | its description |
| 12 | setting | the setting's key (`tgg/settings.h`) | its `tgg_setting` |
| 13 | init function | empty | the function |
| 14 | API version | `major.minor`: the minor it was built for (`TGG_API_TARGET_MINOR`) | none |
| 15 | experimental | `experimental`: built with `TGG_EXPERIMENTAL` | none |

A kind 9 record's name is NUL-terminated within bytes 8-119, and bytes 120-127
hold the variable's size, a little-endian 64-bit integer. Rollback saves and
restores those bytes along with the game's memory.

A game symbol in kinds 1-3 and 7 is a plain name or `file.c:name`. A plain
name means the symbol the game exports, or else the one static with that name;
if more than one file has a static with that name, the mod is refused.
`file.c:name` is the static `name` in the source file `file.c`, named without
its directory, as the game's source files are named. The loader refuses a mod
that names a symbol the game doesn't have, and a hook on a static the compiler
also copied for some callers (a local `name.constprop.N`, `name.isra.N` or
`name.part.N` in its file), since the hook would miss those calls. Kind 7
records don't appear in the manifest, and two mods naming one symbol never
conflict.

The loader refuses a library without a target and API version, one whose target
differs from the game's, one whose layout id (a game-tier library) differs from the
game's, one built for another API major or a newer minor, one with an experimental
record built for any other minor, one with more than one init function, one subscribing to an event
the game doesn't have, and one with a record kind it doesn't know. A library
without a layout id is stable-tier, and is refused if it has a hook, names a game
symbol, or adds a stage.

## Game layout id

The build derives the id: the first 16 hex digits of a SHA-256 over

- every header on the game's include path, by the place of its directory
  on the path, its path within it and its code: comments and whitespace don't
  count, every token does (the `.c` files in `game/` don't count);
- the game's compile definitions and options, without the flags only the game
  gets (entry pads, `-fPIC` on Linux, the inlining flags);
- the compiler family, target processor (`x86_64` or `aarch64`, whatever the platform calls
  it) and pointer size;
- the target triple: the C compiler's `-dumpmachine`, without a vendor field
  of `unknown` or `pc`, e.g. `x86_64-linux-gnu`. MinGW's `x86_64-w64-mingw32` is
  `x86_64-windows-gnu`, and macOS's `aarch64-apple-darwin24` is `aarch64-apple-darwin`.

A change to a game header's code gives a new id, and game-tier mods must be rebuilt; a
comment doesn't. A stable-tier mod carries no layout id and keeps loading. The API version
isn't in the id: the loader checks it on its own, against every mod. The API's own headers
(`tgg/` and `tgg/game/`) and the mod build scripts are pinned by `mods/api.lock`, a hash of
each for the API version, and a build whose API differs
stops until the change is a new minor (an addition), a new major (anything a built mod
would trip on), or relocked as one built mods still fit (`TGG_API_RELOCK=1` for one
build).

## SDK

The port's build writes the SDK to `<build>/tgg-melee-sdk/`, and each release ships it as an
archive of its own, which `tgg sdk install` unpacks to `~/.local/share/tgg/sdks/<layout id>/`
(`tgg sdk path` prints it). Every path in it is relative to the folder, so the folder can move:

```text
tgg-game-sdk.json     what a mod is compiled with, below
symbols.txt           the game's symbols, below
TggMod.cmake          tgg_use_sdk and tgg_add_mod, for CMake projects
TggCheck.cmake        the check tgg_add_mod runs on each library it builds
TggImports.cmake      what tgg_add_mod runs between compiling a mod and linking it
tools/tgg_fnaddr.c    the check for game function addresses, built for the host
tools/macos-as.sh     macOS only: the assembler filter GCC builds mods through
toolchain.cmake       macOS only: the CMake toolchain file mods are built with
examples/             the example mods, the template among them
docs/                 these docs
compile_flags.txt     the flags, for clangd and other editors reading the SDK
game/                 the game's source directory, whole: headers and code
include/game/<n>/     the headers of the game's other include directories
include/tgg/          the mod API (mod.h, events.h, control.h), target.h, imports.h and game_imports.h
include/tgg/internal/ import.h and glibc.h, which the build uses and mods never include
include/tgg/game/     the game tier's API (hooks.h, bridge.h), and layout.h
```

The docs in `docs/` are the repository's `docs/`, copied on every build, so the SDK archive
carries them. A link that leaves the docs folder goes to the SDK's own copy of the same
thing, one folder up from `docs/` as in the repository: the repository's `mods/examples`,
`mods/include/tgg` and `game/src` are `examples/`, `include/tgg/` and `game/` in the SDK, and the build rewrites those links when it copies the pages.

A build tool reads `tgg-game-sdk.json`:

```json
{
  "api": "tgg-melee/1",
  "api_version": "1.0",
  "name": "tgg-melee",
  "version": "0.1.0",
  "game_abi": "9a90bcd78a9a2256",
  "compiler": "GNU",
  "compiler_version": "15.3.0",
  "processor": "x86_64",
  "target": "x86_64-linux-gnu",
  "include_dirs": ["include/game/0", "include/game/1", "game", "include/game/3", "include"],
  "definitions": ["TARGET_PC", "bool=int"],
  "options": ["-std=gnu17", "-Wno-error=incompatible-pointer-types", "-fno-strict-aliasing", "-fwrapv", "-ftrivial-auto-var-init=zero", "-ffp-contract=off", "-fno-fast-math"],
  "force_includes": ["include/tgg/game_imports.h", "include/tgg/internal/glibc.h", "include/tgg/game/tier.h"],
  "libraries": ["m"],
  "glibc": "2.34",
  "symbols": "symbols.txt",
  "stable": {
    "include_dirs": ["include"],
    "definitions": [],
    "options": ["-std=gnu17", "..."],
    "force_includes": ["include/tgg/imports.h", "include/tgg/internal/glibc.h"]
  }
}
```

| Field | Meaning |
|---|---|
| `api`, `api_version` | the manifest API and the mod API's `major.minor` |
| `version` | the game's version (`dev` for a build that isn't a release) |
| `game_abi` | the layout id; `include/tgg/game/layout.h` defines it for game-tier mods |
| `compiler`, `processor`, `target` | build with the same |
| `compiler_version` | the GCC the game was built with. Any GCC from 12 on builds mods that fit: the x86-64 ABI fixes the layout |
| `include_dirs` | in order: the game's include directories (the first holds the port's `stdbool.h`; `game` is the game's source), then `include`, which holds `tgg/` |
| `definitions` | `NAME` or `NAME=value` |
| `options` | compiler options; none names a file |
| `force_includes` | headers every source is compiled with (`-include`) |
| `libraries` | libraries every mod links (`-l`) |
| `glibc` | the oldest glibc the game runs on: no mod may need a newer symbol version (empty on Windows) |
| `symbols` | the symbol list, below |
| `stable` | how a stable-tier mod is built: only `include`, no game definitions, the runtime's imports alone (`imports.h`) and the same code options ([tiers](tiers.md)). The fields above are for game-tier mods |

A mod is every `src/**/*.c` of its repository, in sorted order, compiled with
those fields plus `-shared -fPIC -fvisibility=hidden -O2` into one library,
with `TGG_SELF_<token>=1` defined, where `<token>` is the mod's id with every
character other than `A-Z`, `a-z`, `0-9` and `_` replaced by `_`, and a `_` in
front if it starts with a digit (CMake's `MAKE_C_IDENTIFIER`). It turns the
mod's own `TGG_API` declarations into exports. `TggMod.cmake` does this for
CMake projects.

On Windows the same fields describe the Windows SDK: the target is `x86_64-windows-gnu`,
`force_includes` is `game_imports.h` alone, `libraries` is empty and `glibc` is empty. A mod is
built with the MinGW-w64 GCC the game is built with, `-shared` and the same flags but without
`-fPIC`, into a DLL with no exports, `mod.dll`, which links the C runtime the game links
(msvcrt) and no other library. The flags include `-mno-ms-bitfields`, so bit-fields are laid
out as on Linux.

On macOS the target is `aarch64-apple-darwin` and `glibc` is empty. A mod is built with
Homebrew's GCC (`gcc-15`, else 16 or 14) for C, through `tools/macos-as.sh`, into a bundle
named `mod.so`. CMake projects pass the SDK's `toolchain.cmake` as `CMAKE_TOOLCHAIN_FILE`; it
finds that GCC (or the one `TGG_MACOS_GCC` names) and the macOS SDK through `xcrun`, so it needs
the Xcode command line tools.

`tgg/internal/glibc.h` binds calls to glibc functions that newer glibc releases gave
new symbol versions (`acosf`, and `strtol` under `_GNU_SOURCE`) to their
oldest versions, so a mod built against any glibc loads on the oldest one the
game runs on. The math functions' old versions are in libm, hence `-lm`.

A library takes nothing from the game by name. Every source is compiled with
`include/tgg/game_imports.h`, which gives each game function the object-file name
`tgg_fn_<name>` and turns each game variable a header declares cleanly into a pointer,
`tgg_gd_<name>`. The build reads those undefined names from the objects and links in an
import object that defines them (`include/tgg/internal/import.h`: `TGG_IMPORT_FN(name)` and
`TGG_IMPORT_DATA(name)` per name), each a slot and a kind 7 record; `TggImports.cmake` writes
it for CMake projects. The loader fills the slots from its own table, so the only undefined
symbols a library keeps are the C library's. A library loads only if the game has every symbol
it names, and no glibc version it needs is newer than `glibc`. `TggCheck.cmake` checks that
nothing else is undefined and the versions after each build, and a library that fails is

A game function's address in a mod is the import object's jump, so comparing it with a
pointer the game stored is silently false. The build warns where a mod takes one
(`tools/tgg_fnaddr.c`, built for the host and run on the mod's objects with the import step;
the SDK ships its source in `tools/`). The rule, for a reimplementation: read every
relocation of each object in a section that is loaded (ELF `SHF_ALLOC`; COFF not discardable,
which leaves out debug info) whose symbol is named `tgg_fn_<name>`. It is a call, and silent,
when all of these hold: the section is code (ELF `SHF_EXECINSTR`; COFF `CNT_CODE` or
`MEM_EXECUTE`); the relocation is 32-bit PC-relative (ELF `R_X86_64_PC32`, `PLT32`,
`GOTPCREL`, `GOTPCRELX`, `REX_GOTPCRELX`; COFF `IMAGE_REL_AMD64_REL32`, never `REL32_1` to
`REL32_5`, which carry an immediate after the field); and the bytes before the field are
`e8` or `e9` (call, jmp), `0f 80` to `0f 8f` (jcc), or `ff 15` or `ff 25` (call or jmp
through the GOT). Anything else uses the function as a value, one warning each: a `lea` or `mov` in
code, an absolute relocation (ELF `R_X86_64_64`, `32`, `32S`; COFF `ADDR64`, `ADDR32`,
`ADDR32NB`) in code or data, a static table or initializer. The line names the source file
(the ELF `FILE` symbol, the COFF `.file` record) and the function or object around the
site (the symbol that covers the offset, the nearest one before it in COFF), the section
when there is none, then the game function and what to do. A mod avoids the warning with
`TGG_GAME_FN(f)` (`tgg/mod.h`), which reads the slot `tgg_gf_<name>`, so it leaves no
`tgg_fn_` relocation. `TggImports.cmake` collects
`tgg_gf_` names as imports as well as `tgg_fn_`. The warning is not an error, and the
build's examples and template have none.
deleted.

`symbols.txt` lists the game's functions and variables, one per line: `func`
or `data`, then the name a record uses (`file.c:name` for a static), then
flags: `copied` for a static function the compiler also copied, which can't
be hooked, `local` for a global the game doesn't export (a name libc
defines), which mods can't link against, and `runtime` for a function of the
mod runtime (`tgg_log_`), which mods call and can't hook. Two flags come from the
game's debug info: `sret` for a function that returns a struct through a hidden pointer
(a before or after hook on it is refused), and `inlined` for a function with call sites the
compiler inlined, followed by `sites=N` with their count (a hook on it loads with a
warning). The flags come in the order `copied`, `sret`, `inlined sites=N`, `local`. A
function the compiler inlined at every call has no line at all.

### What tgg relies on

`tgg mod build` and `tgg mod dev` don't compile mods themselves. They write a small CMake
project and build it with the SDK's own `TggMod.cmake`, so each SDK builds mods its own
way. That makes these parts of the SDK a contract with every released `tgg`:

- `tgg_use_sdk(<sdk dir>)` and `tgg_add_mod(<target> MANIFEST <manifest.json> SOURCES
  <files>...)`, with `cmake_minimum_required(VERSION 3.25)` enough to use them.
- `TGG_MODS_DIR` read as a normal CMake variable, and the built library landing in
  `${TGG_MODS_DIR}/<id>/<library>` (`mod.so`, or `mod.dll` on Windows).
- `TGG_MOD_DEBUG=ON` for a debug build.
- `compile_commands.json` written to the build directory.
- On macOS, `toolchain.cmake` at the SDK's root, passed as `CMAKE_TOOLCHAIN_FILE`, and
  `TGG_MACOS_GCC` naming the GCC when tgg knows it.
- A provider's `include/` beside its manifest on its own include path, wherever the CMake
  project is.

Changing any of these needs a matching change to `tgg`.

## Port section

The executable has a section named `tgg_port` holding five NUL-terminated
strings: `tgg-melee/1`, the layout id, `tgg-melee`, the target triple and the
game's version. Installers read it to tell which packages fit a build.
`tgg-melee --version` prints the same.

## Manifest

`manifest.json` sits beside the library in the installed folder and in the
package zip. The loader reads `api`, `id`, `version`, `script`, `depends`,
`content`, `settings` and, for a script mod, `api_version`. A manifest with a
`netplay` or `entry` field is refused: the loader works out what counts toward
the mod-set id itself, and the library is always `mod.so` (`mod.dll` on
Windows). It ignores any other field.

| Field | Written by | Meaning |
|---|---|---|
| `api` | author | `tgg-melee/1` |
| `id` | author | 1 to 64 of `a-z`, `0-9`, `.`, `-`, `_`; names the installed folder |
| `name` | author | shown to players |
| `version` | author | a [semantic version](https://semver.org); enters the mod-set id as written |
| `depends` | author | `{ "mod-id": "range" }` for every mod this one needs, imports included |
| `description`, `license` | author | optional |
| `tier` | author or packer | `stable` or `game`, the library's [tier](tiers.md). The packer writes it from the library (`game` when it carries a layout record); an author who writes it first pins it, and the build and packer refuse a library that doesn't match |
| `game_abi`, `target` | packer | the library's layout id (game tier only) and target triple |
| `hooks` | packer | `before`, `after`, `replaces`: game symbol lists read from the library |
| `exports`, `imports` | packer | read from the library |
| `state` | packer | total bytes of the library's kind 9 records; absent when 0 |
| `sim_writes` | packer | what the library can change in a match through the API, from the SDK's record beside it (`sim-writes.txt`): `call <function>` for each call it makes and `event <name>` for each event it subscribes to that the [curated table](../reference/curated.md) marks as reaching a match (`gameplay`), and the game tier's events that hand it the game's input. Each must be one of the library's imports or events. A game-tier library can change more through its hooks. Recorded, not enforced |
| `files` | packer | the mod's files, sorted by path: `{"path": "PlMrNr.dat", "size": 473526, "sha256": "<hex>"}` |
| `source` | registry builder | the commit of the reviewed source textures.gg built the package from (40 hex digits); enters the cross-platform id (`tgg_mod_set_versions`). Absent elsewhere |
| `script` | author | `true` for a [script mod](../concepts/sim-and-view.md): Luau under `scripts/`, no library |
| `settings` | author | a script mod's settings ([scripts.md](../concepts/sim-and-view.md)) |
| `scripts` | packer | a script mod's files under `scripts/`, as `files` lists them: exactly the ones the port reads |
| `uses` | packer | a script mod's list, from `tgg-script pack`: `tgg.<name>`, `on <event>`, `change <event>`. For stores and reviews; the port lists the scripts itself at load |
| `api_version` | packer | the oldest mod API `major.minor` the mod loads on: the minor a library was built for (`tgg mod build` picks the oldest it compiles for), or the newest `since` of what a script mod uses |
| `experimental` | author or packer | `true` when the library was built with `TGG_EXPERIMENTAL` (kind 15): it loads only on the minor `api_version` names. Absent otherwise |
| `content`, `slippi` | author | what the mod adds and the Slippi codes it does the same as ([manifest](../reference/manifest.md#content)) |
| `class` | registry builder | `display` when textures.gg's review found it only changes what a player sees; then it stays out of the mod-set id while its library replaces nothing and doesn't use `pad_read`. Absent elsewhere |

A range is a version (`1.2.3`, exactly; `1.2`, any 1.2.x), `^1.2` (the same
leftmost non-zero part, at least 1.2), `~1.2` (the same minor, at least 1.2),
`>=1.2`, or `*`. Versions compare by major, minor and patch; a pre-release or
build suffix is ignored.

A mod is counted, which puts it in the mod-set id, when it has code (a library), or when one of its files can affect play. Every
file does except the menu and trophy archives in the disc's root (`Mn*.dat`,
`Mn*.usd`, `Ty*.dat`, `Ty*.usd`), so a costume (`PlMrNr.dat`) counts: its
skeleton places the bones that hit and hurt boxes are measured from, unless the
costume differs from the disc's file only in meshes, materials, textures and the
like: the host compares the two joint trees (the converter library's
`tgg_costume_check`) and a costume it can't read, or that differs in the tree,
counts. A mod a counted mod depends on is counted too. The log gives each mod's
class and why, as `counted: code`, `counted: files that can affect play`,
`counted: costume changes <file>'s <what>`, `counted: a dependency of <id>`,
`free: costume looks only` or `free: data only`.

## Installed layout

```text
mods/
  me.lcancel-trainer/     loaded
    manifest.json
    mod.so
    files/                 optional: replacements of disc files
    assets/                optional: new files, at /mods/<id>/
  .tgg.landing-lag-x2/     skipped: turned off
```

Each mod's folder is named by its id; a folder whose manifest names another id
is refused. Mods load in id order, by bytes, except that a mod loads after
every mod it depends on. That order fixes the order hooks run and mods
initialize in, and which mod's file wins a path more than one replaces. Two
mods conflict when both replace the same function; the later one is refused.
Before and after hooks on one function stack.

## Mod-set id

The loader hashes each counted mod in load order: its id, a NUL, its
version, a NUL and the SHA-256 of its library (32 zero bytes for a mod without
one); then each file the overlay serves that counts (a file that can affect play,
and every file of a counted mod), in byte order of their disc paths: the path, a
NUL and the file's SHA-256. The first 16 hex
digits of the SHA-256 over that are the mod-set id, empty when there is
nothing to hash. It is what netplay peers compare.

## Package zip

A package is a zip holding `manifest.json`, the library, and the mod's
`files/`, `assets/` and `include/` folders when it has them. Packing fills the
packer's fields from the library. Packing the same library and manifest always
gives the same zip bytes, so a package's SHA-256 identifies its build.

A script mod's package holds `manifest.json`, `scripts/`, and `files/` and `assets/` when
it has them: no library, target or layout, so the one package installs on every platform and
layout. `tgg mod build` packs it from `tgg-script pack`'s answer (the SDK's `tools/`): the
tier is `stable`, `api_version` the newest `since` of the names used, `sim_writes` the uses
that change a match (`call <name>`, `event <name>`), and `class` is `display` when there are
none. A gameplay script has no `class`.
