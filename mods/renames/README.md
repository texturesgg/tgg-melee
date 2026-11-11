One rename map per decomp sync, written by `tgg-identity map` from the builds
before and after it, named by the upstream decomp commits it moves between so
they sort in order (`0001-<old commit>-<new commit>.json`). A layout id differs
per system, and a map holds for every system. The SDK carries them in
`renames/`, where `tgg mod fix` reads them.
