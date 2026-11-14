# Replay harness

Checks the port against Slippi replays recorded on a console, frame by frame
(`TGG_REPLAY`, `host/replay.c`). The replays stay out of git, in the corpus folder
(`TGG_CORPUS`, default `~/dev/texturesgg/slp-corpus`). Run everything from a tree
with a built port and rule mods built against its SDK (`MODS`).

| Script | Does |
|---|---|
| `gate.sh [-j N] OUT` | the check for a change, as one pool of jobs: the console build, ctest, the menu crawl with `tgg.unlocks`, the golden set, one synctest and one rollback test with null clones (about 2 minutes at the default `-j 16` on a quiet machine) |
| `golden.sh [-j N] OUT` | the golden set (`golden.txt`) less the replays in `golden-skip.txt` (each with its reason), vanilla and with every player a null clone, each replay's result against `golden-baseline.txt` |
| `sweep.sh [-j N] [-o OUT] <file.slp>...` | any replays, one result line each; the full corpus is both corpus sets |
| `lib.sh` | what the scripts above share: the kept pack, the rule mods' check, the job pool |
| `rules.py <file.slp>` | the rule mods (folders under `MODS`) a replay's console ran |
| `coverage.py [--until RESULTS]... <file.slp>...` | what each replay exercises, read from the replay |
| `golden-pick.py` | chooses the golden set from `coverage.py`'s output |
| `golden-history.py` | the replays that caught each past regression, from agent transcripts, into `golden-history.txt` |
| `menu-crawl.sh` | drives the menus and captures each screen |
| `scripted-mods.sh OUT` | a copy of `MODS` with each mod that has a script version (`mods/scripted/`) swapped for it: `MODS=OUT gate.sh` checks the scripts. Their runtime adds a block to the sums' mod state part, so compare the other parts (`sums_first_difference A B "1 3 4"`) |
| `draw-compare.sh OUT MOD_A MOD_B [SLP...]` | whether two versions of a mod draw the same on replays (default the golden set), from `TGG_DRAW_TRACE` |
| `corpus-watch.sh` | the full corpus on each new commit of origin/main, in the background (below) |
| `sweep-macos.sh` | `sweep.sh` for the macOS builder |

Every run is headless, at nice 0 (`NICE` to change it), and the longest runs start first. The
pack of converted archives and the disc check are kept per port binary in
`~/.cache/tgg-melee-harness` (`TGG_HARNESS_CACHE`): the port remakes the pack only when its
converter or types change (`--ensure-pack`), and a cache whose binary is gone is deleted. When the
rule mods in `MODS` aren't built for the port, a run stops with exit 3 and prints the command that
rebuilds them.

`null-clones/` holds `test.null-clones`, a manifest-only mod with a clone of every vanilla
fighter, for `TGG_CLONE_SWAP`.

## The golden set

There are 83 replays:
- 81 from the corpus, chosen by `golden-pick.py`:
  - first, one replay for each regression the full corpus has caught (`golden-history.txt`)
  - then every character twice, every stage, and the special cases (Nana, turnips, Kirby,
    a Zelda/Sheik transformation, items, teams, four players, long matches)
  - then the replays adding the most uncovered behavior per second, until one adds little
- 2 recorded on the port itself with `tgg.replay-recorder`, for what the corpus lacks:
  - Brinstar
  - Stadium with every item, reaching a Poké Ball

`golden.sh` compares each replay's whole result line ("N frames run, k differ"), which is
the same on every run. A replay that differs from the console at some frame therefore
still checks every frame before it.

Every golden run also writes each frame's state checksum (`TGG_REPLAY_SUMS`: the frame counter,
fighters, items and mod state, one hash each). `golden.sh` compares the vanilla run's with the last
good build's, kept in `~/.local/share/tgg-melee-harness/sums` (`TGG_SUMS_BASELINE`), and the
clones run's with the vanilla run's, since null clones play as their bases. Either way it names
the first frame and the parts that differ, as in "from the baseline at frame 600: items". That
covers what the result line can't: a change to items, the stage or a mod's state that the
fighters don't show yet, and the game not doing the same thing twice. A replay with no baseline
gets this run's, and the summary line says so. When a change is meant to change the game, run
`golden.sh` once with `SUMS_UPDATE=1` to make its sums the baseline. The RNG seed after a frame
isn't compared: the replay sets it at the start of every frame, so after a frame it differs only
by draws outside the simulation, such as effects drawn on screen, which depend on timing.

When a full-corpus run catches something the golden set missed, add a line for it to
`golden-history.txt` and pick again:
1. Run `coverage.py --until <baseline results.txt>... <every corpus .slp>`.
2. Run `golden-pick.py <coverage> <baseline results.txt>... --history golden-history.txt
   --min-gain 10`.
3. Write `golden.txt` and `golden-baseline.txt` from the pick, keeping the `self/` replays.

## The corpus on every push

`corpus-watch.sh` runs the full corpus (vanilla and null clones, both sets, against
`tools/registries-test/corpus-results/`) on the newest commit of `origin/main`, once per commit,
at nice 19. It builds in a worktree of its own (`~/dev/texturesgg/tgg-melee-corpus`) with its own
copy of `texturesgg/mods`' main, and writes a report per commit to
`~/.local/share/tgg-melee-harness/corpus/<commit>.txt`, with the newest also in `latest.txt`. A run
already going, or a commit already run, makes it exit at once, so it can run every few minutes:

```sh
systemd-run --user --unit=tgg-corpus-watch --on-calendar='*:0/10' \
  --property=Nice=19 "$PWD/tools/replay-harness/corpus-watch.sh"
```

That timer lasts until the session ends; `systemctl --user stop tgg-corpus-watch.timer` stops it.
To keep it, the same in home-manager:

```nix
systemd.user.services.tgg-corpus-watch = {
  Service = { ExecStart = "%h/dev/texturesgg/tgg-melee/tools/replay-harness/corpus-watch.sh"; Nice = 19; };
};
systemd.user.timers.tgg-corpus-watch = {
  Timer.OnCalendar = "*:0/10";
  Install.WantedBy = [ "timers.target" ];
};
```
