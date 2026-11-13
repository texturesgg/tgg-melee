# lib.sh: what sweep.sh, golden.sh and gate.sh share. Source it, then call harness_init.
#
# Environment:
#   TREE    the tgg-melee tree to run (default the one this file is in)
#   EXE     the port (default TREE/build/tgg-melee)
#   MODS    a folder of mod folders, each built with its own CMake into build/mods/<id> (the
#           SDK's default, as ci/build-all.sh does), default ~/dev/texturesgg/mods
#   ISO     the disc image
#   TGG_CORPUS  the replay corpus, kept out of git (default ~/dev/texturesgg/slp-corpus)
#   NICE    the runs' nice level (default 0: the checks use the whole machine)
#   TGG_HARNESS_CACHE  where packs are kept between runs (default ~/.cache/tgg-melee-harness)

# The tree, the port and the inputs; exits 3 if the port isn't built
harness_init() {
  HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
  TREE=$(cd "${TREE:-$HERE/../..}" && pwd)
  EXE=${EXE:-$TREE/build/tgg-melee}
  MODS=${MODS:-$HOME/dev/texturesgg/mods}
  ISO=${ISO:-"$HOME/Games/Slippi/Super Smash Bros. Melee (USA) (En,Ja) (Rev 2).iso"}
  CORPUS=${TGG_CORPUS:-$HOME/dev/texturesgg/slp-corpus}
  NICE=${NICE:-0}
  LAYOUT=$("$EXE" --version 2>/dev/null | sed -nE 's/.*game layout ([0-9a-f]+).*/\1/p')
  [ -n "$LAYOUT" ] || { echo "harness: $EXE --version gives no game layout; build the port first" >&2; exit 3; }
  export HERE TREE EXE MODS ISO CORPUS NICE LAYOUT
}

# The rule mods the replays need (rules.py), plus any mod folders named after them, all built
# for this port's game layout. A mod built for another layout would be refused and the replay
# would run without it, which looks like a regression or, worse, hides one. Exits 3 with what to
# run when they aren't.
harness_check_mods() {
  local extra=$1; shift
  local needed m d built bad=()
  needed=$({ printf "%s\n" "$@" | while read -r slp; do [ -n "$slp" ] && python3 -I "$HERE/rules.py" "$slp"; done
             printf "%s\n" $extra; } | tr ' ' '\n' | sort -u | grep .)
  for m in $needed; do
    built=$(ls -d "$MODS/$m/build/mods/"*/ 2>/dev/null)
    if [ -z "$built" ]; then
      bad+=("$m: not built")
      continue
    fi
    for d in $built; do
      if [ -f "$d/mod.so" ] && ! grep -aq "$LAYOUT" "$d/mod.so"; then
        bad+=("$m: built for another game layout")
      fi
    done
  done
  if [ ${#bad[@]} -gt 0 ]; then
    echo "harness: the mods in $MODS aren't built for this port (game layout $LAYOUT):" >&2
    printf '  %s\n' "${bad[@]}" >&2
    echo "Rebuild them all against this tree's SDK, then run this again:" >&2
    echo "  (cd $MODS && direnv exec $TREE ci/build-all.sh $TREE/build/tgg-melee-sdk)" >&2
    exit 3
  fi
}

# The pack of converted archives and the disc check, kept between runs per port binary: the
# port remakes the pack only when its converter or types changed (--ensure-pack). Sets PACK and
# DISC (the disc check's folder, which each run links to). Caches whose port is gone are deleted.
harness_pack() {
  local root=${TGG_HARNESS_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/tgg-melee-harness} c
  for c in "$root"/*/; do
    [ -f "$c/exe" ] && [ ! -e "$(cat "$c/exe")" ] && rm -rf "$c"
  done
  CACHE=$root/$(printf %s "$EXE" | sha1sum | cut -c1-12)
  mkdir -p "$CACHE"
  printf %s "$EXE" > "$CACHE/exe"
  export PACK=$CACHE/native.pack DISC=$CACHE/disc/tgg-melee
  local start=$(date +%s) log=$CACHE/pack.log
  (
    flock 9
    env -u WAYLAND_DISPLAY -u XDG_RUNTIME_DIR -u DISPLAY HOME=$CACHE/home XDG_DATA_HOME=$CACHE/disc \
      TGG_NATIVE_PACK=$PACK bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb --tmpfs /run/udev \
      --tmpfs /run/user/$(id -u) "$EXE" --ensure-pack "$ISO" > "$log" 2>&1
  ) 9> "$CACHE/lock"
  local rc=$?
  if [ $rc != 0 ] || [ ! -s "$PACK" ]; then
    echo "harness: no pack (exit $rc):" >&2
    tail -5 "$log" | sed 's/^/  /' >&2
    exit 3
  fi
  if grep -q "^archives: wrote" "$log"; then
    echo "pack: made in $(( $(date +%s) - start ))s ($CACHE)"
  else
    echo "pack: current, kept ($CACHE)"
  fi
}

# One replay: replay OUT SLP [ALWAYS] [EXTRA]. Prints one result line. A replay that matches on
# every frame keeps only its result line: its log and scratch home are deleted.
harness_replay() {
  local out=$1 slp=$2 always=${3:-} extra=${4:-}
  local name h mods rules m d start rc secs head res first
  name=$(basename "$slp" .slp); h=$out/home/$name; mods=$out/mods/$name
  mkdir -p "$h/data/tgg-melee" "$out/logs"
  [ -f "$DISC/disc-check.txt" ] && cp "$DISC/disc-check.txt" "$h/data/tgg-melee/"
  [ -d "$DISC/clean" ] && ln -sfn "$DISC/clean" "$h/data/tgg-melee/clean"
  # The rule mods this replay's console ran (rules.py)
  rm -rf "$mods"; mkdir -p "$mods"
  rules=$(python3 -I "$HERE/rules.py" "$slp")
  for m in $rules; do cp -r "$MODS/$m/build/mods/"* "$mods/"; done
  for d in $always; do cp -r "$d" "$mods/"; done
  start=$(date +%s)
  env -u WAYLAND_DISPLAY -u XDG_RUNTIME_DIR -u TGG_MELEE_ISO -u DISPLAY TGG_HEADLESS=1 HOME=$h \
    XDG_DATA_HOME=$h/data XDG_CACHE_HOME=$h/cache XDG_CONFIG_HOME=$h/config TGG_NATIVE_PACK=$PACK \
    SDL_AUDIODRIVER=dummy TGG_UNPACED=1 TGG_REPLAY="$slp" TGG_REPLAY_STOP=1 \
    TGG_MODS_DIR=$mods $extra \
    timeout -s ABRT ${TMO:-3600} bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb \
    --tmpfs /run/udev --tmpfs /run/user/$(id -u) "$EXE" "$ISO" > "$out/logs/$name.log" 2>&1
  rc=$?
  secs=$(( $(date +%s) - start ))
  head=$(grep -m1 -oE "stage [0-9]+, [0-9]+ frames" "$out/logs/$name.log")
  res=$(grep -m1 -E "^replay: [0-9]+ frames run" "$out/logs/$name.log" | sed 's/^replay: //')
  first=$(grep -E "<--" "$out/logs/$name.log" | head -2 | sed -E 's/ +/ /g; s/^ //' | tr '\n' ';')
  [ -n "$res" ] || res="no result (exit $rc)"
  case $res in *" frames run, 0 differ") rm -rf "$h" "$mods" "$out/logs/$name.log" ;; esac
  printf '%-28s %-22s %4ss %s %s [%s]\n' "$name" "$head" "$secs" "$res" "$first" "$(echo $rules)"
}

# Runs jobs N at a time, the costliest first: harness_pool N JOBS. Each line of the file JOBS is
# "<cost> <job> <args>..."; the job is a function that's been exported, and each job's output goes
# where the job puts it. Call it from the script itself, not on the right of a pipe.
#
# The pool is a session of its own (setsid), so that a script stopped partway (INT or TERM) can
# stop every run in it: each run's timeout makes a process group of its own, which a signal to the
# script's group doesn't reach, and the game turns TERM into a quit event a headless run never
# reads, so they're killed outright.
harness_pool() {
  local j=$1 jobs=$2 pool sid
  sort -k1,1nr "$jobs" | cut -d' ' -f2- > "$jobs.sorted"
  setsid nice -n "$NICE" xargs -P "$j" -L 1 -a "$jobs.sorted" bash -c '"$@"' _ &
  pool=$!
  # setsid runs as the pool's process once it starts: wait for that (a second at most)
  for _ in $(seq 100); do
    sid=$(ps -o sid= -p "$pool" | tr -d ' ')
    [ "$sid" = "$pool" ] && break
    sleep 0.01
  done
  if [ "$sid" = "$pool" ]; then
    trap 'pkill -KILL -s '"$pool"'; exit 130' INT TERM
  fi
  wait "$pool"
  trap - INT TERM
  rm -f "$jobs" "$jobs.sorted"
}

# The golden set's replays, less golden-skip.txt's (each said with its reason on stderr)
golden_replays() {
  grep -v '^#' "$HERE/golden-skip.txt" | while read -r path why; do
    [ -n "$path" ] && echo "golden: skipping $(basename "$path" .slp): $why" >&2
  done
  grep -v '^#' "$HERE/golden.txt" | grep . |
    grep -vxF -f <(grep -v '^#' "$HERE/golden-skip.txt" | awk 'NF { print $1 }') | sed "s|^|$CORPUS/|"
}

# Job lines for the golden set, vanilla and with every player a null clone, into OUT/<run>/
golden_jobs() {
  local out=$1 slp size
  mkdir -p "$out/vanilla" "$out/clones"
  : > "$out/vanilla/results.unsorted"; : > "$out/clones/results.unsorted"
  for slp in $(golden_replays); do
    size=$(stat -c %s "$slp" 2>/dev/null || echo 0)
    echo "$size golden_job $out vanilla $slp"
    echo "$size golden_job $out clones $slp"
  done
}

golden_job() {
  local out=$1 run=$2 slp=$3
  case $run in
    vanilla) harness_replay "$out/vanilla" "$slp" ;;
    clones) harness_replay "$out/clones" "$slp" "$HERE/null-clones/test.null-clones" "TGG_CLONE_SWAP=012345" ;;
  esac >> "$out/$run/results.unsorted"
}

# Compares OUT/<run>'s results with golden-baseline.txt: prints the replays whose result changed
# and one summary line; returns 1 if any changed or any has no result
golden_compare() {
  local out=$1 run=$2 status=0 missing="" r changed n
  local -a replays
  mapfile -t replays < <(golden_replays 2> /dev/null)
  sort "$out/$run/results.unsorted" > "$out/$run/results.txt"
  rm -f "$out/$run/results.unsorted"
  # Every replay has a result line that reads as one: a missing or garbled result fails like a
  # changed one
  for r in "${replays[@]}"; do
    grep -qE "^$(basename "$r" .slp)\s+stage [0-9]+, [0-9]+ frames\s+[0-9]+s ([0-9]+ frames run, [0-9]+ differ|no result \(exit [0-9]+\))" \
      "$out/$run/results.txt" || missing="$missing $(basename "$r" .slp)"
  done
  if [ ${#replays[@]} = 0 ] || [ -n "$missing" ]; then
    echo "golden $run: FAILED, no result for${missing:- any replay}"
    status=1
  fi
  changed=$(sed -E 's/^(\S+)\s+stage [0-9]+, [0-9]+ frames\s+[0-9]+s (([0-9]+ frames run, [0-9]+ differ)|no result \(exit [0-9]+\)).*/\1 \2/' \
              "$out/$run/results.txt" | diff <(grep -v '^#' "$HERE/golden-baseline.txt") - | grep '^>' | sed 's/^> /  /')
  n=$(grep -c . <<< "$changed")
  [ -z "$changed" ] && n=0
  [ "$n" = 0 ] || { echo "$changed"; status=1; }
  echo "golden $run: $n of ${#replays[@]} replays changed from the baseline"
  # The run's scratch: what's left is the changed replays' logs and homes, and results.txt
  rm -rf "$out/$run/mods"
  return $status
}

export -f harness_replay golden_job
