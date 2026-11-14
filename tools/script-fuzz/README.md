# The script fuzz

Scripts get no human review, so the script layer is fuzzed instead. Both drivers run against
a build with `TGG_SANITIZE=ON`, which compiles the script layer (Luau, `tgg_script`, the
bindings, `host/curated.c`, `bridge.c`, `draw.c`, `mods.c`) with ASan and UBSan. The game
itself isn't instrumented.

```sh
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DTGG_VERSION=dev -DTGG_SANITIZE=ON
cmake --build build-asan --target tgg-melee tgg-script
```

## The bindings, in the game

```sh
tools/script-fuzz/run.sh -j 12 /tmp/fuzz 1 200
```

For each seed, `gen.py` writes four hostile script mods from the API table: every bound call
with edge numbers, NaN, junk strings, stale and forged handles, tables whose metamethods
error or call back into the game; event handlers that write junk into their structs; sim
handlers that put every shape into `tgg.state`; view code that adds screens and menu entries
and reads settings. The port plays a golden replay with them, off-screen. A run fails on a
sanitizer report, a crash or hang (no replay result), or a mod the lister refused (that's the
generator's bug: it tests nothing). `tgg.control.pause` is left out: a paused replay never
ends. Failures keep their mods and log in `OUT/fail/<seed>`.

## Hostile source, in tgg-script

```sh
python3 -I tools/script-fuzz/source.py /tmp/src 1 200000 16
```

Each case is a mod made from the repository's own scripts, mutated: byte flips, truncations,
splices, deep nesting, long literals, bytecode headers, NUL bytes, runaway loops,
allocation bombs, sandbox escapes, bad manifests. `tgg-script` checks it and runs it. A
refusal or a fault is the expected outcome; a sanitizer report, a signal or a hang is a
failure. About 230 cases a second on 16 threads.
