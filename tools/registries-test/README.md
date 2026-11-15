# Registries test content

Mods that add fighters, costumes and stages, and the checks that show added content works and
leaves vanilla alone (tgg-melee-goals/registries-plan.md). They're stress tests, not mods to
publish. Run everything in the dev shell (`direnv exec .`), with `TGG_MELEE_ISO` set to the
disc image: the files that come from the game's own are made from it, never kept in git.

## The mods

`make.sh OUT` puts them, ready to load, in `OUT/mods/<id>/`: `gen/` makes the game-derived
files from the disc, and `test.stage-code` builds against this tree's SDK.

| Mod | What it adds |
|---|---|
| `test.heavy-mario` | Heavy Mario, a clone of Mario (manifest and art only) |
| `test.heavy-mario-colors` | Gold and Shadow costumes for Heavy Mario (depends on it) |
| `test.pink-fd` | Pink FD, Final Destination with its own file, icon and name art |
| `test.aaa-luigi` | Other Luigi, a clone that loads before Heavy Mario (numbering checks) |
| `test.fox-colors` | Teal, an added costume for vanilla Fox |
| `test.many-stages` | 58 stages, two per vanilla stage; the first 29 are in the random pool |
| `test.stage-code` | Code FD: its own `StageData` (`TGG_STAGE`) and a song file of its own |

The first three are the proof set. With them alone, Heavy Mario is character 34 and Pink FD
stage 329.

## Checks

`run.sh OUT MOD... -- ENV...` runs the game once with the given mods: headless, or with
`SHOTS=<frames>` on Xvfb, taking screenshots. A boot match names added content by its id:

```sh
M=/tmp/registries-test/mods
tools/registries-test/run.sh /tmp/rt-gold $M/test.heavy-mario $M/test.heavy-mario-colors $M/test.pink-fd \
  -- TGG_BOOT_MATCH=test.heavy-mario/heavy-mario:cpu9:a0,fox:cpu9,329 TGG_EXIT_FRAME=900
```

- **Full corpus.** `corpus.sh OUT KIND SET` runs all 564 replays (`older` 382, `newer` 182)
  `vanilla`, as `null-clones` (every player swapped to a null clone of its fighter) or as
  `bystander` (the proof set loaded, nothing of it played). It then compares each replay's
  frames run and frames that differ with `corpus-results/`. Expect 375 of 382 and 133 of
  182 matching every frame, and every replay as in `corpus-results/`.
- **Card untouched.** Run a match to its results with `TGG_CARD_REGIONS=1
  TGG_VS_TIME=30 TGG_INPUT_SCRIPT=checks/card.txt TGG_EXIT_FRAME=4200`, once as Heavy Mario
  vs Fox and once as Mario vs Fox. The log's last `card regions` line has a hash per
  character. Heavy Mario's match changes only Fox's, and his record goes to
  `content-saves.json`. Mario's changes Mario's and Fox's.
- **Replays.** Record a match with `tgg.replay-recorder`
  (`TGG_SET=tgg.replay-recorder:folder=<dir>`), then play it back:
  - With `sweep.sh` (`ALWAYS` set to the mods), it matches on every frame, with or without
    the colors pack.
  - With `tgg.replay-player` (`TGG_REPLAY_PLAYER_FILE`), a game without Pink FD, or one
    that numbers it differently, refuses the replay and says why.
- **Netplay.** `netplay.sh OUT` with `MODS0`/`MODS1` and `MATCH0`/`MATCH1`: Heavy Mario on
  each side on Pink FD. Then the same with a different costume pack on each side. The
  checksums must all be the same.
- **A script mode online.** `MODE=1 netplay.sh OUT`, each MODS folder holding `tgg.netplay`,
  `tgg.unlocks` and `mods/tests/scripts/test.mode`: a five-round series from the main menu.
  Every round's checksums, every `session: check ... agrees` line and the series' end are the
  same on both sides. `SET1="test.mode:plant=Differ in shared code"` plants a difference on one
  side: both stop with "Test series stopped (the games disagree on test.mode)".
- **The stage select.** `checks/pink-pick.txt` is menu-crawl steps
  (`STEPS=... tools/replay-harness/menu-crawl.sh -m <mods> -x <display>`): Pink FD on page 2,
  the hand on it, and its match. `tools/replay-harness/sss-shots.txt` with
  `test.many-stages` shows the paging.
- **Ordered stages and added songs.** Run with `WRAP="gdb -batch -x checks/<file>.gdb
  --args"`:
  - `ordered.gdb`, with the stage mods loaded, lists the Ordered stage rule's next 100
    stages: the 29 vanilla, then the added ones.
  - `song.gdb`, with `test.stage-code` on stage 329, shows Code FD's song file streaming.
