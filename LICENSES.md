# Licenses

What in this repository is under what license, and what a release ships with.

## Ours

The port's own code is under the GNU General Public License, version 3 or later
(`GPL-3.0-or-later`, [LICENSE](LICENSE)). That covers `host/`, `mods/` (the mod runtime, the SDK
headers, the examples and tests), `scripts/`, `cmake/`, `docs/` and `tools/`. Source files say so
in an `SPDX-License-Identifier` line.

## game/

`game/` is [doldecomp/melee](https://github.com/doldecomp/melee), the decompilation of Super Smash
Bros. Melee, as a git subtree, with the port's changes to it as ordinary commits. doldecomp/melee
carries no license, and this repository doesn't add one to it. It holds no game data: the disc's
files come from the player's own disc image.

Upstream's tools in `game/tools/` carry their own licenses:

| Folder | License |
|---|---|
| `dat-cli` (`melee-dat`, the archive converter) | AGPL-3.0-or-later |
| `flags`, `replace-symbols` | AGPL-3.0 |
| `rust-utils` | LGPL-3.0 |
| `m2ctx`, `doxygen-awesome-css` | MIT |
| `table-typer` | Unlicense |

The port links `melee-dat` into the game (`host/convert` is a Rust library over it), so a build of
the game includes AGPL-3.0-or-later code. The port's converter additions in `dat-cli` (`convert.rs`,
`costume.rs`, `pack.rs`, `project.rs` and their commands) are part of that crate.

## extern/

| Folder | What | License |
|---|---|---|
| `extern/aurora` | [aurora](https://github.com/texturesgg/aurora), the GameCube SDK on PC (submodule) | MIT |
| `extern/luau` | [Luau](https://github.com/luau-lang/luau) 0.746, with our changes in `TGG-PATCHES.md` | MIT |
| `extern/musl-math` | [musl](https://musl.libc.org) 1.2.5's math, with our changes in `TGG-PATCHES.md` | MIT |

## Fetched when building

aurora and the port fetch these when building and link them into the game, or bundle them beside it:

- Dawn and Tint, with SPIRV-Tools, SPIRV-Headers, Vulkan-Headers and Abseil inside it
  (BSD-3-Clause, Apache-2.0, MIT)
- the DirectX Shader Compiler on Windows (`dxcompiler.dll`: NCSA and MIT; `dxil.dll`: Microsoft's
  license)
- SDL 3 (Zlib)
- nod (MIT or Apache-2.0), with bzip2, liblzma, zlib, zstd and its Rust crates inside it
- Dear ImGui, {fmt} (MIT)
- FreeType (FTL)
- libpng (libpng)
- zlib or zlib-ng (Zlib)
- Zstandard (BSD-3-Clause)
- xxHash (BSD-2-Clause)
- Tracy (BSD-3-Clause)
- SQLite (public domain)
- winpthreads and MCF Gthread on Windows (MIT and BSD-3-Clause; LGPL-3.0-or-later with the GCC
  Runtime Library Exception)
- the Microsoft Visual C++ runtime on Windows
- the converter's Rust crates, and the Rust standard library (MIT or Apache-2.0)

## What a release ships

The game's and the SDK's archives each have:
- `LICENSE`
- this file
- `SOURCE.txt`, which names the commit the build came from and where its source is
- `THIRD-PARTY-NOTICES.txt`, every third-party license above with its text

`scripts/release.sh` writes the notices with `scripts/notices.py`, from one list,
[licenses/third-party.json](licenses/third-party.json), and the license texts in `licenses/`. It
checks every library the build links into `tgg-melee` and `tgg-script`, and every library bundled
in the archives, against the list. A library the list doesn't name fails the release, and so does
CI, which runs the same script.

The converter's crates are read from Cargo at release time. nod's crates come prebuilt, so their
notices are kept in `licenses/nod-crates.txt`, made from nod's source at the version aurora pins:

```sh
git clone -b v2.0.0-alpha.12 https://github.com/encounter/nod && cd nod && cargo fetch
python3 scripts/notices.py crates --manifest nod/nod-ffi/Cargo.toml \
  --target x86_64-unknown-linux-gnu,x86_64-pc-windows-msvc,aarch64-apple-darwin \
  --features compress-bzip2-static,compress-lzma-static,compress-zlib-static,compress-zstd-static,threading \
  --title "nod 2.0.0-alpha.12 (nod-ffi, as aurora links it)" --out licenses/nod-crates.txt
```

The list pins the Dawn and nod versions its texts were taken from, so changing either one fails
the check until the texts are redone.

Each default mod in a release carries its own license files in its `licenses/` folder.

## Open questions for the owner

> **OWNER: these need a lawyer's answer. This file states facts, not legal conclusions.**
>
> 1. `game/` has no license, and it reproduces Nintendo's game in source form. The SDK archives
>    and the game binaries already distribute it.
> 2. The game binary combines GPL-3.0-or-later code with AGPL-3.0-or-later code (`melee-dat`),
>    and with `game/`, which has no license. What license the binary as a whole goes out under,
>    and what that means for the port's own additions to `dat-cli`.
> 3. `mods/tests/ucf-compare/reference/` follows slippi-ssbm-asm's UCF code, which is GPL-3.0,
>    and is marked GPL-3.0-or-later.
> 4. `dxil.dll` (Microsoft's DirectX Shader Compiler terms) and the Visual C++ runtime are
>    redistributed in the Windows build. CI takes the runtime from a Windows runner's
>    `System32`.
> 5. The license for third-party mods built against the GPL-3.0-or-later SDK headers: GPL only,
>    or GPL with a linking exception.
