#!/usr/bin/env bash
# Builds a release of tgg-melee for Linux x86-64 into dist/:
#
#   nix develop --command scripts/release.sh [version]
#
# The version defaults to the tag on HEAD (v0.3.1 gives 0.3.1), else
# 0.0.0-dev.<commit>. The build is a fresh tree in build-release/ with
# TGG_PORTABLE on, from this checkout's own DWARF build. dist/ gets:
#
#   tgg-melee-<version>-x86_64-linux.tar.gz        the game: tgg-melee, types.bin,
#                                                  dat_symbols.txt and lib/
#   tgg-melee-sdk-<version>-x86_64-linux.tar.gz    the SDK mods build against
#   tgg-melee-<version>-x86_64-linux-debug.tar.gz  tgg-melee.debug, to unpack over
#                                                  the game for gdb
#   release.json                                   the version, layout id and files
#   SHA256SUMS
#
# The executable runs on glibc 2.34 and later and needs nothing else of the
# system but libgcc_s and what SDL and Dawn open at runtime (X11 or Wayland, a Vulkan
# driver, PulseAudio or ALSA, udev); zlib and zstd are in lib/. The script
# fails if the executable or the bundled libraries need a newer glibc or name
# anything in the Nix store. It then unpacks both
# archives, builds the SDK's examples and a mod with a static hook against the
# unpacked SDK, and loads them in the unpacked game off-screen (needs a disc image,
# TGG_MELEE_ISO; bwrap and Xvfb), failing if any is refused.
set -euo pipefail

root=$(git rev-parse --show-toplevel)
cd "$root"
build=build-release
dist=dist

die() {
    echo "release.sh: $*" >&2
    exit 1
}

version=${1:-}
if [ -z "$version" ]; then
    if tag=$(git describe --tags --exact-match --match 'v[0-9]*' 2>/dev/null); then
        version=${tag#v}
    else
        version="0.0.0-dev.$(git rev-parse --short=12 HEAD)"
    fi
fi
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$ ]] ||
    die "'$version' isn't a version like 0.3.1"
commit=$(git rev-parse HEAD)
# Archive times and the commit's time, so the same commit packs the same way.
export SOURCE_DATE_EPOCH=$(git log -1 --format=%ct)

# A buildFHSEnv parent exports this, and it links the FHS glibc.
unset NIX_CFLAGS_LINK

cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DTGG_PORTABLE=ON -DTGG_VERSION="$version" -UMELEE_DWARF_ELF -UTGG_TYPES_FILE
ninja -C "$build" dwarf
ninja -C "$build"
ctest --test-dir "$build" --output-on-failure

sdk_json="$build/tgg-melee-sdk/tgg-game-sdk.json"
field() { python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])' "$sdk_json" "$1"; }
abi=$(field game_abi)
api=$(field api)
api_version=$(field api_version)
target=$(field target)
glibc=$(field glibc)
[ "$(field version)" = "$version" ] || die "the SDK says version $(field version), not $version"

name="tgg-melee-$version-x86_64-linux"
sdk_name="tgg-melee-sdk-$version-x86_64-linux"
rm -rf "$dist"
mkdir -p "$dist/$name/lib" "$dist/debug/$name"
game="$dist/$name"

# The executable, its debug info split out. The mod loader finds statics in a
# table the build links in, so stripping the debug info costs it nothing.
cp "$build/tgg-melee" "$build/types.bin" "$build/dat_symbols.txt" "$game/"
objcopy --only-keep-debug "$game/tgg-melee" "$dist/debug/$name/tgg-melee.debug"
strip --strip-debug "$game/tgg-melee"
objcopy --add-gnu-debuglink="$dist/debug/$name/tgg-melee.debug" "$game/tgg-melee"

# The libraries it links go in lib/, but for glibc's own (libc, libm, libdl,
# libpthread, librt, ld-linux) and libgcc_s, which every distribution has
# and which have to match the system's glibc.
for lib in $(patchelf --print-needed "$game/tgg-melee"); do
    case $lib in
    libc.so.6 | libm.so.6 | libdl.so.2 | libpthread.so.0 | librt.so.1 | ld-linux-x86-64.so.2 | libgcc_s.so.1) ;;
    *)
        path=$(ldd "$build/tgg-melee" | awk -v lib="$lib" '$1 == lib { print $3 }')
        [ -f "$path" ] || die "can't find $lib"
        cp -L "$path" "$game/lib/$lib"
        chmod 644 "$game/lib/$lib"
        patchelf --remove-rpath "$game/lib/$lib"
        ;;
    esac
done
patchelf --set-interpreter /lib64/ld-linux-x86-64.so.2 --set-rpath '$ORIGIN/lib' "$game/tgg-melee"

# Nothing may name the Nix store, and nothing may need a newer glibc.
for file in "$game/tgg-melee" "$game"/lib/*; do
    if readelf -ld "$file" | grep -q /nix/store; then
        die "$file still names the Nix store"
    fi
    # The versions the dynamic linker checks before anything runs, weak
    # references' included.
    newest=$(readelf -V "$file" | grep -o 'Name: GLIBC_[0-9.]*' | sed 's/.*GLIBC_//' |
        sort -V | tail -1)
    if [ -n "$newest" ] && [ "$(printf '%s\n%s\n' "$newest" "$glibc" | sort -V | tail -1)" != "$glibc" ]; then
        objdump -T "$file" | awk '/\*UND\*/ && /GLIBC_/ { print "  " $(NF-1), $NF }' |
            sort -V | tail -20 >&2
        die "$file needs glibc $newest; releases run on $glibc (host/glibc_compat.c)"
    fi
done
reported=$("$game/tgg-melee" --version)
[[ $reported == "tgg-melee $version (game layout $abi,"* ]] || die "--version says: $reported"

# The SDK, as the build wrote it.
cp -r "$build/tgg-melee-sdk" "$dist/$sdk_name"

pack() { # pack <archive> <dir> <name>
    tar --sort=name --mtime="@$SOURCE_DATE_EPOCH" --owner=0 --group=0 --numeric-owner \
        --format=gnu -C "$2" -c "$3" | gzip -9n >"$1"
}
pack "$dist/$name.tar.gz" "$dist" "$name"
pack "$dist/$sdk_name.tar.gz" "$dist" "$sdk_name"
pack "$dist/$name-debug.tar.gz" "$dist/debug" "$name"
rm -rf "${dist:?}/$name" "${dist:?}/$sdk_name" "$dist/debug"

# Loads the SDK's examples and a mod with a static hook against the packaged
# executable, off-screen and for a few frames: the loader finds a static by its
# file in the table the build links in, which nothing else of the build proves
# once the executable is stripped. Needs a disc image, bwrap and Xvfb; the game
# is never run without bwrap (no sound, no controllers). Without them the check
# is skipped, loudly.
release_check() {
    local iso=${TGG_MELEE_ISO:-"$HOME/Games/Slippi/Super Smash Bros. Melee (USA) (En,Ja) (Rev 2).iso"}
    local xvfb
    xvfb=$(command -v Xvfb || ls /nix/store/*-xvfb-*/bin/Xvfb 2>/dev/null | head -1 || true)
    if [ ! -f "$iso" ] || ! command -v bwrap >/dev/null || [ -z "$xvfb" ]; then
        echo "release.sh: SKIPPED the mod loading check: it needs a disc image (TGG_MELEE_ISO)," \
            "bwrap and Xvfb" >&2
        return 0
    fi
    local check="$root/$build/release-check"
    rm -rf "$check"
    mkdir -p "$check/home/data" "$check/mods"
    tar -xzf "$dist/$name.tar.gz" -C "$check"
    tar -xzf "$dist/$sdk_name.tar.gz" -C "$check"
    local sdk="$check/$sdk_name"

    # The examples as the SDK ships them, and a mod hooking a static function
    # (the one hooks.md uses) and naming a static variable.
    mkdir -p "$check/static-hook/src"
    cp "$sdk/examples/template/CMakeLists.txt" "$check/static-hook/"
    cat >"$check/static-hook/manifest.json" <<'EOF'
{ "api": "tgg-melee/0", "id": "release-check", "name": "Release check", "version": "0.1.0" }
EOF
    cat >"$check/static-hook/src/mod.c" <<'EOF'
#include "tgg/mod.h"

#include <melee/ft/types.h>

static void before_jab_check(Fighter_GObj* gobj) { (void) gobj; }
TGG_BEFORE_NAMED("ftCo_Attack1.c:checkAttack11", before_jab_check);

static void* g_camera;
TGG_GAME_SYMBOL(g_camera, "camera.c:game_camera");

static void init(void) { tgg_log("static hook and variable resolved"); }
TGG_INIT(init);
EOF
    local mod
    for mod in "$sdk"/examples/*/ "$check/static-hook/"; do
        [ -f "$mod/CMakeLists.txt" ] || continue
        cmake -S "$mod" -B "$check/build/$(basename "$mod")" -G Ninja -DTGG_SDK="$sdk" \
            -DTGG_MODS_DIR="$check/mods" >/dev/null ||
            die "can't configure $(basename "$mod") against the packaged SDK"
        ninja -C "$check/build/$(basename "$mod")" >/dev/null ||
            die "can't build $(basename "$mod") against the packaged SDK"
    done

    # Its own display, whichever number is free.
    "$xvfb" -displayfd 9 -screen 0 640x480x24 9>"$check/display" >/dev/null 2>&1 &
    local xvfb_pid=$!
    local i
    for i in $(seq 100); do
        [ -s "$check/display" ] && break
        sleep 0.1
    done
    [ -s "$check/display" ] || { kill "$xvfb_pid" 2>/dev/null; die "Xvfb didn't start"; }
    local status=0
    timeout -s ABRT -k 5 300 bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb \
        --tmpfs /run/udev --tmpfs "/run/user/$(id -u)" \
        env -u WAYLAND_DISPLAY DISPLAY=":$(cat "$check/display")" HOME="$check/home" \
        XDG_CACHE_HOME="$check/home/cache" XDG_CONFIG_HOME="$check/home/config" \
        XDG_DATA_HOME="$check/home/data" TGG_NATIVE_PACK="$check/native.pack" \
        SDL_AUDIODRIVER=dummy TGG_BACKEND=null TGG_SYNC_DISC=1 TGG_SKIP_INTRO=1 \
        TGG_EXIT_FRAME=30 TGG_MODS_DIR="$check/mods" \
        "$check/$name/tgg-melee" "$iso" >"$check/log" 2>&1 || status=$?
    kill "$xvfb_pid" 2>/dev/null || true
    wait "$xvfb_pid" 2>/dev/null || true
    if [ "$status" != 0 ] || ! grep -q '^exit at frame' "$check/log"; then
        tail -30 "$check/log" >&2
        die "the packaged game didn't run (exit $status); log: $check/log"
    fi
    if grep -E 'refused|can.t hook' "$check/log" >&2; then
        die "the packaged game refused a mod; log: $check/log"
    fi
    for mod in "$check"/mods/*/; do
        grep -q "^mods: $(basename "$mod") " "$check/log" ||
            die "the packaged game didn't load $(basename "$mod"); log: $check/log"
    done
    grep -q '^mods: ftCo_Attack1.c:checkAttack11: 1 before' "$check/log" ||
        die "the static hook wasn't installed; log: $check/log"
    echo "release.sh: the packaged game loads $(ls "$check/mods" | wc -l) mods, a static hook among them"
}
release_check

python3 - "$dist" "$sdk_json" "$version" "$commit" "$api" "$api_version" "$abi" "$target" "$glibc" \
    "$name.tar.gz" "$sdk_name.tar.gz" "$name-debug.tar.gz" <<'EOF'
import hashlib, json, os, sys
dist, sdk_json, version, commit, api, api_version, abi, target, glibc, *archives = sys.argv[1:]
def describe(name):
    data = open(os.path.join(dist, name), "rb").read()
    return {"name": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
release = {
    "name": "tgg-melee",
    "version": version,
    "commit": commit,
    "api": api,
    "api_version": api_version,
    "game_abi": abi,
    "target": target,
    "glibc": glibc,
    # The compiler the game was built with: the nixpkgs revision flake.lock pins
    "toolchain": {
        "gcc": json.load(open(sdk_json))["compiler_version"],
        "nixpkgs": json.load(open("flake.lock"))["nodes"]["nixpkgs"]["locked"]["rev"],
    },
    "files": dict(zip(["game", "sdk", "debug"], map(describe, archives))),
}
with open(os.path.join(dist, "release.json"), "w") as f:
    json.dump(release, f, indent=2)
    f.write("\n")
EOF
(cd "$dist" && sha256sum -- *.tar.gz release.json >SHA256SUMS)
echo "release.sh: tgg-melee $version, game layout $abi, in $dist/"
ls -l "$dist"
