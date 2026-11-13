#!/usr/bin/env bash
# corpus-watch.sh: the full corpus on the newest commit of origin/main, once per commit, in the
# background. Run it every few minutes (a systemd user timer: README.md, "The corpus on every
# push"). Each run:
#   - fetches origin/main and stops if that commit was already run, or a run is still going;
#   - checks it out in a worktree of its own (WATCH, default ~/dev/texturesgg/tgg-melee-corpus)
#     and builds it;
#   - builds its own copy of texturesgg/mods' main against that build's SDK (the shared
#     ~/dev/texturesgg/mods is left alone);
#   - runs corpus.sh vanilla and null clones, older and newer, at nice 19;
#   - writes REPORTS/<commit>.txt and REPORTS/latest.txt (default
#     ~/.local/share/tgg-melee-harness/corpus), and deletes the run's scratch.
# A commit that's pushed while a run is going is run next; the ones between are skipped.
set -u
REPO=${REPO:-$HOME/dev/texturesgg/tgg-melee}
WATCH=${WATCH:-$HOME/dev/texturesgg/tgg-melee-corpus}
MODS_REPO=${MODS_REPO:-$HOME/dev/texturesgg/mods}
REPORTS=${REPORTS:-$HOME/.local/share/tgg-melee-harness/corpus}
mkdir -p "$REPORTS"
exec 9> "$REPORTS/lock"
flock -n 9 || exit 0

git -C "$REPO" fetch -q origin main || { echo "corpus-watch: can't fetch origin" >&2; exit 1; }
rev=$(git -C "$REPO" rev-parse origin/main)
short=$(git -C "$REPO" rev-parse --short origin/main)
[ -f "$REPORTS/$short.txt" ] && exit 0

report=$REPORTS/$short.txt.part
say() { echo "$*" | tee -a "$report"; }
: > "$report"
say "corpus on $short ($(git -C "$REPO" log -1 --format='%s' "$rev")), started $(date '+%F %T'), load $(cut -d' ' -f1 /proc/loadavg)"
start=$(date +%s)

if [ ! -d "$WATCH" ]; then
  git -C "$REPO" worktree add --detach "$WATCH" "$rev" > /dev/null 2>&1 || { say "FAILED: can't make the worktree $WATCH"; mv "$report" "$REPORTS/$short.txt"; exit 1; }
  direnv allow "$WATCH"
fi
git -C "$WATCH" checkout -q --detach "$rev" && git -C "$WATCH" submodule update --init -q ||
  { say "FAILED: can't check out $short"; mv "$report" "$REPORTS/$short.txt"; exit 1; }

run() { (cd "$WATCH" && nice -n 19 direnv exec "$WATCH" "$@"); }
if ! run bash -c 'unset NIX_CFLAGS_LINK; cmake -S . -B build -G Ninja > /dev/null && ninja -C build dwarf && ninja -C build' \
    > "$REPORTS/build.log" 2>&1; then
  say "FAILED: the build (log: $REPORTS/build.log)"
  mv "$report" "$REPORTS/$short.txt"; exit 1
fi

# The mods, their main as committed, built against this build's SDK
mods=$WATCH/.corpus-mods
rm -rf "$mods"; mkdir -p "$mods"
git -C "$MODS_REPO" fetch -q origin main 2> /dev/null
git -C "$MODS_REPO" archive origin/main | tar -x -C "$mods"
if ! (cd "$mods" && nice -n 19 direnv exec "$WATCH" ci/build-all.sh "$WATCH/build/tgg-melee-sdk") > "$REPORTS/mods.log" 2>&1; then
  say "FAILED: the mods don't build against $short's SDK (log: $REPORTS/mods.log)"
  mv "$report" "$REPORTS/$short.txt"; exit 1
fi

status=0
out=$WATCH/.corpus-out
for kind in vanilla null-clones; do
  for set in older newer; do
    rm -rf "$out"; mkdir -p "$out"
    t=$(date +%s)
    MODS=$mods NICE=19 JOBS=${JOBS:-16} run tools/registries-test/corpus.sh "$out/$kind-$set" "$kind" "$set" \
      > "$out/corpus.txt" 2>&1
    rc=$?
    line=$(grep -v '^warning' "$out/corpus.txt" | tail -1)
    say "${line:-$kind $set: FAILED, no result line} ($(( $(date +%s) - t ))s)"
    if [ "$rc" != 0 ] || ! grep -q "every replay as corpus-results" <<< "$line"; then
      status=1
      [ -f "$out/$kind-$set/changed.txt" ] && sed 's/^/  /' "$out/$kind-$set/changed.txt" | tee -a "$report" > /dev/null
    fi
  done
done
rm -rf "$out" "$mods"
say "corpus on $short: $([ $status = 0 ] && echo PASS || echo FAIL) in $(( ($(date +%s) - start) / 60 )) min, load $(cut -d' ' -f1 /proc/loadavg)"
mv "$report" "$REPORTS/$short.txt"
cp "$REPORTS/$short.txt" "$REPORTS/latest.txt"
exit $status
