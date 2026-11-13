The rename maps `tgg mod fix` reads; the SDK carries them in `renames/`.

- One per decomp sync, written by `tgg-identity map` from the builds before and after it,
  named by the upstream decomp commits it moves between so they sort in order
  (`0001-<old commit>-<new commit>.json`). A layout id differs per system, and a map holds
  for every system.
- One per change of the mod API's own names, written by hand, named by the API version
  that made it (`api-0.8.json`). They name only what tgg/ spells, never the game's names,
  so they apply in any order with the sync maps.
