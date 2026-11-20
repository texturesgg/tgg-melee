# AGENTS.md

Rules for agents working in this repository. The workspace guide in
`~/dev/AGENTS.md` applies too; this file overrides it where they differ.

Platform-wide facts (the other repositories, the merge and release policy for
every repo, mod platform rules, identity, copy, test machines) are in the
"Platform overview" section of `../core/AGENTS.md`. Read it first.

This repository is `texturesgg/tgg-melee` (private): the native PC port of
Melee NTSC 1.02 with the mod runtime built in. `game/` is doldecomp/melee as
a subtree, `host/` is the port, `mods/` is the runtime and SDK, `docs/` is the
mod maker documentation, and `tools/replay-harness/` checks the port against
console replays. Read `README.md` and `docs/building-the-port.md` first.
Current port state and open threads are in
`~/dev/texturesgg/tgg-melee-goals/HANDOFF.md` and `launch-plan.md`.

## How work lands

- Trunk-based: commit to `main`, or merge your branch into `main` locally,
  after the gate passes, then push. No PRs. Tagging `v*` releases is the
  owner's.
- For parallel work, make a worktree:
  `git -C ~/dev/texturesgg/tgg-melee worktree add ../tgg-melee-<name> -b <name> main`,
  then `git submodule update --init` in it. Removing one needs
  `git worktree remove --force` because of the submodule.
- The owner plays from the main checkout and `~/dev/texturesgg/play/play.sh`.
  Don't rebuild those while he plays. His saves and pack are test data, not
  something to protect.
- `~/dev/texturesgg/tgg-melee-corpus` belongs to the corpus watcher. Leave it
  alone.

## Building

```sh
nix develop --command bash -c 'cmake -S . -B build -G Ninja && ninja -C build dwarf && ninja -C build'
```

- Don't pass `-DMELEE_DWARF_ELF`: another tree's ELF gives stale types.
- After changing a type or a `DAT_*` annotation, commit it (Nix only sees
  tracked files) and run `ninja -C build dwarf` before `ninja -C build`, or
  the pack is built from stale types. A long-lived tree's
  `game/build/melee-dwarf` can also go stale; rebuild the `dwarf` target
  before trusting a sweep there.
- After any change under `game/`, the console build must still match:
  `nix develop --command ninja` in `game/` prints `main.dol: OK`. PC-only
  changes go under `TARGET_PC`. Even an inline helper can change MWCC's
  output, so use a macro that is the original expression off PC.
- The port requires FMA. Fused float operations are marked to match the
  console's (`FMADD` and friends in `game/src/Runtime/platform.h`);
  `scripts/fp-parity.py` compares fused-op counts per function with the
  console's assembly.
- Recurring 64-bit bug classes: cross-global address tricks, raw struct byte
  offsets, bitfield unions read two ways, mixed union views, pointers stored
  in 32-bit ints, uncounted DAT pointers (missing `DAT_COUNT`), hard-coded
  32-bit allocation sizes, and script words (big-endian, read through
  `CONSOLE_ORDER` and `SCRIPT_U16`/`SCRIPT_U32`/`SCRIPT_PTR`). The game's
  `bool` is an `int` on PC.

## Running the game (hard rules)

- Never play sound on this machine and never open the owner's controllers.
  Run every game (Linux or Wine, including `tgg mod dev` and ctest under
  Wine) under
  `bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb --tmpfs /run/udev --tmpfs /run/user/$(id -u)`,
  with `SDL_AUDIODRIVER=dummy`. Under Wine use `scripts/windows-smoke.sh` or
  `scripts/wine-run.sh`, which also turn off Wine's audio drivers.
- Runs that don't need to be seen are headless: `TGG_HEADLESS=1` with
  `DISPLAY` and `WAYLAND_DISPLAY` unset; add `TGG_UNPACED=1` to run flat out.
- Runs that must draw (screenshots, `TGG_SHOT_CMD`) get their own Xvfb
  display with `xset s off; xset s reset`, and lavapipe with `TGG_CPU_GPU=1`.
- Use a scratch `HOME` (and `XDG_*` dirs) plus `TGG_NATIVE_PACK` for
  reproducible runs. `docs/debugging.md` lists the run variables.
- Keep runs as short as the check needs (`TGG_EXIT_FRAME`, one match). Use
  `timeout -s ABRT` so a hang leaves a core; read it with `coredumpctl`,
  filtered to your binary.
- Kill only your own pids (`pgrep -x tgg-melee` or the pid you started).
- Game output through a pipe is block-buffered: use `stdbuf -oL` or `script`
  when you need it live.

## Verifying a change

- Run `tools/replay-harness/gate.sh [-j N] [--changed REV] OUT` for every
  change (about 2 minutes). `tools/replay-harness/README.md` explains it and
  what `MODS` must hold.
- Run the full corpus (`sweep.sh` over `~/dev/texturesgg/slp-corpus`) for
  changes meant to change the match, release candidates and upstream syncs.
  When a change is meant to move the simulation, rebaseline the per-frame
  sums with `SUMS_UPDATE=1`.
- After pushing, check the corpus watcher's report in
  `~/.local/share/tgg-melee-harness/corpus/latest.txt`. When the full corpus
  catches something the golden set missed, add it to
  `golden-history.txt` and re-pick.
- Replay frame alignment: Slippi frame -123 is the port's frame 0
  (`host/replay.c`). `rules.py` names the Slippi rule mods a replay's console
  ran.

## The mod API

- Built-in code uses the same public API mods get. Needing internals means
  the API is missing something.
- With no mods the port plays exactly as vanilla 1.02. Anything that changes
  play is a mod.
- API changes follow `docs/building-the-port.md` ("Changing the mod API"): bump
  the minor for additions with `since` in `mods/api/curated.json`, keep
  experimental entries behind `"experimental": true`, then build once with
  `TGG_API_RELOCK=1` and commit `mods/api.lock`.
- Mods compile as gnu17 with the port's `stdbool.h`; C23's one-byte `bool`
  breaks the game's layouts.
- Event order: a match's first `fighter_spawn` fires before `match_start`.
  Clear per-match script state in `match_setup`, and check this when
  reviewing script mods and examples.
- Docs: shipped links point at
  `https://textures.gg/docs/mods/<version>/<page>#anchor`;
  `scripts/check-doc-links.sh` checks them. API headers carry doc comments
  for editor hover.
- Mod makers never build the port. They install a release and use `tgg` (port
  install, sdk, mod new/build/dev). Write docs for that flow.

## Online play

- Test kit: `~/dev/texturesgg/online-test` (`play.sh`, with `--bot` for a
  scripted opponent).
- A local meet Worker listens on 8790, which the desktop firewall blocks on
  the tailnet. Reach it from the Mac mini with `ssh -R 8790:127.0.0.1:8790`,
  and from the Windows VM at `ws://10.0.2.2:8790`.
- The owner's home network is ISP CGNAT (no port forwarding, no IPv6), so
  direct connections need hole punching or the relay.
- Before claiming a Windows build of a networking mod works, check its
  imports for unexpected `__imp_` symbols with MinGW's `nm`.

## Releases

- A release that changes the layout id bumps the minor; a patch keeps it.
- `scripts/release.sh` enforces the glibc 2.34 floor and bundles the `tgg`
  named in `scripts/tgg-cli.version`. Releases carry no default mods.
- A `v*` tag builds all three platforms into a draft release and mirrors the
  files to `dl.textures.gg`. Publishing the draft (after the registry has
  rebuilt for the new layouts) moves the mirror's `latest.json`.

## Upstream

- `game/` tracks doldecomp/melee (`git subtree pull --prefix=game ...`, see
  `README.md`). Converge toward upstream's tooling rather than keeping a
  fork.
- Upstream PRs are the owner's to send. Prepare branches only when asked, in
  `~/dev/texturesgg/melee-upstream`, and never open a PR. They must be tiny,
  add no new names (keep `x<offset>` names), have evidence-backed types,
  keep the matching build matching, and never carry `TARGET_PC`, `DAT_*` or
  host glue. Upstream bans AI-chosen names and AI-written PR text.
