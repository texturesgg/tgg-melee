# Replay harness

Checks the port against Slippi replays recorded on a console, frame by frame
(`TGG_REPLAY`, `host/replay.c`). The replays stay out of git, in the corpus folder
(`TGG_CORPUS`, default `~/dev/texturesgg/slp-corpus`). Run everything from a tree
with a built port and rule mods built against its SDK (`MODS`).

| Script | Does |
|---|---|
| `gate.sh [-j N] OUT` | the check for a change: the console build, ctest, the golden set, one synctest and one rollback test with null clones (about 6 minutes at `-j 10`) |
| `golden.sh [-j N] OUT` | the golden set (`golden.txt`) less the replays in `golden-skip.txt` (each with its reason), vanilla and with every player a null clone, each replay's result against `golden-baseline.txt` |
| `sweep.sh [-j N] [-o OUT] <file.slp>...` | any replays, one result line each; the full corpus is both corpus sets |
| `rules.py <file.slp>` | the rule mods (folders under `MODS`) a replay's console ran |
| `coverage.py [--until RESULTS]... <file.slp>...` | what each replay exercises, read from the replay |
| `golden-pick.py` | chooses the golden set from `coverage.py`'s output |
| `golden-history.py` | the replays that caught each past regression, from agent transcripts, into `golden-history.txt` |
| `menu-crawl.sh` | drives the menus and captures each screen |
| `sweep-macos.sh` | `sweep.sh` for the macOS builder |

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

When a full-corpus run catches something the golden set missed, add a line for it to
`golden-history.txt` and pick again:
1. Run `coverage.py --until <baseline results.txt>... <every corpus .slp>`.
2. Run `golden-pick.py <coverage> <baseline results.txt>... --history golden-history.txt
   --min-gain 10`.
3. Write `golden.txt` and `golden-baseline.txt` from the pick, keeping the `self/` replays.
