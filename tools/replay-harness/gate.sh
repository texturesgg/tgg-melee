#!/usr/bin/env bash
# gate.sh [-j N] [--changed REV] OUT: the check for a change, as one pool of jobs N at a time
# (default 16), the longest first: the console build (main.dol must match), ctest, the menu crawl
# with tgg.unlocks, the golden set vanilla and with null clones (golden.sh), and with null clones
# one synctest (Ice Climbers on Stadium, with every new object poisoned: TGG_POISON_ALLOC), one
# rollback test (Kirby and Link on Yoshi's Story), two runs of several matches in a row, and a
# netplay session between a fresh game and one that played offline first (gate_history), and a
# paced match whose sound must not wait to be heard (gate_audio).
# A script mode (mods/tests/scripts/test.mode, a shared screen) plays a five-round series from the
# main menu twice, which must end the same, and one round each under synctest and the rollback test.
# The clones runs, the synctest and the rollback test also load two test script mods
# (harness_script_mods); a script that faults fails the run it was in. test.gameplay changes the
# buttons and knockback back to what they were in the clones runs, and really changes them and the
# fighters' attributes (its change setting) under synctest and the rollback test.
# One line per check; exits 1 if any fails. Every check must show its result: a missing or empty
# one fails like a bad one. TREE, MODS, TGG_CORPUS and the rest as lib.sh. Run it in the
# worktree's dev shell.
#
# --changed REV: the change is what differs from REV (commits since, uncommitted and untracked
# files). When every changed path is one that can't change the game or the checks (UNRELATED
# below), nothing runs and the gate says what it skipped and why. Anything else, an unknown path
# included, runs everything.
set -u
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"
J=16
REV=
while [ $# -gt 1 ]; do
  case $1 in
    -j) J=$2; shift 2 ;;
    --changed) REV=$2; shift 2 ;;
    *) break ;;
  esac
done
OUT=${1:?usage: gate.sh [-j N] [--changed REV] OUT}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
start=$(date +%s)
load0=$(cut -d' ' -f1 /proc/loadavg)
harness_init

# Paths that can't change the game, the console build or the checks: docs, Markdown outside game/,
# CI, and tools and scripts the port and the gate don't use. game/, host/, mods/, extern/, the
# build files and this harness always run everything.
UNRELATED='^(docs/.*|[^/]*\.md|scripts/.*\.md|tools/registries-test/.*|tools/tgg-identity/.*|\.github/.*|\.gitignore|\.clang-format|LICENSE.*|scripts/(check-doc-links|release)\.sh|scripts/tgg-cli\.version)$'
if [ -n "$REV" ]; then
  git -C "$TREE" rev-parse --verify -q "$REV^{commit}" > /dev/null ||
    { echo "gate: FAIL, --changed $REV isn't a commit in $TREE"; exit 1; }
  changed=$( { git -C "$TREE" diff --name-only "$REV"; git -C "$TREE" ls-files --others --exclude-standard; } | sort -u)
  related=$(grep -vE "$UNRELATED" <<< "$changed" | grep .)
  if [ -z "$changed" ]; then
    echo "gate: nothing differs from $REV; running everything"
  elif [ -z "$related" ]; then
    echo "gate: every changed path since $REV is one that can't change the game or the checks:"
    sed 's/^/  /' <<< "$changed"
    echo "gate: skipped the console build, ctest, the menu crawl, the golden set, the synctest and the rollback test"
    echo "gate: PASS (nothing to check) in $(( $(date +%s) - start ))s"
    exit 0
  else
    echo "gate: $(grep -c . <<< "$related") changed paths since $REV can change the game or the checks (first: $(head -1 <<< "$related")); running everything"
  fi
fi
mapfile -t replays < <(golden_replays 2> /dev/null)
harness_check_mods "unlocks netplay" "${replays[@]}"
harness_pack
export OUT J

gate_console() {
  (cd "$TREE/game" && nix develop --command bash -c "ninja -j $J 2>&1") > "$OUT/console.log" 2>&1
}
gate_ctest() {
  (cd "$TREE" && ctest --test-dir build -j 8) > "$OUT/ctest.log" 2>&1
}
gate_crawl() {
  mkdir -p "$OUT/crawl-mods"
  cp -r "$MODS/unlocks/build/mods/"* "$OUT/crawl-mods/"
  TREE=$TREE EXE=$EXE ISO=$ISO PACK=$PACK "$HERE/menu-crawl.sh" -o "$OUT/crawl" -m "$OUT/crawl-mods" \
    > "$OUT/crawl.txt" 2>&1
}
# Synctest and the rollback test, with null clones. A 10-minute match keeps all 9000 frames in
# one: the rollback test fails once a match ends and the next loads. TGG_SYNC_DISC lets the game's
# clock follow the frames, so they run unpaced. Extra settings after the match override these.
gate_sync() { local name=$1 match=$2; shift 2
  local h=$OUT/$name; mkdir -p "$h/mods"
  cp -r "$HERE/null-clones/"* $(harness_script_mods) "$h/mods/"
  (cd "$TREE" && env -u WAYLAND_DISPLAY -u DISPLAY -u XDG_RUNTIME_DIR TGG_HEADLESS=1 HOME=$h \
    XDG_DATA_HOME=$h/data XDG_CACHE_HOME=$h/cache XDG_CONFIG_HOME=$h/config \
    TGG_MODS_DIR="$h/mods" TGG_CLONE_SWAP=012345 TGG_NATIVE_PACK="$PACK" \
    SDL_AUDIODRIVER=dummy TGG_BOOT_MATCH=$match TGG_VS_TIME=600 TGG_RNG_SEED=0x5eed TGG_INPUT_SCRIPT="$OUT/in.txt" \
    TGG_UNPACED=1 TGG_SYNC_DISC=1 TGG_EXIT_FRAME=9000 "$@" timeout -s ABRT 1800 bwrap --dev-bind / / --tmpfs /dev/input \
    --tmpfs /dev/bus/usb --tmpfs /run/udev --tmpfs /run/user/$(id -u) ./build/tgg-melee "$ISO") \
    > "$OUT/$name.log" 2>&1
  echo $? > "$OUT/$name.rc"
}
# The test mode, from the main menu (tgg.unlocks has the quick start to it): the shared screen
# opens itself, picks and starts the rounds
gate_mode() { local name=$1; shift
  local h=$OUT/$name; mkdir -p "$h/mods"
  cp -r "$MODS/unlocks/build/mods/"* "$TREE/mods/tests/scripts/test.mode" "$h/mods/"
  (cd "$TREE" && env -u WAYLAND_DISPLAY -u DISPLAY -u XDG_RUNTIME_DIR TGG_HEADLESS=1 HOME=$h \
    XDG_DATA_HOME=$h/data XDG_CACHE_HOME=$h/cache XDG_CONFIG_HOME=$h/config \
    TGG_MODS_DIR="$h/mods" TGG_NATIVE_PACK="$PACK" SDL_AUDIODRIVER=dummy TGG_SKIP_INTRO=1 \
    TGG_RNG_SEED=0x5eed TGG_INPUT_SCRIPT="$OUT/mode.txt" TGG_UNPACED=1 TGG_SYNC_DISC=1 TGG_EXIT_FRAME=6000 \
    "$@" timeout -s ABRT 900 bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb --tmpfs /run/udev \
    --tmpfs /run/user/$(id -u) ./build/tgg-melee "$ISO") > "$OUT/$name.log" 2>&1
  echo $? > "$OUT/$name.rc"
}
# How long sound waits to be heard: a paced 40-second CPU match playing to a null sink on a private
# PipeWire with pipewire-pulse and WirePlumber, as on a desktop (/dev/snd and the session's runtime
# folder are hidden, so nothing is heard), with TGG_AUDIO_LATENCY's line each second. When what the
# mixer makes and what the device plays drift apart, what waits grows a millisecond a second and
# never comes back. SDL's dummy device can't show it: it takes samples about 1% fast.
gate_audio() {
  local h=$OUT/audio missing=
  for tool in pipewire pipewire-pulse wireplumber; do command -v $tool > /dev/null || missing="$missing $tool"; done
  if [ -n "$missing" ]; then echo "$missing" > "$OUT/audio.missing"; echo 127 > "$OUT/audio.rc"; return; fi
  mkdir -p "$h/home" "$h/rt" "$h/pw/pipewire/pipewire.conf.d"; chmod 700 "$h/rt"
  cat > "$h/pw/pipewire/pipewire.conf.d/null.conf" << 'EOF'
context.objects = [
  { factory = adapter
    args = { factory.name = support.null-audio-sink node.name = "gate-null" media.class = "Audio/Sink"
             audio.position = [ FL FR ] audio.rate = 48000 node.driver = true priority.driver = 2000
             priority.session = 2000 } }
]
EOF
  (cd "$TREE" && env -u WAYLAND_DISPLAY -u DISPLAY -u DBUS_SESSION_BUS_ADDRESS XDG_RUNTIME_DIR="$h/rt" \
    XDG_CONFIG_HOME="$h/pw" timeout -s ABRT 300 bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb \
    --tmpfs /run/udev --tmpfs /run/user/$(id -u) --tmpfs /dev/snd bash -c '
    h=$1; shift
    pipewire > "$h/pipewire.log" 2>&1 & pw=$!
    sleep 0.3
    pipewire-pulse > "$h/pipewire-pulse.log" 2>&1 & pp=$!
    wireplumber > "$h/wireplumber.log" 2>&1 & wp=$!
    for _ in $(seq 100); do [ -S "$XDG_RUNTIME_DIR/pulse/native" ] && break; sleep 0.1; done
    sleep 1
    "$@"; rc=$?
    kill $wp $pp $pw
    exit $rc' _ "$h" env TGG_HEADLESS=1 HOME="$h/home" XDG_DATA_HOME="$h/home/data" \
    XDG_CACHE_HOME="$h/home/cache" XDG_CONFIG_HOME="$h/home/config" TGG_MODS_DIR=/nonexistent \
    TGG_NATIVE_PACK="$PACK" SDL_AUDIODRIVER=pulseaudio TGG_AUDIO_LATENCY=1 TGG_SKIP_INTRO=1 \
    TGG_BOOT_MATCH=fox:cpu9,marth:cpu9,31 TGG_EXIT_FRAME=2400 ./build/tgg-melee "$ISO") > "$OUT/audio.log" 2>&1
  echo $? > "$OUT/audio.rc"
}
# Netplay between games with different histories (history/, test.history): side 1 first plays
# offline CPU matches on Princess Peach's Castle and Kongo Jungle, which carry stage state to the
# next match; side 0 comes fresh from boot. Then a session over loopback with fake latency, jitter
# and loss plays a match on each of those stages. Built against this tree's SDK with tgg.netplay
# from MODS. Each side's sums (TGG_ROLLBACK_SUMS) are compared after the pool.
gate_history() {
  local h=$OUT/history base=$((54000 + RANDOM % 500 * 2))
  mkdir -p "$h"
  (cd "$TREE" && cmake -S tools/replay-harness/history -B "$h/build" -G Ninja \
    -DTGG_SDK="$TREE/build/tgg-melee-sdk" -DNETPLAY_INCLUDE="$MODS/netplay/include" &&
    cmake --build "$h/build") > "$h/build.log" 2>&1 || { echo build > "$h/rc0"; return; }
  awk 'BEGIN { srand(7); split(",A,B,X,Z,L", b, ",")
    for (f = 200; f < 8000; f += 8)
      printf "%d SX=%d SY=%d %s\n", f, int(rand() * 255) - 127, int(rand() * 255) - 127, b[1 + int(rand() * 6)] }' \
    > "$h/input.txt"
  local side off
  for side in 0 1; do
    off=; [ $side = 1 ] && off=melee/princess-peachs-castle,melee/kongo-jungle
    mkdir -p "$h/h$side/mods"
    cp -r "$MODS/netplay/build/mods/"* "$h/build/mods/"* "$h/h$side/mods/"
    ( (cd "$TREE" && env -u WAYLAND_DISPLAY -u DISPLAY -u XDG_RUNTIME_DIR TGG_HEADLESS=1 HOME=$h/h$side \
      XDG_DATA_HOME=$h/h$side/data XDG_CACHE_HOME=$h/h$side/cache XDG_CONFIG_HOME=$h/h$side/config \
      TGG_MODS_DIR="$h/h$side/mods" TGG_NATIVE_PACK="$PACK" SDL_AUDIODRIVER=dummy \
      TGG_INPUT_SCRIPT="$h/input.txt" TEST_HIST_SIDE=$side TEST_HIST_PORT=$((base + side)) \
      TEST_HIST_PEER=127.0.0.1:$base TEST_HIST_OFFLINE=$off TEST_HIST_FRAMES=600 TEST_HIST_SECONDS=10 \
      TEST_HIST_ONLINE=melee/princess-peachs-castle,melee/kongo-jungle TGG_NETPLAY_DELAY=2 \
      TGG_NETPLAY_FAKE=latency=40,jitter=10,loss=5 TGG_ROLLBACK_SUMS="$h/sums$side" TGG_EXIT_FRAME=5000 \
      timeout -s ABRT 600 bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb --tmpfs /run/udev \
      --tmpfs /run/user/$(id -u) ./build/tgg-melee "$ISO") > "$h/side$side.log" 2>&1
    echo $? > "$h/rc$side" ) &
  done
  wait
}
export -f gate_console gate_ctest gate_crawl gate_sync gate_mode gate_history gate_audio

awk 'BEGIN { srand(7); split("A B X Y Z L R", b, " ");
  for (f = 60; f < 9000; f += 9) { for (p = 1; p <= 2; p++) { line = f (p == 2 ? " P2" : "");
    if (rand() < 0.5) line = line " " b[int(rand() * 7) + 1];
    print line " SX=" int(rand() * 255) - 127 " SY=" int(rand() * 255) - 127 } } }' > "$OUT/in.txt"
# Several matches in one run: two CPUs, 10-second matches, Start pressed now and then from the
# first match's end, through its sudden death, the results, the character and stage select, into
# the next match and the one after. Once as it is and once with the GPU thread slowed now and then
# (TGG_JITTER site 2; the other site would move the presses against the menus' frames), every
# match's sums the same both times, with every new object poisoned (TGG_POISON_ALLOC).
awk 'BEGIN { for (f = 700; f < 4400; f += 40) { print f " START"; print f + 5 } }' > "$OUT/two.txt"
# The test mode's character select starts on START
awk 'BEGIN { for (f = 400; f < 6000; f += 30) { print f " START"; print f + 4 } }' > "$OUT/mode.txt"

# Costs are in replay bytes, about 0.6 MB a second of run
{
  echo "50000000 gate_sync rollback-kirby-link-ys kirby,link,8 TGG_ROLLBACK_TEST=7,guess TGG_SET=test.gameplay:change=true"
  echo "12000000 gate_sync synctest-ics-stadium popo,peach,3 TGG_SYNCTEST=1 TGG_POISON_ALLOC=1 TGG_SET=test.gameplay:change=true"
  for name in matches matches-jitter; do
    jitter=TGG_JITTER=; [ $name = matches-jitter ] && jitter="TGG_JITTER=1 TGG_JITTER_SITES=2"
    echo "3000000 gate_sync $name kirby:cpu,link:cpu,8 TGG_VS_TIME=10 TGG_INPUT_SCRIPT=$OUT/two.txt" \
      "TGG_EXIT_FRAME=4400 TGG_POISON_ALLOC=1 TGG_ROLLBACK_SUMS=$OUT/$name.sums $jitter"
  done
  for name in mode mode-again; do
    echo "1000000 gate_mode $name TGG_SET=tgg.quick-start:start=Main\\ menu"
  done
  one="TGG_SET=tgg.quick-start:start=Main\\ menu;test.mode:rounds=1;test.mode:seconds=60 TGG_EXIT_FRAME=5000"
  echo "2000000 gate_mode mode-synctest $one TGG_SYNCTEST=1 TGG_POISON_ALLOC=1"
  echo "3000000 gate_mode mode-rollback $one TGG_ROLLBACK_TEST=7,guess"
  echo "9500000 gate_history"
  echo "9400000 gate_audio"
  echo "9000000 gate_console"
  echo "7000000 gate_crawl"
  echo "2000000 gate_ctest"
  golden_jobs "$OUT/golden" 2> /dev/null
} > "$OUT/jobs"
harness_pool "$J" "$OUT/jobs"

status=0
fail() { status=1; }

console=$(grep -E 'Code:|Data:' "$OUT/console.log" | tr -s ' ' | tr '\n' ' ')
# A build that stops (main.dol not matching, a compile error) never prints the numbers: say why
[ -n "$console" ] || console=" FAILED: $(grep -aE 'main.dol: FAILED|error' "$OUT/console.log" | grep -v sjiswrap | head -3 | tr '\n' ' ')"
echo "console:$console"
grep -q 'Data: \([0-9]*\) / \1 bytes' <<< "$console" && grep -q 'Code: \([0-9]*\) / \1 bytes' <<< "$console" || fail

ctest=$(grep 'tests passed' "$OUT/ctest.log")
echo "ctest: ${ctest:-FAILED: no summary in ctest.log}"
grep -qE '^100% tests passed(, 0 tests failed)? out of [1-9]' <<< "$ctest" || fail

crawl=$(grep -E '^menu-crawl: ' "$OUT/crawl.txt" | tail -1)
echo "${crawl:-menu-crawl: FAILED, no result line}"
grep -A3 '^menu-crawl: FAILED' "$OUT/crawl.txt" | tail -n +2
# A pass keeps only its line
grep -qE '^menu-crawl: OK, [1-9][0-9]* marks, screens checked' <<< "$crawl" && rm -rf "$OUT/crawl" "$OUT/crawl-mods" || fail

for run in vanilla clones; do
  golden_compare "$OUT/golden" "$run" || fail
done
golden_sums "$OUT/golden" || fail

for name in synctest-ics-stadium rollback-kirby-link-ys; do
  rc=$(cat "$OUT/$name.rc" 2>/dev/null)
  last=$(grep -aoE '[0-9]+ frames re-run, [0-9]+ mismatched' "$OUT/$name.log" | tail -1)
  echo "$name exit ${rc:-?}: ${last:-FAILED: no frames re-run line}"
  # The rollback test also says how many re-runs it compared: none compared proves nothing
  compared=$(grep -aoE '^rollback test: .* [0-9]+ compared$' "$OUT/$name.log" | tail -1 | grep -oE '[0-9]+ compared$')
  [ "$name" = rollback-kirby-link-ys ] && echo "  ${compared:-no compared count}"
  # A test script that faulted stopped checking anything
  fault=$(grep -am1 -oE '[a-z0-9.-]+: [a-z]+\.luau faulted in .*' "$OUT/$name.log")
  [ -n "$fault" ] && echo "  FAILED: $fault"
  # It ran to the end, re-ran frames, none mismatched and no script faulted; a pass keeps only its log
  if [ "$rc" = 0 ] && [ -z "$fault" ] && grep -qE '^[1-9][0-9]* frames re-run, 0 mismatched$' <<< "$last" &&
    { [ "$name" != rollback-kirby-link-ys ] || grep -qE '^[1-9][0-9]* compared$' <<< "$compared"; }; then
    rm -rf "$OUT/$name" "$OUT/$name.rc"
  else
    fail
  fi
done


# The sound waiting to be heard: from the 10th second on, the least queued each second averages
# 30 ms or less (it's about 12 ms; a drift grows it a millisecond a second, 40 ms by then)
audio=$(grep -a '^audio: queued' "$OUT/audio.log" 2>/dev/null | tail -n +10 |
  awk '{ l = $6; gsub(/,/, "", l); s += l; q += $3; d += $(NF-1); n++ }
    END { if (n >= 20) printf "%d s: least %.0f ms on average, queued %.0f ms, dropped %d ms", n, s / n, q / n, d }')
why=$( { [ -s "$OUT/audio.missing" ] && echo "FAILED: not on PATH:$(cat "$OUT/audio.missing")"; } || grep -am1 '^tgg-melee: no audio' "$OUT/audio.log" 2>/dev/null)
echo "audio exit $(cat "$OUT/audio.rc" 2>/dev/null): ${audio:-${why:-FAILED: no latency readout}}"
if [ "$(cat "$OUT/audio.rc" 2>/dev/null)" = 0 ] && [ -n "$audio" ] &&
  awk '{ exit !($4 <= 30) }' <<< "$audio"; then
  rm -rf "$OUT/audio" "$OUT/audio.rc" "$OUT/audio.missing"
else
  fail
fi
# The matches runs: both to the end, several matches each, the same sums
rc=$(cat "$OUT/matches.rc" "$OUT/matches-jitter.rc" 2>/dev/null | tr '\n' ' ')
n=$(grep -c '^0 ' "$OUT/matches.sums" 2>/dev/null)
differ=$(sums_first_difference "$OUT/matches.sums" "$OUT/matches-jitter.sums")
fault=$(grep -ahm1 -oE '[a-z0-9.-]+: [a-z]+\.luau faulted in .*' "$OUT/matches.log" "$OUT/matches-jitter.log")
echo "matches exit ${rc:-?}: ${n:-0} matches, $(wc -l < "$OUT/matches.sums" 2>/dev/null || echo 0) frames, ${differ:-the same with the GPU slowed}"
[ -n "$fault" ] && echo "  FAILED: $fault"
if [ "$rc" = "0 0 " ] && [ "${n:-0}" -ge 3 ] && [ -z "$differ" ] && [ -z "$fault" ] &&
  [ "$(wc -l < "$OUT/matches.sums")" = "$(wc -l < "$OUT/matches-jitter.sums")" ]; then
  rm -rf "$OUT"/matches "$OUT"/matches-jitter "$OUT"/matches*.rc "$OUT"/matches*.sums "$OUT/two.txt"
else
  fail
fi

# The test mode: both series to the end, the same rounds; one round under synctest and the
# rollback test with none mismatched
rounds() { grep -aE '^mods: test.mode: (round|series)' "$OUT/$1.log" 2>/dev/null; }
done_line=$(rounds mode | grep series)
fault=$(grep -ahm1 -oE '[a-z0-9.-]+: [a-z]+\.luau faulted in .*|session: .* stopped .*' "$OUT"/mode*.log)
sync=$(grep -aoE '[0-9]+ frames re-run, [0-9]+ mismatched' "$OUT/mode-synctest.log" | tail -1)
roll=$(grep -aoE '^rollback test: [0-9]+ frames re-run, [0-9]+ mismatched' "$OUT/mode-rollback.log" | tail -1)
echo "mode exit $(cat "$OUT"/mode*.rc 2>/dev/null | tr '\n' ' '): ${done_line#mods: test.mode: }; synctest ${sync:-no result}; ${roll:-rollback test: no result}"
[ -n "$fault" ] && echo "  FAILED: $fault"
if [ "$(cat "$OUT"/mode*.rc 2>/dev/null | tr -d '\n')" = 0000 ] && [ -n "$done_line" ] && [ -z "$fault" ] &&
  [ "$(rounds mode)" = "$(rounds mode-again)" ] && [ "$(rounds mode-synctest | grep -c round)" -ge 1 ] &&
  [ "$(rounds mode-rollback | grep -c round)" -ge 1 ] && grep -qE ' 0 mismatched$' <<< "$sync" &&
  grep -qE '[1-9][0-9]* frames re-run, 0 mismatched$' <<< "$roll"; then
  rm -rf "$OUT"/mode "$OUT"/mode-* "$OUT"/mode*.rc "$OUT/mode.txt"
else
  fail
fi

# Netplay with histories: both online matches played on both sides, netplay's own checks all the
# same, and every frame's sums the same on both sides (side 1's file starts with its offline
# matches; each match's frames count from 0)
h=$OUT/history
history=$(for side in 0 1; do
  awk -v o="$h/s$side" '$1 == 0 { m++ } { print > (o ".m" m) }' "$h/sums$side" 2>/dev/null
  n=$(ls "$h/s$side".m* 2>/dev/null | wc -l)
  for k in 1 2; do [ "$n" -ge 2 ] && mv "$h/s$side.m$((n - 2 + k))" "$h/online$side.$k"; done
done
for k in 1 2; do
  paste -d' ' <(cut -d' ' -f1-6 "$h/online0.$k" 2>/dev/null) <(cut -d' ' -f1-6 "$h/online1.$k" 2>/dev/null) |
    awk -v k=$k 'NF == 12 { n++; if (!d && $2" "$3" "$4" "$5" "$6 != $8" "$9" "$10" "$11" "$12) d = $1 }
      END { printf "match %d %s; ", k, d != "" ? "differs from frame " d : n + 0 " frames the same" }'
done)
checks=$(grep -ah 'tgg.netplay: match [12]: checksums' "$h"/side*.log 2>/dev/null | grep -c 'all the same')
echo "netplay history exit $(cat "$h"/rc* 2>/dev/null | tr '\n' ' '): ${history}netplay's checks $checks of 4 all the same"
if [ "$(cat "$h"/rc* 2>/dev/null | tr -d '\n')" = 00 ] && [ "$checks" = 4 ] &&
  [ "$(grep -oE '[0-9]+ frames the same' <<< "$history" | awk '$1 >= 500' | wc -l)" = 2 ] &&
  ! grep -aq 'desync' "$h"/side*.log; then
  rm -rf "$h"
else
  fail
fi

echo "gate: $([ $status = 0 ] && echo PASS || echo FAIL) in $(( $(date +%s) - start ))s at -j $J, load $load0 -> $(cut -d' ' -f1 /proc/loadavg)"
exit $status
